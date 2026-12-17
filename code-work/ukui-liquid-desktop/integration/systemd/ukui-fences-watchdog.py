#!/usr/bin/python3
"""Fences lifecycle wrapper with short-lived crash safe-mode downgrade."""
import json
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

BIN = Path(os.environ.get("UKUI_FENCES_BIN", str(Path.home() / ".local/bin/ukui-fences")))
STATE_DIR = Path(os.environ.get(
    "UKUI_FENCES_WATCHDOG_STATE_DIR",
    str(Path.home() / ".local/state/ukui-fences")))
STATE_FILE = STATE_DIR / "watchdog-state.json"
SHORT_UPTIME_SECONDS = float(os.environ.get("UKUI_FENCES_WATCHDOG_SHORT_SECONDS", "15"))
SAFE_MODE_RESET_SECONDS = float(os.environ.get("UKUI_FENCES_WATCHDOG_RESET_SECONDS", "60"))


def load_state():
    try:
        return json.loads(STATE_FILE.read_text())
    except (OSError, ValueError):
        return {"shortCrashes": 0, "safeMode": False}


def save_state(state):
    STATE_DIR.mkdir(parents=True, exist_ok=True)
    tmp = STATE_FILE.with_suffix(".tmp")
    tmp.write_text(json.dumps(state, indent=2))
    os.replace(tmp, STATE_FILE)


def display_ready():
    # Only the managed X11 desktop needs a display. Other launchers and the
    # standalone recovery fixtures retain the original child-exit policy.
    if os.environ.get("UKUI_FENCES_MANAGED") != "1":
        return None
    if not os.environ.get("DISPLAY"):
        return False
    try:
        result = subprocess.run(["/usr/bin/xdpyinfo"], timeout=1,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired):
        # No probe, or a busy X server: don't suppress real crash recovery.
        return None
    return result.returncode == 0


def main():
    signal.signal(signal.SIGHUP, signal.SIG_IGN)
    state = load_state()
    env = dict(os.environ)
    if state.get("safeMode"):
        env["UKUI_LIQUID_GLASS_NO_GL"] = "1"
        env["UKUI_FENCES_SAFE_MODE"] = "1"

    if not os.access(BIN, os.X_OK):
        print("ukui-fences binary not found: " + str(BIN), file=sys.stderr)
        return 127

    # Allow the login display to become ready. On failure let systemd retry
    # with its refreshed environment, without ever counting a Qt crash.
    ready = display_ready()
    if ready is False:
        for _ in range(8):
            time.sleep(.25)
            ready = display_ready()
            if ready is not False:
                break
        if ready is False:
            print("X11 display unavailable before launch; preserving crash state", file=sys.stderr)
            return 1

    child = subprocess.Popen([str(BIN), "--autostart"], env=env, start_new_session=True)

    def forward(signum, _frame):
        if child.poll() is None:
            try:
                os.killpg(child.pid, signum)
            except ProcessLookupError:
                pass

    signal.signal(signal.SIGTERM, forward)
    signal.signal(signal.SIGINT, forward)

    started = time.monotonic()
    code = child.wait()
    try:
        os.killpg(child.pid, signal.SIGTERM)
    except ProcessLookupError:
        pass
    uptime = time.monotonic() - started

    if code == 0 or code in (-signal.SIGTERM, -signal.SIGINT):
        save_state({"shortCrashes": 0, "safeMode": False})
        return 0

    # On logout X can disappear before systemd stops the service. Qt exits
    # nonzero in this case. Restarting it immediately would abort inside xcb.
    if ready is True and display_ready() is False:
        if uptime >= SAFE_MODE_RESET_SECONDS:
            save_state({"shortCrashes": 0, "safeMode": False})
        print("X11 session ended; not restarting Fences", file=sys.stderr)
        return 0

    if uptime < SHORT_UPTIME_SECONDS:
        short_crashes = int(state.get("shortCrashes", 0)) + 1
        save_state({"shortCrashes": short_crashes, "safeMode": True, "lastExitCode": code})
    elif uptime >= SAFE_MODE_RESET_SECONDS:
        save_state({"shortCrashes": 0, "safeMode": False, "lastExitCode": code})

    return code if code > 0 else 1


if __name__ == "__main__":
    sys.exit(main())
