"""One on-demand Rust worker per indexing/search process, with Python fallback."""
import atexit
import contextlib
import json
import os
from pathlib import Path
import select
import subprocess
import threading
import time

BINARY = Path(__file__).resolve().with_name("ai-space-worker")
MAX_FRAME = 16 * 1024 * 1024
_lock = threading.Lock()
_process = None
_failed = False
_timeouts = 0


def close():
    global _process
    child, _process = _process, None
    if child:
        if child.stdin:
            with contextlib.suppress(OSError):
                child.stdin.close()
        try:
            child.wait(timeout=0.15)
        except subprocess.TimeoutExpired:
            with contextlib.suppress(OSError):
                child.kill()
            with contextlib.suppress(OSError, subprocess.TimeoutExpired):
                child.wait(timeout=0.5)
        except OSError:
            pass
        if child.stdout:
            with contextlib.suppress(OSError):
                child.stdout.close()


atexit.register(close)


def exchange(child, data, seconds):
    end = time.monotonic() + seconds
    src, dst = child.stdout.fileno(), child.stdin.fileno()
    remaining = memoryview(data)
    output = bytearray()
    while time.monotonic() < end:
        read, write, _ = select.select(
            [src], [dst] if remaining else [], [], max(0, end - time.monotonic())
        )
        if write:
            remaining = remaining[os.write(dst, remaining[:4096]) :]
        if read:
            block = os.read(src, 65536)
            if not block or len(output) + len(block) > MAX_FRAME:
                raise OSError("invalid native response")
            output.extend(block)
            if output.endswith(b"\n"):
                return json.loads(output)
    raise TimeoutError("native worker timed out")


def request(op, *args, timeout=4):
    global _process, _failed, _timeouts
    if _failed or os.environ.get("AI_SPACE_BACKEND") == "python":
        return None
    try:
        data = (json.dumps([op, *args], ensure_ascii=False, separators=(",", ":")) + "\n").encode()
    except (UnicodeError, TypeError, ValueError):
        return None
    if len(data) > MAX_FRAME:
        return None
    # A UI search must not queue behind another thread's indexing or long query.
    deadline = time.monotonic() + timeout
    if not _lock.acquire(blocking=op not in ("search", "present", "fusion")):
        return None
    try:
        if _failed:
            return None
        try:
            if _process is None:
                _process = subprocess.Popen(
                    [str(BINARY)],
                    env=local_env(),
                    stdin=subprocess.PIPE,
                    stdout=subprocess.PIPE,
                    bufsize=0,
                    close_fds=True,
                )
                if exchange(_process, b'["ping"]\n', 0.75) != 1:
                    raise OSError("version mismatch")
            remaining = deadline - time.monotonic() if op == "search" else timeout
            if remaining <= 0:
                return None
            result = exchange(_process, data, remaining)
            _timeouts = 0
            return result
        except TimeoutError:
            _timeouts += 1
            close()
            if _timeouts >= 3:
                _failed = True
            if op == "cache_write":
                raise OSError("cache commit unconfirmed; not replayed")
            return None
        except (OSError, ValueError, subprocess.SubprocessError):
            _failed = True
            close()
            if op == "cache_write":
                raise OSError("cache commit unconfirmed; not replayed")
            return None
    finally:
        _lock.release()


class Entry:
    def __init__(self, directory, name, is_dir):
        self.name = name
        self.path = os.path.join(directory, name)
        self.directory = is_dir

    def is_symlink(self):
        return False

    def is_dir(self, *, follow_symlinks):
        return self.directory

    def stat(self, *, follow_symlinks):
        return os.stat(self.path, follow_symlinks=follow_symlinks)


def entries(directory):
    rows = request("scan", directory)
    if isinstance(rows, list) and all(
        isinstance(r, list)
        and len(r) == 2
        and type(r[1]) is bool
        and isinstance(r[0], str)
        and r[0]
        and "/" not in r[0]
        and not r[0].startswith(".")
        for r in rows
    ):
        return [Entry(directory, *row) for row in rows]
    with os.scandir(directory) as scanner:
        return list(scanner)


def enabled():
    return not _failed and os.environ.get("AI_SPACE_BACKEND") != "python" and BINARY.is_file()


def local_env():
    # Only the HTTP adapter needs the optional cloud provider key.
    return {k: v for k, v in os.environ.items() if k not in ("DASHSCOPE_API_KEY", "OPENAI_API_KEY")}


def digest(data):
    import hashlib

    value = request("signature", data) if enabled() else None
    if isinstance(value, str) and len(value) == 64:
        return value
    return hashlib.sha256(data.encode("utf-8")).hexdigest()


def records(spec):
    """Separate stream: chunk indexing and OCR may use the resident worker between reads."""
    if spec["kind"] == "text" and os.lstat(spec["path"]).st_size <= 65536:
        rows = request("small_text", spec)
        if isinstance(rows, list):
            yield from rows
            return
    data = json.dumps(spec, ensure_ascii=False).encode("utf-8")
    if len(data) >= 131072:
        raise ValueError("document path too long")
    with subprocess.Popen(
        [str(BINARY), "--extract"],
        env=local_env(),
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        bufsize=0,
    ) as child:
        try:
            with child.stdin:
                pos = 0
                while pos < len(data):
                    pos += child.stdin.write(data[pos:])
            buf = bytearray()
            while True:
                if not select.select([child.stdout], [], [], 60)[0]:
                    raise TimeoutError("document decoder timed out")
                chunk = os.read(child.stdout.fileno(), 65536)
                if not chunk:
                    if buf or child.wait(timeout=2):
                        raise OSError("document decoder interrupted")
                    break
                buf.extend(chunk)
                # Parse a bounded pipe read in one JSON call. JSON strings never
                # contain literal newlines; a partial trailing frame stays buffered.
                end = buf.rfind(b"\n")
                if end >= 0:
                    if end >= MAX_FRAME and any(
                        len(row) >= MAX_FRAME for row in buf[:end].split(b"\n")
                    ):
                        raise ValueError("oversized decoder response")
                    batch = json.loads(b"[" + buf[:end].replace(b"\n", b",") + b"]")
                    del buf[: end + 1]
                    yield from batch
                if len(buf) >= MAX_FRAME:
                    raise ValueError("oversized decoder response")
        finally:
            if child.poll() is None:
                child.kill()
            child.wait()
