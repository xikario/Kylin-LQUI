import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

import install_im_launch as compat


class InputLaunch(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)/'user with spaces'
        self.vendor = Path(tmp.name)/'vendor.desktop'
        self.vendor.write_text(compat.ORIGINAL)

    def plan(self):
        return compat.plan(self.home, self.home/'.config', self.vendor)

    def test_custom_autostart_and_updated_vendor_are_not_overwritten(self):
        path = self.plan()[1][0]
        path.parent.mkdir(parents=True)
        path.write_text('[Desktop Entry]\nHidden=true\n')
        self.assertFalse(self.plan())
        path.unlink()
        self.vendor.write_text(compat.ORIGINAL.replace('sh -c', '/bin/sh -c'))
        self.assertFalse(self.plan())

    def test_single_executable_preserves_wayland_condition(self):
        (helper, script, mode), (entry, text, _) = self.plan()
        self.assertEqual(entry.name, 'im-launch.desktop')
        self.assertEqual(shlex.split(text.splitlines()[2][5:]), [str(helper)])
        helper.parent.mkdir(parents=True)
        # Never start or reconfigure an input method in this test.
        ibus = self.home/'ibus-daemon'
        helper.write_text(script.replace('/usr/bin/ibus-daemon', shlex.quote(str(ibus))))
        helper.chmod(mode)
        fake = self.home/'im-launch'
        fake.write_text('#!/bin/sh\necho "$IM_CONFIG_CHECK_ENV:$1"\n')
        fake.chmod(0o755)
        def run(session):
            return subprocess.check_output([str(helper)], text=True, env={
                'PATH': str(self.home) + ':/usr/bin:/bin', 'XDG_SESSION_TYPE':session})
        self.assertEqual(run('x11'), '')
        self.assertEqual(run('wayland'), '1:true\n')
        ibus.touch()
        self.assertEqual(run('wayland'), '')


if __name__ == '__main__': unittest.main()
