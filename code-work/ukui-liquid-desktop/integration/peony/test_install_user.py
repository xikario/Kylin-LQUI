#!/usr/bin/env python3
import importlib.util
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

INSTALLER_PATH = Path(__file__).with_name('install-user.py')
SPEC = importlib.util.spec_from_file_location('peony_install_user', INSTALLER_PATH)
INSTALLER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(INSTALLER)


class InstallUserTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.home = Path(self.tmp.name) / 'user home'
        self.config = self.home / 'custom-config'

    def test_writes_unit_and_autostart_and_respects_xdg_config_home(self):
        with patch.dict(os.environ, {'DISPLAY': ':0', 'XAUTHORITY': '/tmp/xauth', 'XDG_CONFIG_HOME': str(self.config)}, clear=False), \
             patch.object(INSTALLER.subprocess, 'run') as run:
            service, autostart = INSTALLER.install(home=self.home)

        helper = self.home / '.local/libexec/ukui-liquid-desktop/peony-blur-compat.py'
        self.assertTrue(helper.is_file())
        self.assertEqual(service, self.config / 'systemd/user/ukui-peony-blur-compat.service')
        self.assertEqual(autostart, self.config / 'autostart/ukui-peony-blur-compat.desktop')

        unit_text = service.read_text()
        self.assertIn('ExecCondition=', unit_text)
        self.assertIn(INSTALLER.systemd_argument(helper), unit_text)
        self.assertIn('WantedBy=graphical-session.target', unit_text)

        desktop_text = autostart.read_text()
        self.assertIn('OnlyShowIn=UKUI;', desktop_text)
        self.assertIn('is-enabled --quiet ukui-peony-blur-compat.service', desktop_text)

        calls = [call.args[0] for call in run.call_args_list]
        self.assertEqual(calls, [
            ['systemctl', '--user', 'import-environment', 'DISPLAY', 'XAUTHORITY'],
            ['systemctl', '--user', 'daemon-reload'],
            ['systemctl', '--user', 'enable', '--now', 'ukui-peony-blur-compat.service'],
            ['systemctl', '--user', 'restart', 'ukui-peony-blur-compat.service'],
        ])

    def test_headless_skips_import_and_only_enables(self):
        env = {'DISPLAY': '', 'XAUTHORITY': '', 'XDG_CONFIG_HOME': str(self.config)}
        with patch.dict(os.environ, env, clear=False), \
             patch.object(INSTALLER.subprocess, 'check_output', return_value='HOME=/home/test\n'), \
             patch.object(INSTALLER.subprocess, 'run') as run:
            INSTALLER.install(home=self.home)

        calls = [call.args[0] for call in run.call_args_list]
        self.assertEqual(calls, [
            ['systemctl', '--user', 'daemon-reload'],
            ['systemctl', '--user', 'enable', 'ukui-peony-blur-compat.service'],
        ])

    def test_enable_only_with_display_does_not_restart(self):
        env = {'DISPLAY': ':0', 'XAUTHORITY': '', 'XDG_CONFIG_HOME': str(self.config)}
        with patch.dict(os.environ, env, clear=False), \
             patch.object(INSTALLER.subprocess, 'run') as run:
            INSTALLER.install(enable_only=True, home=self.home)

        calls = [call.args[0] for call in run.call_args_list]
        self.assertEqual(calls, [
            ['systemctl', '--user', 'import-environment', 'DISPLAY'],
            ['systemctl', '--user', 'daemon-reload'],
            ['systemctl', '--user', 'enable', 'ukui-peony-blur-compat.service'],
        ])


if __name__ == '__main__':
    unittest.main()
