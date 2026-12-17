#!/usr/bin/python3
"""Identify session dock/panel PIDs from procfs. Never grep whole command lines."""
import argparse
import errno
import os
import signal
import sys
import time
from pathlib import Path

KINDS = ("dock", "liquid-supervisor", "native-panel")
NATIVE_PANEL_EXE = "/usr/bin/ukui-panel"
DOCK_SUFFIX = "/kylin-liquid-dock"
SUPERVISOR_SUFFIX = "/ukui-panel-liquid"


def ancestor_pids(proc_root="/proc", start_pid=None):
    pid = os.getpid() if start_pid is None else int(start_pid)
    seen = set()
    root = Path(proc_root)
    while pid and pid not in seen:
        seen.add(pid)
        try:
            stat = (root / str(pid) / "stat").read_text()
            pid = int(stat.rsplit(") ", 1)[1].split()[1])
        except (OSError, IndexError, ValueError):
            break
    return seen


def normalize_exe(target):
    if target.endswith(" (deleted)"):
        return target[:-10]
    return target


def read_exe(proc):
    try:
        return normalize_exe(os.readlink(proc / "exe"))
    except OSError:
        return ""


def read_argv(proc):
    try:
        raw = (proc / "cmdline").read_bytes()
    except OSError:
        return []
    if not raw:
        return []
    return [os.fsdecode(part) for part in raw.split(b"\0") if part]


def _state(proc):
    try:
        return (proc / "stat").read_text().rsplit(") ", 1)[1].split()[0]
    except (OSError, IndexError, ValueError):
        return ""


def matches(kind, proc):
    exe = normalize_exe(read_exe(proc))
    if kind == "dock":
        return exe.endswith(DOCK_SUFFIX)
    if kind == "native-panel":
        return exe == NATIVE_PANEL_EXE
    if kind == "liquid-supervisor":
        argv = read_argv(proc)
        if len(argv) < 2:
            return False
        return "python" in os.path.basename(argv[0]).lower() and argv[1].endswith(SUPERVISOR_SUFFIX)
    raise ValueError("unknown kind: %s" % kind)


def find_pids(kind, proc_root="/proc", uid=None, skip_pids=None):
    if kind not in KINDS:
        raise ValueError("unknown kind: %s" % kind)
    uid = os.getuid() if uid is None else uid
    skip = set(skip_pids or ())
    root = Path(proc_root)
    found = []
    for entry in root.iterdir():
        if not entry.name.isdigit():
            continue
        pid = int(entry.name)
        if pid in skip:
            continue
        try:
            if entry.stat().st_uid != uid:
                continue
            if _state(entry) == "Z":
                continue
            if matches(kind, entry):
                found.append(pid)
        except (OSError, ValueError):
            continue
    found.sort()
    return found


def pid_alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    except OSError as error:
        if error.errno == errno.ESRCH:
            return False
        if error.errno == errno.EPERM:
            return True
        raise


def stop_pids(pids, timeout=2.0, killer=os.kill, sleeper=time.sleep, clock=time.monotonic,
              still_running=None, skip_pids=None):
    skip = set(skip_pids or ())
    confirmed = []
    for pid in pids:
        if pid and pid not in skip and pid not in confirmed:
            confirmed.append(pid)
    alive = still_running or pid_alive
    for pid in confirmed:
        try:
            killer(pid, signal.SIGTERM)
        except (ProcessLookupError, PermissionError, OSError):
            pass
    deadline = clock() + timeout
    while clock() < deadline:
        remaining = [pid for pid in confirmed if alive(pid)]
        if not remaining:
            return
        sleeper(min(0.1, max(0.0, deadline - clock())))
    for pid in confirmed:
        if not alive(pid):
            continue
        try:
            killer(pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError, OSError):
            pass


def stop_kind(kind, proc_root="/proc", timeout=2.0, uid=None):
    skip = ancestor_pids(proc_root)
    confirmed = find_pids(kind, proc_root=proc_root, uid=uid, skip_pids=skip)

    def still(pid):
        return pid in find_pids(kind, proc_root=proc_root, uid=uid, skip_pids=skip)

    stop_pids(confirmed, timeout=timeout, skip_pids=skip, still_running=still)
    return confirmed


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=KINDS)
    parser.add_argument("--proc", default="/proc")
    parser.add_argument("--stop", action="store_true")
    parser.add_argument("--timeout", type=float, default=2.0)
    args = parser.parse_args(argv)
    skip = ancestor_pids(args.proc)
    pids = find_pids(args.kind, proc_root=args.proc, skip_pids=skip)
    if args.stop:
        stop_kind(args.kind, proc_root=args.proc, timeout=args.timeout)
        return 0
    for pid in pids:
        print(pid)
    return 0


if __name__ == "__main__":
    sys.exit(main())
