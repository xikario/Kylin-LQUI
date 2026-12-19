#!/usr/bin/python3
"""Compatibility override only for the shipped, single-quoted im-launch entry."""
import os
from pathlib import Path
import tempfile

VENDOR = Path('/etc/xdg/autostart/im-launch.desktop')
ORIGINAL = '''[Desktop Entry]
Name=im-launch
Exec=sh -c 'if ! [ -e "/usr/bin/ibus-daemon" ] && [ "x$XDG_SESSION_TYPE" = "xwayland" ] ; then exec env IM_CONFIG_CHECK_ENV=1 im-launch true; fi'
TryExec=im-launch
Type=Application
NoDisplay=true
'''
SCRIPT = '''#!/bin/sh
# Kylin-LQUI: preserve the distribution's im-config Wayland condition.
if [ ! -e /usr/bin/ibus-daemon ] && [ "${XDG_SESSION_TYPE:-}" = wayland ]; then
    exec env IM_CONFIG_CHECK_ENV=1 im-launch true
fi
'''


def plan(home, config, vendor=VENDOR):
    helper = home/'.local/libexec/ukui-liquid-desktop/im-launch-compat'
    entry = config/'autostart/im-launch.desktop'
    if not vendor.is_file() or vendor.read_text().strip() != ORIGINAL.strip():
        return []
    escaped = str(helper).replace('%', '%%')
    for char in ('\\', '"', '`', '$'):
        escaped = escaped.replace(char, '\\' + char)
    command = 'Exec="' + escaped.replace('\\', '\\\\') + '"'
    text = ORIGINAL.replace(ORIGINAL.splitlines()[2], command) + 'X-Kylin-Lqui-Managed=true\n'
    files = [(helper, SCRIPT, 0o755), (entry, text, 0o644)]
    for path, body, mode in files:
        if path.is_symlink() or (path.exists() and (not path.is_file() or path.read_text() != body)):
            return []  # Respect local overrides, including Hidden=true.
    return files


def install():
    home = Path.home()
    config = Path(os.environ.get('XDG_CONFIG_HOME') or (home/'.config'))
    for dest, text, mode in plan(home, config):
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as tmp:
            tmp.write(text.encode()); os.fchmod(tmp.fileno(), mode)
        os.replace(tmp.name, dest)


if __name__ == '__main__':
    install()
