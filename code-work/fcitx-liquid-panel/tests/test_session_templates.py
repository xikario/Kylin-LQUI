#!/usr/bin/python3
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import manage


class Templates(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.unit = self.root/'units'/manage.FCITX_USER_UNIT.name
        for mock in (patch.object(manage,'FCITX_USER_UNIT',self.unit),patch.object(manage.subprocess,'run')):
            mock.start()
            self.addCleanup(mock.stop)

    def test_installed_and_development_sources(self):
        template = manage.session_template(self.unit.name)
        manage.ensure_systemd_unit()
        self.assertEqual(self.unit.read_bytes(), template)
        (self.root/'systemd').mkdir()
        (self.root/'systemd'/self.unit.name).write_bytes(template+b'# old release\n')
        with patch.object(manage,'ROOT',self.root):
            manage.ensure_systemd_unit()
            self.assertEqual(self.unit.read_bytes(), template)
        self.assertIn(b'X-Kylin-Lqui-Systemd=true', manage.session_template('fcitx-liquid-panel-user.desktop'))

    def test_foreign_config_untouched(self):
        self.unit.parent.mkdir()
        self.unit.write_text('custom')
        with self.assertRaises(RuntimeError): manage.ensure_systemd_unit()
        self.assertEqual(self.unit.read_text(), 'custom')
        manage.subprocess.run.assert_not_called()


if __name__ == '__main__': unittest.main()
