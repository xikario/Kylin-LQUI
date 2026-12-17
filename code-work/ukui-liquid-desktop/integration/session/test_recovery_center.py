#!/usr/bin/python3
"""Fault injection for the repair plan. No connection to a real desktop."""
import subprocess
import unittest
from unittest.mock import patch
import recovery as r


class PanelSafety(unittest.TestCase):
    @patch.object(r.os, 'access', return_value=True)
    @patch.object(r.os, 'kill')
    @patch.object(r, 'start')
    @patch.object(r, 'panel_launchers', return_value=[])
    @patch.object(r, 'panel_status')
    def test_duplicate_hidden_panels_are_preserved(self, status, launchers, start, kill, access):
        status.return_value = dict(taskbar='missing-or-duplicate', taskbarHosts=2,
                                   visibleTaskbarHosts=0)
        with self.assertRaisesRegex(RuntimeError, '多个任务栏'):
            r.panel(False)
        kill.assert_not_called()
        start.assert_not_called()


class RecoveryPlan(unittest.TestCase):
    def setUp(self):
        self.state = dict(fences=17, native=False, managed=True, trial=False,
                          visibleTaskbarHosts=1, menu=True)
        for name in ['status', 'wait_for', 'run', 'start', 'Session', 'panel', 'client_surfaces']:
            mocked = patch.object(r, name)
            mocked.start()
            self.addCleanup(mocked.stop)
        r.status.return_value = self.state

    def test_healthy_is_untouched(self):
        r.repair('rescue')
        r.run.assert_not_called()
        r.panel.assert_not_called()
        r.start.assert_not_called()

    def test_all_missing(self):
        self.state.update(fences=0, managed=False, visibleTaskbarHosts=0, menu=False)
        r.repair('rescue')
        r.run.assert_called_once_with(r.sys.executable, r.BRIDGE, '--ensure-native')
        r.panel.assert_called_once_with(False)
        r.start.assert_called_once_with(r.BIN/'ukui-kaishicaidan-launcher','--autostart')

    def test_other_repairs_continue_after_failure(self):
        self.state.update(fences=0, visibleTaskbarHosts=0, menu=False)
        r.run.side_effect = subprocess.TimeoutExpired('fixture', 1)
        with self.assertRaises(RuntimeError):
            r.repair('rescue')
        r.panel.assert_called_once_with(False)
        r.start.assert_called_once()

    def test_visible_dialog_prevents_handoff(self):
        r.client_surfaces.return_value = [dict(viewable=True,desktop=False)]
        with self.assertRaises(RuntimeError):
            r.repair('native')
        r.run.assert_not_called()

    def test_trial_prevents_second_takeover(self):
        self.state['trial'] = True
        with self.assertRaises(RuntimeError):
            r.repair('fences')
        r.run.assert_not_called()


if __name__=='__main__':unittest.main()
