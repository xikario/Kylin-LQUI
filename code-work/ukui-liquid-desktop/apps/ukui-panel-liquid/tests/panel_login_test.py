"""The optional UKUI entry must not redirect ordinary ukui-panel invocations."""
import importlib.util
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import call, patch

spec = importlib.util.spec_from_file_location('panel_login', Path(__file__).resolve().parents[1] / 'scripts/panel-login.py')
login = importlib.util.module_from_spec(spec)
spec.loader.exec_module(login)


class LoginEntryTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        home = Path(temp.name) / '测试 home'
        self.launcher = home / '.local/bin/ukui-panel-liquid'
        self.launcher.parent.mkdir(parents=True)
        self.launcher.touch(mode=0o755)
        config = home / 'custom config'
        startup = config / 'autostart'
        startup.mkdir(parents=True)
        self.panel = startup / 'ukui-panel.desktop'
        self.helper = startup / 'ukui-panel-liquid-session.desktop'
        for path, suffix in ((self.panel, ''), (self.helper, '-session')):
            path.write_text('[Desktop Entry]\nType=Application\nX-LiquidPanel-Managed=true\n'
                            'Exec="%s%s"\n' % (self.launcher, suffix))
        env = patch.dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(config),
                         DISPLAY=':91', XDG_SESSION_TYPE='x11')
        env.start()
        self.addCleanup(env.stop)
        parent = patch.object(login.os, 'readlink', return_value=login.SESSION)
        self.parent = parent.start()
        self.addCleanup(parent.stop)

    def dispatch(self, *args, fail=False):
        # A successful exec does not return.
        with patch.object(login.os, 'execv', side_effect=[OSError(), SystemExit()] if fail else SystemExit()) as execv:
            with self.assertRaises(SystemExit):
                login.main(list(args))
            return execv.call_args_list

    def native(self, *args):
        self.assertEqual(self.dispatch(*args), [call(login.NATIVE, [login.NATIVE, *args])])

    def test_direct_and_exec_failure(self):
        launch = call(str(self.launcher), [str(self.launcher)])
        self.assertEqual(self.dispatch(), [launch])
        self.assertEqual(self.dispatch(fail=True), [launch, call(login.NATIVE, [login.NATIVE])])

    def test_manual_other_uid_no_proc_and_arguments(self):
        self.native('--help', 'two words', '')
        self.parent.assert_not_called()
        with patch.object(login.os, 'getuid', return_value=os.getuid() + 1):
            self.native()
        self.parent.return_value = '/tmp/ukui-session'
        self.native()
        self.parent.side_effect = PermissionError()
        self.native()

    def test_x11_only(self):
        for overrides in ({'DISPLAY': ''}, {'XDG_SESSION_TYPE': 'wayland'}, {'XDG_SESSION_TYPE': ''}):
            with patch.dict(os.environ, overrides):
                self.native()

    def test_both_entries_must_be_enabled_managed_and_exact(self):
        for path in (self.panel, self.helper):
            saved = path.read_bytes()
            for value in (saved + b'Hidden=true\n', saved + b'X-GNOME-Autostart-enabled=false\n',
                          saved.replace(b'Managed=true', b'Managed=false'), saved.replace(b'Exec=', b'Exec=env '),
                          saved + b'Exec=/usr/bin/ukui-panel\n', saved + b'Hidden=bad\n', b'\xff', b''):
                with self.subTest(path=path, value=value):
                    path.write_bytes(value)
                    self.native()
            path.unlink()
            self.native()
            path.write_bytes(saved)

    def test_missing_non_executable_or_linked_supervisor(self):
        self.launcher.chmod(0o644)
        self.native()
        self.launcher.unlink()
        self.native()
        self.launcher.symlink_to('/usr/bin/true')
        self.native()


if __name__ == '__main__':
    unittest.main()
