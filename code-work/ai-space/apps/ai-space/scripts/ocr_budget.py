"""Bounded, low-priority OCR children; no work or timer when idle."""
import os
from pathlib import Path
import resource
import signal
import subprocess
import tempfile
import time


class ResourcePressureError(InterruptedError):
    pass


def available_memory():
    try:
        for line in Path("/proc/meminfo").read_text().splitlines():
            if line.startswith("MemAvailable:"):
                return int(line.split()[1]) * 1024
    except (OSError, ValueError):
        pass
    return None


def check_memory_pressure(stage, starting=True):
    """Physical reserve is independent of the worker's virtual address cap."""
    required_mib = 384 if starting else 256
    free = available_memory()
    if free is not None and free < required_mib * 1024 ** 2:
        raise ResourcePressureError(
            "系统可用内存约 %d MiB，%s需要至少保留 %d MiB；任务已暂停，已提交进度保留，请释放内存后继续"
            % (max(0, free // (1024 ** 2)), stage, required_mib)
        )


def run_ocr(arguments, stdout=None, timeout=120):
    percent = max(5, min(100, int(os.environ.get("AI_SPACE_OCR_CPU_PERCENT", "25"))))
    wall_timeout = max(1, float(timeout)) * 100.0 / percent + 5
    memory = max(512, min(8192, int(os.environ.get("AI_SPACE_OCR_MEMORY_MB", "1024")))) * 1024 ** 2
    check_memory_pressure("OCR 启动")
    result = supervised(arguments, stdout, timeout, percent, memory)
    if result is not None:
        return result
    environment = dict(
        os.environ, OMP_THREAD_LIMIT="1", OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1"
    )

    def limits():
        try:
            os.nice(19)
        except OSError:
            pass
        # Preserve the user's allowed CPU set. Single-threaded OCR and the
        # duty-cycle limit control resource use without pinning to a LITTLE core.
        resource.setrlimit(resource.RLIMIT_AS, (memory, memory))
        resource.setrlimit(resource.RLIMIT_FSIZE, (256 * 1024 ** 2, 256 * 1024 ** 2))
        resource.setrlimit(resource.RLIMIT_CPU, (max(1, int(timeout)), max(2, int(timeout) + 1)))

    # All children inherit the pipeline process group, so pausing/closing the
    # application also terminates a stopped OCR child. Continue before cleanup.
    with tempfile.TemporaryFile() as errors:
        child = subprocess.Popen(
            arguments, stdout=stdout, stderr=errors, env=environment, preexec_fn=limits
        )
        started = time.monotonic()
        old_handler = signal.getsignal(signal.SIGTERM)

        def cancel(signum, frame):
            raise InterruptedError("OCR task paused; completed documents retained")

        signal.signal(signal.SIGTERM, cancel)
        try:
            while child.poll() is None:
                if time.monotonic() - started > wall_timeout:
                    raise subprocess.TimeoutExpired(arguments, wall_timeout)
                check_memory_pressure("OCR 运行", starting=False)
                directory = os.environ.get("AI_SPACE_STORAGE_DIRECTORY")
                if directory:
                    from knowledge_library import storage_plan

                    storage_plan(
                        directory,
                        0,
                        float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                        float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                    )
                time.sleep(0.05)
                if percent < 100 and child.poll() is None:
                    try:
                        os.kill(child.pid, signal.SIGSTOP)
                    except ProcessLookupError:
                        continue
                    time.sleep(0.05 * (100 - percent) / percent)
                    try:
                        os.kill(child.pid, signal.SIGCONT)
                    except ProcessLookupError:
                        pass
            errors.seek(0)
            return subprocess.CompletedProcess(
                arguments, child.returncode, stderr=errors.read(4096)
            )
        finally:
            signal.signal(signal.SIGTERM, old_handler)
            if child.poll() is None:
                child.kill()
                try:
                    os.kill(child.pid, signal.SIGCONT)
                except ProcessLookupError:
                    pass
            child.wait()


def supervised(arguments, stdout, timeout, percent, memory):
    """Stream stdout directly to the caller's file; control travels separately."""
    import json
    import threading
    import native_worker

    if not native_worker.enabled() or native_worker.request("capabilities") != 2:
        return None
    command = [
        str(native_worker.BINARY),
        "--tool",
        str(os.getpid()),
        str(percent),
        str(memory // 1024 ** 2),
        str(int(timeout * 1000)),
        *arguments,
    ]
    try:
        child = subprocess.Popen(
            command, stdout=stdout, stderr=subprocess.PIPE, env=native_worker.local_env()
        )
    except OSError:
        return None  # No program started. Never replay a started tool.

    def cancel(*_):
        raise InterruptedError("OCR task paused; completed documents retained")

    main = threading.current_thread() is threading.main_thread()
    old = signal.signal(signal.SIGTERM, cancel) if main else None
    deadline = time.monotonic() + max(1, timeout) * 100.0 / percent + 10
    try:
        while True:
            try:
                output, control = child.communicate(timeout=0.25)
                break
            except subprocess.TimeoutExpired:
                if time.monotonic() >= deadline:
                    raise subprocess.TimeoutExpired(arguments, timeout)
                directory = os.environ.get("AI_SPACE_STORAGE_DIRECTORY")
                if directory:
                    from knowledge_library import storage_plan

                    storage_plan(
                        directory,
                        0,
                        float(os.environ.get("AI_SPACE_RESERVE_GIB", "2")),
                        float(os.environ.get("AI_SPACE_MAX_GIB", "32")),
                    )
        if child.returncode or len(control) > 32768:
            raise RuntimeError("OCR supervisor interrupted")
        status = json.loads(control)
        if status.get("stop") == "cancel":
            raise InterruptedError("OCR task paused; completed documents retained")
        if status.get("stop") == "memory":
            raise ResourcePressureError("系统可用内存不足，OCR 任务已暂停，已提交进度保留")
        if status.get("stop") == "timeout":
            raise subprocess.TimeoutExpired(arguments, timeout)
        if "error" in status:
            raise OSError(status["error"])
        result = subprocess.CompletedProcess(
            arguments, status["code"], output, bytes(status["stderr"])
        )
        result.backend = "rust"
        return result
    finally:
        if main:
            signal.signal(signal.SIGTERM, old)
        if child.poll() is None:
            child.terminate()
            try:
                child.wait(timeout=1.5)
            except subprocess.TimeoutExpired:
                child.kill()
        child.wait()
        child.stderr.close()
        if child.stdout:
            child.stdout.close()


def run_pdf_tool(arguments, stdout, stderr, timeout, check):
    memory = max(512, min(8192, int(os.environ.get("AI_SPACE_OCR_MEMORY_MB", "1024")))) * 1024 ** 2
    result = supervised(arguments, stdout, timeout, 100, memory)
    if result is None:
        return subprocess.run(arguments, stdout=stdout, stderr=stderr, timeout=timeout, check=check)
    if check:
        result.check_returncode()
    return result
