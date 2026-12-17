#!/usr/bin/env python3
"""Watchdog short-crash safe-mode and signal forwarding, isolated from the live desktop."""
import json
import os
import signal
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WATCHDOG = ROOT / "ukui-fences-watchdog.py"


class WatchdogTests(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory(prefix="fences-watchdog-")
        self.root = Path(self.folder.name)
        self.state_dir = self.root / "state"
        self.bin = self.root / "ukui-fences"
        self.env = dict(os.environ)
        self.env.update(
            UKUI_FENCES_BIN=str(self.bin),
            UKUI_FENCES_WATCHDOG_STATE_DIR=str(self.state_dir),
            UKUI_FENCES_WATCHDOG_SHORT_SECONDS="0.4",
            UKUI_FENCES_WATCHDOG_RESET_SECONDS="0.8",
        )
        self.env.pop("UKUI_LIQUID_GLASS_NO_GL", None)
        self.env.pop("UKUI_FENCES_MANAGED", None)
        self.env.pop("UKUI_FENCES_SAFE_MODE", None)

    def tearDown(self):
        self.folder.cleanup()

    def write_bin(self, body):
        self.bin.write_text(body)
        self.bin.chmod(0o755)

    def run_watchdog(self, extra_env=None, timeout=5):
        env = dict(self.env)
        if extra_env:
            env.update(extra_env)
        return subprocess.run(
            [sys.executable, str(WATCHDOG), "--autostart"],
            env=env, timeout=timeout, capture_output=True, text=True)

    def state(self):
        path = self.state_dir / "watchdog-state.json"
        if not path.exists():
            return {}
        return json.loads(path.read_text())

    @unittest.skipUnless(Path('/usr/bin/xdpyinfo').exists(), 'X11 probe unavailable')
    def test_missing_display_does_not_start_qt_or_poison_state(self):
        self.write_bin("#!/bin/sh\ntouch '" + str(self.root/'started') + "'\nexit 7\n")
        result = self.run_watchdog({'UKUI_FENCES_MANAGED':'1','DISPLAY':':65530'})
        self.assertEqual(result.returncode, 1)
        self.assertFalse((self.root/'started').exists())
        self.assertEqual(self.state(), {})

    @unittest.skipUnless(shutil.which('Xvfb') and Path('/usr/bin/xdpyinfo').exists(), 'requires Xvfb')
    def test_real_display_crash_then_shutdown(self):
        server = subprocess.Popen(['Xvfb', '-displayfd', '1', '-screen', '0', '640x480x24',
                                   '-nolisten', 'tcp', '-noreset'], stdout=subprocess.PIPE, text=True)
        try:
            display = server.stdout.readline().strip()
            self.assertTrue(display.isdigit())
            env = {'UKUI_FENCES_MANAGED':'1', 'DISPLAY':':'+display}
            self.write_bin('#!/bin/sh\nexit 7\n')
            self.assertEqual(self.run_watchdog(env).returncode, 7)
            self.assertEqual(self.state()['shortCrashes'], 1)
            # Lose our own private X server while a previously stable child exits.
            self.write_bin('#!/bin/sh\nsleep 1\nkill -TERM %d\nsleep .15\nexit 1\n' % server.pid)
            result = self.run_watchdog(env)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertFalse(self.state()['safeMode'])
            self.assertEqual(self.state()['shortCrashes'], 0)
        finally:
            server.stdout.close()
            server.terminate()
            server.wait(timeout=4)

    def test_short_nonzero_crash_enters_safe_mode(self):
        self.write_bin("#!/bin/sh\nexit 7\n")
        result = self.run_watchdog()
        self.assertEqual(result.returncode, 7)
        data = self.state()
        self.assertTrue(data.get("safeMode"))
        self.assertEqual(data.get("shortCrashes"), 1)
        self.assertEqual(data.get("lastExitCode"), 7)

    def test_next_launch_injects_safe_mode_environment(self):
        self.state_dir.mkdir(parents=True)
        (self.state_dir / "watchdog-state.json").write_text(
            json.dumps({"shortCrashes": 1, "safeMode": True}))
        marker = self.root / "env.txt"
        self.write_bin(
            "#!/bin/sh\n"
            "printf '%s\\n' \"$UKUI_LIQUID_GLASS_NO_GL\" \"$UKUI_FENCES_SAFE_MODE\" > '"
            + str(marker) + "'\n"
            "exit 0\n")
        result = self.run_watchdog()
        self.assertEqual(result.returncode, 0)
        self.assertEqual(marker.read_text().splitlines(), ["1", "1"])
        data = self.state()
        self.assertFalse(data.get("safeMode"))
        self.assertEqual(data.get("shortCrashes"), 0)

    def test_stable_nonzero_exit_clears_safe_mode(self):
        self.state_dir.mkdir(parents=True)
        (self.state_dir / "watchdog-state.json").write_text(
            json.dumps({"shortCrashes": 2, "safeMode": True}))
        self.write_bin("#!/bin/sh\nsleep 1\nexit 3\n")
        result = self.run_watchdog(timeout=8)
        self.assertEqual(result.returncode, 3)
        data = self.state()
        self.assertFalse(data.get("safeMode"))
        self.assertEqual(data.get("shortCrashes"), 0)

    def test_sigterm_forwards_and_clears_state(self):
        pid_file = self.root / "child.pid"
        self.write_bin(
            "#!/usr/bin/python3\n"
            "import os, signal, time\n"
            "from pathlib import Path\n"
            "Path(%r).write_text(str(os.getpid()))\n"
            "signal.signal(signal.SIGTERM, lambda *_: os._exit(0))\n"
            "time.sleep(20)\n" % str(pid_file))
        proc = subprocess.Popen(
            [sys.executable, str(WATCHDOG), "--autostart"],
            env=self.env)
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline and not pid_file.exists():
            time.sleep(0.05)
        self.assertTrue(pid_file.exists(), "child did not start")
        child = int(pid_file.read_text())
        os.kill(proc.pid, signal.SIGTERM)
        self.assertEqual(proc.wait(timeout=4), 0)
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline and Path("/proc/%d" % child).exists():
            time.sleep(0.05)
        self.assertFalse(Path("/proc/%d" % child).exists())
        data = self.state()
        self.assertFalse(data.get("safeMode"))
        self.assertEqual(data.get("shortCrashes"), 0)

    def test_sighup_is_ignored(self):
        pid_file = self.root / "child.pid"
        self.write_bin(
            "#!/usr/bin/python3\n"
            "import os, time\n"
            "from pathlib import Path\n"
            "Path(%r).write_text(str(os.getpid()))\n"
            "time.sleep(20)\n" % str(pid_file))
        proc = subprocess.Popen(
            [sys.executable, str(WATCHDOG), "--autostart"],
            env=self.env)
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline and not pid_file.exists():
            time.sleep(0.05)
        self.assertTrue(pid_file.exists())
        child = int(pid_file.read_text())
        os.kill(proc.pid, signal.SIGHUP)
        time.sleep(0.3)
        self.assertIsNone(proc.poll())
        self.assertTrue(Path("/proc/%d" % child).exists())
        os.kill(proc.pid, signal.SIGTERM)
        proc.wait(timeout=4)


if __name__ == "__main__":
    unittest.main()
