#!/usr/bin/env python3
"""Procfs session PID matcher must never use broad command-line greps."""
import os
import signal
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
import sys
sys.path.insert(0, str(ROOT))
import find_session_pids as finder


class FakeProc:
    def __init__(self, uid=None):
        self.folder = tempfile.TemporaryDirectory(prefix="procfs-")
        self.root = Path(self.folder.name)
        self.uid = os.getuid() if uid is None else uid

    def close(self):
        self.folder.cleanup()

    def add(self, pid, *, exe=None, argv=None, ppid=1, comm="proc", state="S", uid=None):
        directory = self.root / str(pid)
        directory.mkdir()
        os.chown(directory, uid if uid is not None else self.uid, -1)
        if exe is not None:
            target = self.root / "exes"
            target.mkdir(exist_ok=True)
            real = target / exe.replace("/", "_")
            if not real.exists():
                real.write_text("x")
            (directory / "exe").symlink_to(real)
            # Store the intended absolute exe path beside the symlink.
            (directory / "exe.path").write_text(exe)
        if argv is not None:
            (directory / "cmdline").write_bytes(b"\0".join(os.fsencode(a) for a in argv) + b"\0")
        (directory / "stat").write_text("%s (%s) %s %s 0" % (pid, comm, state, ppid))
        return directory


class FindSessionPidsTests(unittest.TestCase):
    def setUp(self):
        self.proc = FakeProc()
        self.addCleanup(self.proc.close)
        self.original_read_exe = finder.read_exe
        finder.read_exe = lambda proc: (
            (proc / "exe.path").read_text() if (proc / "exe.path").is_file() else self.original_read_exe(proc)
        )
        self.addCleanup(lambda: setattr(finder, "read_exe", self.original_read_exe))

    def find(self, kind, skip=(9,)):
        return finder.find_pids(
            kind,
            proc_root=self.proc.root,
            uid=self.proc.uid,
            skip_pids=set(skip),
        )

    def test_dock_matches_exe_suffix_despite_truncated_comm(self):
        self.proc.add(42, exe="/home/u/.local/bin/kylin-liquid-dock", comm="kylin-liquid-do",
                      argv=["/home/u/.local/bin/kylin-liquid-dock"])
        self.assertEqual(self.find("dock"), [42])

    def test_dock_ignores_runner_cmdline_that_only_mentions_the_name(self):
        self.proc.add(
            3800,
            exe="/usr/bin/bash",
            comm="bash",
            argv=["bash", "-c", "kylin-switch-dock and kylin-liquid-dock and ukui-panel-liquid"],
        )
        self.assertEqual(self.find("dock"), [])
        self.assertEqual(self.find("liquid-supervisor"), [])
        self.assertEqual(self.find("native-panel"), [])

    def test_liquid_supervisor_requires_python_argv0_and_exact_script(self):
        self.proc.add(
            101,
            exe="/usr/bin/python3",
            comm="python3",
            argv=["/usr/bin/python3", "/home/u/.local/bin/ukui-panel-liquid", "--retry-liquid"],
        )
        self.proc.add(
            102,
            exe="/usr/bin/python3",
            comm="python3",
            argv=["python3", "/home/u/.local/lib/ukui-panel-liquid/calendar/calendar_popup.py"],
        )
        self.proc.add(
            103,
            exe="/usr/bin/python3",
            comm="python3",
            argv=["python3", "grok-runner.mjs", "stop ukui-panel-liquid"],
        )
        self.assertEqual(self.find("liquid-supervisor"), [101])

    def test_native_panel_matches_exact_usr_bin_exe(self):
        self.proc.add(7, exe="/usr/bin/ukui-panel", comm="ukui-panel")
        self.proc.add(8, exe="/home/u/.local/bin/ukui-panel", comm="ukui-panel")
        self.assertEqual(self.find("native-panel"), [7])

    def test_deleted_exe_suffix_still_matches_dock(self):
        self.proc.add(55, exe="/home/u/.local/bin/kylin-liquid-dock (deleted)", comm="kylin-liquid-do")
        self.assertEqual(self.find("dock"), [55])

    def test_skips_self_and_ancestors_even_if_exe_matches(self):
        self.proc.add(1, exe="/sbin/init", comm="init")
        self.proc.add(10, exe="/home/u/.local/bin/kylin-liquid-dock", comm="kylin-liquid-do", ppid=1)
        self.proc.add(11, exe="/usr/bin/python3", comm="python3", ppid=10,
                      argv=["python3", "/tmp/find_session_pids.py", "dock"])
        found = finder.find_pids(
            "dock",
            proc_root=self.proc.root,
            uid=self.proc.uid,
            skip_pids=finder.ancestor_pids(self.proc.root, start_pid=11),
        )
        self.assertEqual(found, [])

    def test_skips_zombies(self):
        self.proc.add(3, exe="/home/u/.local/bin/kylin-liquid-dock", comm="kylin-liquid-do", state="Z")
        self.assertEqual(self.find("dock"), [])

    def test_stop_sends_term_then_kill_only_to_original_confirmed_pids(self):
        events = []
        alive = {42, 43}

        def killer(pid, sig):
            events.append((pid, sig))
            if sig == signal.SIGKILL:
                alive.discard(pid)

        def still(pid):
            return pid in alive

        clocks = iter([0.0, 0.0, 2.0, 2.0])
        finder.stop_pids(
            [42, 43, 99],
            timeout=2.0,
            killer=killer,
            sleeper=lambda _s: None,
            clock=lambda: next(clocks),
            still_running=still,
            skip_pids={99},
        )
        self.assertEqual(events, [
            (42, signal.SIGTERM),
            (43, signal.SIGTERM),
            (42, signal.SIGKILL),
            (43, signal.SIGKILL),
        ])

    def test_stop_does_not_kill_if_term_reaped_the_process(self):
        events = []
        alive = {42}

        def killer(pid, sig):
            events.append((pid, sig))
            alive.discard(pid)

        finder.stop_pids(
            [42],
            timeout=2.0,
            killer=killer,
            sleeper=lambda _s: None,
            clock=lambda: 0.0,
            still_running=lambda pid: pid in alive,
            skip_pids=set(),
        )
        self.assertEqual(events, [(42, signal.SIGTERM)])

    def test_switch_dock_script_has_no_broad_pkill(self):
        text = (ROOT / "switch-dock.sh").read_text()
        self.assertNotIn("pkill -f", text)
        self.assertNotIn("pgrep -f", text)
        self.assertIn("find_session_pids.py", text)


if __name__ == "__main__":
    unittest.main()
