#!/usr/bin/python3 -I
# Kylin-LQUI managed UKUI panel login entry
"""Route only UKUI's argument-free X11 panel request to our supervisor."""
import configparser
import os
from pathlib import Path
import sys

NATIVE = '/usr/bin/ukui-panel'
SESSION = '/usr/bin/ukui-session'


def session_parent():
    parent = Path('/proc') / str(os.getppid())
    return parent.stat().st_uid == os.getuid() and os.readlink(parent / 'exe') == SESSION


def enabled(path, program):
    if path.is_symlink() or not path.is_file() or path.stat().st_uid != os.getuid():
        return False
    data = configparser.ConfigParser(interpolation=None, delimiters=('=',))
    data.optionxform = str  # Desktop entry keys (including localized names) are case sensitive.
    data.read(path, encoding='utf-8')
    entry = data['Desktop Entry']
    return (entry.get('Type') == 'Application' and
            entry.get('X-LiquidPanel-Managed') == 'true' and
            not entry.getboolean('Hidden', False) and
            entry.getboolean('X-GNOME-Autostart-enabled', True) and
            entry.get('Exec') in (str(program), '"' + str(program) + '"'))


def direct_launcher():
    if not os.environ.get('DISPLAY') or os.environ.get('XDG_SESSION_TYPE') != 'x11' or not session_parent():
        return None
    home = Path.home()
    config = Path(os.environ.get('XDG_CONFIG_HOME') or home / '.config') / 'autostart'
    launcher = home / '.local/bin/ukui-panel-liquid'
    helper = home / '.local/bin/ukui-panel-liquid-session'
    if not (enabled(config / 'ukui-panel.desktop', launcher) and
            enabled(config / 'ukui-panel-liquid-session.desktop', helper)):
        return None
    if (not launcher.is_symlink() and launcher.is_file() and
            launcher.stat().st_uid == os.getuid() and os.access(launcher, os.X_OK)):
        return str(launcher)
    return None


def main(args):
    if not args:
        try:
            launcher = direct_launcher()
            if launcher:
                # Keep UKUI's child PID; the supervisor checks compatibility and
                # starts the host by absolute path, including on native fallback.
                os.execv(launcher, [launcher])
        except (OSError, KeyError, ValueError, configparser.Error):
            pass  # Missing /proc, broken entries or a failed exec: retain OEM behavior.
    os.execv(NATIVE, [NATIVE, *args])


if __name__ == '__main__':
    main(sys.argv[1:])
