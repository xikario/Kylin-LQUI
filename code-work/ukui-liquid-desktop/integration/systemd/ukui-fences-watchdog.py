#!/usr/bin/python3
"""Fences lifecycle wrapper with short-lived crash safe-mode downgrade."""
import json
import os
import signal
import subprocess
import sys
import threading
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
    import tempfile
    tmp_path = None
    try:
        STATE_DIR.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile('w', dir=STATE_DIR, prefix='.state-', suffix='.tmp', delete=False) as out:
            tmp_path = out.name
            out.write(json.dumps(state, indent=2))
            out.flush()
            os.fsync(out.fileno())
        os.replace(tmp_path, STATE_FILE)
        tmp_path = None
    except OSError as error:
        print("failed to persist watchdog state: " + str(error), file=sys.stderr)
        if tmp_path:
            try:
                os.unlink(tmp_path)
            except OSError:
                pass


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


def import_session_display(env):
    """Refresh DISPLAY/XAUTHORITY from systemd --user if autostart just imported them."""
    if os.environ.get("DISPLAY"):
        return
    try:
        out = subprocess.check_output(
            ["systemctl", "--user", "show-environment"],
            stderr=subprocess.DEVNULL, timeout=1, text=True)
    except (OSError, subprocess.SubprocessError):
        return
    for line in out.splitlines():
        key, sep, value = line.partition("=")
        if sep and key in ("DISPLAY", "XAUTHORITY") and value:
            os.environ[key] = value
            env[key] = value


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
    if os.environ.get("UKUI_FENCES_MANAGED") == "1":
        import_session_display(env)
    ready = display_ready()
    if ready is False:
        for _ in range(8):
            time.sleep(.25)
            if os.environ.get("UKUI_FENCES_MANAGED") == "1":
                import_session_display(env)
            ready = display_ready()
            if ready is not False:
                break
        if ready is False:
            print("X11 display unavailable before launch; preserving crash state", file=sys.stderr)
            return 1

    child = subprocess.Popen([str(BIN), "--autostart"], env=env, start_new_session=True)
    stopping = [False]
    killer = [None]

    def escalate():
        if child.poll() is None:
            # KillMode=process leaves only Fences' own process group to us;
            # detached desktop-launched user apps sit in their own sessions.
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

    def forward(signum, _frame):
        stopping[0] = True
        if child.poll() is None:
            try:
                os.killpg(child.pid, signum)
            except ProcessLookupError:
                pass
            if killer[0] is None:
                timer = threading.Timer(3.5, escalate)
                timer.daemon = True
                timer.start()
                killer[0] = timer

    signal.signal(signal.SIGTERM, forward)
    signal.signal(signal.SIGINT, forward)

    started = time.monotonic()
    code = child.wait()
    if killer[0] is not None:
        killer[0].cancel()
    try:
        os.killpg(child.pid, signal.SIGTERM)
    except ProcessLookupError:
        pass
    uptime = time.monotonic() - started

    if stopping[0] or code == 0 or code in (-signal.SIGTERM, -signal.SIGINT):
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
