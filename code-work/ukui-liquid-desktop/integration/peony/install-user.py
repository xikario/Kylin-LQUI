#!/usr/bin/env python3
"""Install the UKUI system-application X11 blur animation compatibility service."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

UNIT_NAME = 'ukui-peony-blur-compat.service'
AUTOSTART_NAME = 'ukui-peony-blur-compat.desktop'
EXEC_CONDITION = (
    "/bin/sh -c '[ -n \"${DISPLAY:-}\" ] && "
    "{ [ ! -x /usr/bin/xdpyinfo ] || /usr/bin/xdpyinfo >/dev/null 2>&1; }'"
)
AUTOSTART_ENTRY = f"""[Desktop Entry]
Type=Application
Name=UKUI system blur compatibility
Exec=/bin/sh -c "systemctl --user import-environment DISPLAY XAUTHORITY; systemctl --user is-enabled --quiet {UNIT_NAME} && systemctl --user --no-block start {UNIT_NAME} || true"
NoDisplay=true
OnlyShowIn=UKUI;
"""


def systemd_argument(value):
    value = (str(value).replace('%', '%%').replace('$', '$$')
             .replace('\\', '\\\\').replace('"', '\\"')
             .replace('\n', '\\n').replace('\r', '\\r'))
    return '"' + value + '"'


def write_atomic(path, data, mode):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
        os.fchmod(tmp.fileno(), mode)
        tmp_path = tmp.name
    try:
        os.replace(tmp_path, path)
    except Exception:
        if os.path.lexists(tmp_path):
            os.unlink(tmp_path)
        raise


def render_service(target):
    return (
        '[Unit]\n'
        'Description=UKUI system applications X11 blur animation compatibility\n'
        'After=graphical-session.target\n'
        'PartOf=graphical-session.target\n\n'
        '[Service]\n'
        f'ExecCondition={EXEC_CONDITION}\n'
        f'ExecStart=/usr/bin/python3 {systemd_argument(target)}\n'
        'Restart=on-failure\n'
        'RestartSec=3\n\n'
        '[Install]\n'
        'WantedBy=graphical-session.target\n'
    )


def has_display_in_user_manager():
    try:
        output = subprocess.check_output(
            ['systemctl', '--user', 'show-environment'],
            text=True,
            stderr=subprocess.DEVNULL,
        )
    except (OSError, subprocess.SubprocessError):
        return False
    return any(line.startswith('DISPLAY=') and len(line) > len('DISPLAY=')
               for line in output.splitlines())


def install(enable_only=False, home=None, config=None):
    home_dir = Path(home) if home is not None else Path.home()
    config_dir = (Path(config) if config is not None
                  else Path(os.environ.get('XDG_CONFIG_HOME') or (home_dir / '.config')))
    source = Path(__file__).with_name('blur_compat.py').resolve()
    target = home_dir / '.local/libexec/ukui-liquid-desktop/peony-blur-compat.py'
    service = config_dir / 'systemd/user' / UNIT_NAME
    autostart = config_dir / 'autostart' / AUTOSTART_NAME

    write_atomic(target, source.read_bytes(), 0o644)
    write_atomic(service, render_service(target).encode(), 0o644)
    write_atomic(autostart, AUTOSTART_ENTRY.encode(), 0o644)

    import_vars = [name for name in ('DISPLAY', 'XAUTHORITY') if os.environ.get(name)]
    if import_vars:
        subprocess.run(['systemctl', '--user', 'import-environment', *import_vars], check=True)
    subprocess.run(['systemctl', '--user', 'daemon-reload'], check=True)

    display_available = bool(os.environ.get('DISPLAY')) or has_display_in_user_manager()
    if enable_only or not display_available:
        subprocess.run(['systemctl', '--user', 'enable', UNIT_NAME], check=True)
    else:
        subprocess.run(['systemctl', '--user', 'enable', '--now', UNIT_NAME], check=True)
        subprocess.run(['systemctl', '--user', 'restart', UNIT_NAME], check=True)

    print('Installed:', service)
    print('Autostart:', autostart)
    return service, autostart


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        '--enable-only',
        action='store_true',
        help='Install and enable the user unit without starting or restarting it now.',
    )
    args = parser.parse_args(argv)
    install(enable_only=args.enable_only)


if __name__ == '__main__':
    main()
