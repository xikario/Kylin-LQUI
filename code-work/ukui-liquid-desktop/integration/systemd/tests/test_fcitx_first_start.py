#!/usr/bin/python3
"""Exercise the input unit's real stdout setup without starting an input daemon."""
import configparser
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class FcitxFirstStartTest(unittest.TestCase):
    def ctl(self, *args, check=True):
        return subprocess.run(['systemctl', '--user', *args], check=check,
                              capture_output=True, text=True, timeout=10)

    def test_start_without_a_preexisting_state_directory(self):
        runtime = os.environ.get('XDG_RUNTIME_DIR')
        if not runtime or self.ctl('show-environment', check=False).returncode:
            self.skipTest('A running systemd user manager is required')
        templates = Path(__file__).resolve().parents[1]
        template = configparser.ConfigParser(interpolation=None, strict=False)
        template.read(templates / 'fcitx-liquid-panel.service')
        units = Path(runtime) / 'systemd/user'
        units.mkdir(mode=0o700, parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=runtime, prefix='lqui-fcitx-first-') as temp:
            root = Path(temp)
            state = root / 'missing-state'
            marker = root / 'started'
            unit = units / (root.name + '.service')
            # Keep the real output targets. Rebase legacy file destinations to
            # a fresh fixture directory so this also fails on an upgraded host.
            output = '\n'.join(f'{key}={template["Service"][key]}'
                               for key in ('StandardOutput', 'StandardError')
                               if key in template['Service'])
            output = output.replace('%h/.local/state/fcitx-liquid-panel', str(state))
            unit.write_text(f'''[Service]
Type=oneshot
RemainAfterExit=yes
{output}
ExecCondition=/usr/bin/test ! -e {state}
ExecStartPre=/bin/mkdir {state}
ExecStart=/bin/touch {marker}
''')
            try:
                self.ctl('daemon-reload')
                result = self.ctl('start', unit.name, check=False)
                status = self.ctl('show', '-p', 'Result', unit.name).stdout
                if not marker.is_file():
                    journal = subprocess.run(['journalctl', '--user', '-u', unit.name,
                                              '--no-pager', '-n', '12'], check=False,
                                             capture_output=True, text=True, timeout=10)
                    self.fail(result.stderr + status + journal.stdout)
                self.assertEqual(status.strip(), 'Result=success')
            finally:
                self.ctl('stop', unit.name, check=False)
                unit.unlink(missing_ok=True)
                self.ctl('daemon-reload')


if __name__ == '__main__':
    unittest.main()
