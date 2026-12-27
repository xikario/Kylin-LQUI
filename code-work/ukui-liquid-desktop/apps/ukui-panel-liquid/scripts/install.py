#!/usr/bin/env python3
"""Install an opt-in user session entry with rollback; never replace packaged binaries."""
from pathlib import Path
import datetime
import hashlib
import json
import os
import shutil
import tempfile
import fcntl
import base64
import configparser
import subprocess

CALENDAR_FILES = ('calendar_popup.py', 'calendar_data.py', 'drop_todo.py', 'calendar_snapshot.py',
                  'chinese_calendar.py', 'holiday_sync.py', 'lunar_hko_reference.json', 'china_holidays_2026.json',
                  'calendar_appearance.py', 'glass_widgets.py', 'native_glass.py', 'effects_policy.py', 'popup_style.py', 'liblqui-glass-bridge.so')

def calendar_source(root, name):
    if name in ('calendar_popup.py','calendar_data.py','drop_todo.py','calendar_appearance.py'):return root / 'scripts' / name
    if name in ('glass_widgets.py','native_glass.py','effects_policy.py','popup_style.py'):return root.parent / 'kylin-lqui-settings' / name
    if name=='liblqui-glass-bridge.so':return root / 'build' / name
    return root.parent / 'ukui-fences/scripts' / name

def destinations(home):
    return [
        home / '.config/autostart/ukui-panel.desktop',
        home / '.local/bin/ukui-panel-liquid',
        home / '.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so',
        home / '.config/autostart/ukui-panel-liquid-session.desktop',
        home / '.local/bin/ukui-panel-liquid-session',
        home / '.local/bin/ukui-panel-liquid-restore',
        home / '.local/bin/ukui-liquid-effects-trial',
        home / '.local/lib/ukui-panel-liquid/liblqui-calendar-geometry-bridge.so',
    ] + [home / '.local/bin/lqui-calendar'] + [
        home / '.local/lib/ukui-panel-liquid/calendar' / name for name in CALENDAR_FILES] + [
        home / '.local/lib/ukui-panel-liquid/liblqui-panel-dbus-guard.so',
        home / '.local/lib/ukui-panel-liquid/lqui-panel-material-worker']


def desktop_exec(path):
    value = str(path).replace('%', '%%')
    for char in ('\\', '"', '`', '$'):
        value = value.replace(char, '\\' + char)
    # Desktop entry string unescaping precedes Exec argument unquoting.
    value = value.replace('\\', '\\\\')
    return '"' + value + '"'


def login_files(root, home, system_desktop, direct_login):
    """Render the uninstaller and optionally add a new, never-replaced PATH entry."""
    restore = (root / 'scripts/restore.py').read_bytes()
    entry = home / '.local/bin/ukui-panel'
    source = (root / 'scripts/panel-login.py').read_bytes()
    restore = restore.replace(b'@LQUI_LOGIN_SHA256@', hashlib.sha256(source).hexdigest().encode())
    extra = []
    if direct_login:
        data = configparser.ConfigParser(interpolation=None, delimiters=('=',))
        data.optionxform = str
        data.read(system_desktop, encoding='utf-8')
        panel = data['Desktop Entry']
        if panel.get('Exec') != 'ukui-panel' or panel.get('X-UKUI-Autostart-Phase') != 'Panel':
            raise ValueError('Direct login requires an OEM Panel entry with Exec=ukui-panel')
        if os.path.lexists(entry):
            if (entry.is_symlink() or not entry.is_file() or entry.stat().st_uid != os.getuid()
                    or not os.access(entry, os.X_OK) or entry.stat().st_size != len(source)
                    or entry.read_bytes() != source):
                raise FileExistsError('Refusing to replace existing panel command: ' + str(entry))
        else:
            extra.append((entry, source, 0o755))
    return restore, extra


def host_abi_libraries(system_binary):
    """Find installed ABI dependencies, preferring the panel loader's choices."""
    def output(argv):
        try:
            return subprocess.check_output(argv, text=True, stderr=subprocess.DEVNULL, timeout=5)
        except (OSError, subprocess.SubprocessError):
            return ''

    exact = ('libKF5WindowSystem.so.5', 'libQt5DBus.so.5')
    resolved = {}
    # ldd and ldconfig -p both report `soname ... => /absolute/path`.
    for argv in (['/usr/bin/ldd', str(system_binary)], ['/sbin/ldconfig', '-p']):
        for line in output(argv).splitlines():
            name, arrow, target = line.strip().partition(' => ')
            if not arrow or not name:
                continue
            name = name.split()[0]
            if name in resolved or not (name in exact or name.startswith('libkysdk-waylandhelper.so.')):
                continue
            library = Path(target.split(' (', 1)[0])
            if library.is_absolute() and library.is_file():
                # Hash the resolved file through its loader path so a future
                # soname symlink retarget also invalidates the manifest.
                resolved[name] = library
    return resolved.values()


def prepare(root, home, system_desktop, system_binary, direct_login=False):
    """Read every required input before creating a backup or touching user files."""
    paths = destinations(home)
    plugin = (root / 'build/plugins/styles/libukuiliquidpanel.so').read_bytes()
    wrapper = (root / 'scripts/ukui-panel-liquid').read_bytes()
    session = (root / 'scripts/session-start.py').read_bytes()
    restore, extra = login_files(root, home, system_desktop, direct_login)
    effects_trial = (root / 'build/ukui-liquid-effects-trial').read_bytes()
    calendar_bridge = (root / 'build/liblqui-calendar-geometry-bridge.so').read_bytes()
    dbus_guard = (root / 'build/liblqui-panel-dbus-guard.so').read_bytes()
    material_worker = (root / 'build/lqui-panel-material-worker').read_bytes()
    calendar_launcher = (root / 'scripts/lqui-calendar').read_bytes()
    calendar_files = [calendar_source(root,name).read_bytes() for name in CALENDAR_FILES]
    template = system_desktop.read_text()
    binary_hash = hashlib.sha256(system_binary.read_bytes()).hexdigest()
    host={str(system_binary):binary_hash}
    if system_binary==Path('/usr/bin/ukui-panel'):
        for library in (*Path('/usr/lib').glob('*/ukui-panel/*.so'), *host_abi_libraries(system_binary)):
            host[str(library)]=hashlib.sha256(library.read_bytes()).hexdigest()
    wrapper=wrapper.replace(b'@LQUI_HOST_MANIFEST@',base64.b64encode(json.dumps(host,sort_keys=True).encode()))
    wrapper=wrapper.replace(b'@LQUI_PLUGIN_SHA256@',hashlib.sha256(plugin).hexdigest().encode())
    wrapper=wrapper.replace(b'@LQUI_CALENDAR_BRIDGE_SHA256@',hashlib.sha256(calendar_bridge).hexdigest().encode())
    wrapper=wrapper.replace(b'@LQUI_DBUS_GUARD_SHA256@',hashlib.sha256(dbus_guard).hexdigest().encode())
    lines = template.splitlines()
    section = ''
    found = False
    for index, line in enumerate(lines):
        if line.startswith('['):
            section = line
        if section == '[Desktop Entry]' and line.startswith('Exec='):
            lines[index] = 'Exec=' + desktop_exec(paths[1])
            found = True
    if not found:
        raise ValueError('system panel desktop entry has no Exec field')
    # Insert in the main group, before any optional desktop action group.
    lines = [line for line in lines if not line.startswith('X-LiquidPanel-Managed=')]
    next_group = next((i for i, line in enumerate(lines) if i and line.startswith('[')), len(lines))
    lines.insert(next_group, 'X-LiquidPanel-Managed=true')
    panel_entry = ('\n'.join(lines) + '\n').encode()
    session_entry = (
        '[Desktop Entry]\nType=Application\nName=液态面板登录恢复\n'
        'Exec=' + desktop_exec(paths[4]) + '\nTerminal=false\nOnlyShowIn=UKUI;\nNoDisplay=true\n'
        'X-UKUI-Autostart-Phase=Application\nX-UKUI-AutoRestart=false\nX-LiquidPanel-Managed=true\n'
    ).encode()
    return list(zip(paths, [panel_entry, wrapper, plugin, session_entry, session, restore, effects_trial,calendar_bridge,calendar_launcher]+calendar_files+[dbus_guard,material_worker],
                    [0o644, 0o755, 0o755, 0o644, 0o755, 0o755, 0o755,0o755,0o755]+[0o644]*len(calendar_files)+[0o755,0o755])) + extra, binary_hash


def mkdir_tracked(directory, created):
    missing = []
    current = directory
    while not current.exists():
        missing.append(current)
        current = current.parent
    for path in reversed(missing):
        path.mkdir()
        created.append(path)


def stage_bytes(destination, data, mode):
    fd, name = tempfile.mkstemp(prefix='.' + destination.name + '-', suffix='.new', dir=str(destination.parent))
    staged = Path(name)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        staged.chmod(mode)
        return staged
    except BaseException:
        staged.unlink()
        raise


def restore_backup(backup, destination):
    fd, name = tempfile.mkstemp(prefix='.' + destination.name + '-rollback-', dir=str(destination.parent))
    os.close(fd)
    staged = Path(name)
    try:
        if backup.is_symlink():
            staged.unlink()
        shutil.copy2(backup, staged, follow_symlinks=False)
        os.replace(str(staged), str(destination))
    finally:
        if os.path.lexists(str(staged)):
            staged.unlink()


def remove_if_exists(path):
    try:
        path.unlink()
    except FileNotFoundError:
        pass


def install(root, home, system_desktop=Path('/etc/xdg/autostart/ukui-panel.desktop'),
            system_binary=Path('/usr/bin/ukui-panel'), direct_login=False):
    root, home = Path(root), Path(home)
    plan, binary_hash = prepare(root, home, Path(system_desktop), Path(system_binary), direct_login)
    return publish(root, home, plan, binary_hash)


def publish(root, home, plan, binary_hash):
    releases = root / 'releases'
    releases.mkdir(parents=True, exist_ok=True)
    with (releases / '.install.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        release = Path(tempfile.mkdtemp(prefix=datetime.datetime.now().strftime('%Y%m%d-%H%M%S-'), dir=str(releases)))
        created, staged, committed, backups = [], {}, [], {}
        manifest = {'backup': str(release), 'installed': [str(p) for p, _, _ in plan],
                    'system_binary_sha256': binary_hash}
        try:
            # Back up every managed target, including the recovery helper.
            for index, (destination, _, _) in enumerate(plan):
                if os.path.lexists(str(destination)):
                    if destination.is_dir():
                        raise IsADirectoryError(str(destination))
                    backup = release / 'managed' / ('%02d-' % index + destination.name)
                    backup.parent.mkdir(exist_ok=True)
                    shutil.copy2(destination, backup, follow_symlinks=False)
                    backups[destination] = backup
                else:
                    backups[destination] = None
            for name in ['panel.conf', 'panel-commission.ini', 'liquid-panel.ini']:
                source = home / '.config/ukui' / name
                if source.is_file():
                    config_backup = release / 'config' / name
                    config_backup.parent.mkdir(exist_ok=True)
                    shutil.copy2(source, config_backup)
            (release / 'before.json').write_text(json.dumps(
                {str(p): str(b) if b else None for p, b in backups.items()}, indent=2))
            for destination, data, mode in plan:
                mkdir_tracked(destination.parent, created)
                staged[destination] = stage_bytes(destination, data, mode)
            for destination, _, _ in plan:
                if destination == home / '.local/bin/ukui-panel':
                    # Atomic create-only publication even if another installer
                    # or the user created an alias after preflight.
                    os.link(staged[destination], destination)
                else:
                    os.replace(str(staged[destination]), str(destination))
                committed.append(destination)
            (release / 'installed.json').write_text(json.dumps(manifest, indent=2))
        except BaseException as error:
            rollback_errors = []
            for destination in reversed(committed):
                try:
                    backup = backups[destination]
                    if backup is None:
                        destination.unlink()
                    else:
                        restore_backup(backup, destination)
                except BaseException as rollback_error:
                    rollback_errors.append(str(destination) + ': ' + str(rollback_error))
            remove_if_exists(release / 'installed.json')
            if rollback_errors:
                raise RuntimeError('installation failed; rollback incomplete; backup: ' + str(release)
                                   + '\n' + '\n'.join(rollback_errors)) from error
            raise RuntimeError('installation failed; original files restored; backup: ' + str(release)) from error
        finally:
            for temporary in staged.values():
                if os.path.lexists(str(temporary)):
                    temporary.unlink()
            if len(committed) != len(plan) or not (release / 'installed.json').exists():
                for directory in reversed(created):
                    try:
                        directory.rmdir()
                    except OSError:
                        pass
        return manifest


def main():
    import argparse
    import pwd
    # Validate argv before any installation side effects.
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--direct-login', action='store_true',
                        help='opt in to ~/.local/bin/ukui-panel for UKUI X11 Panel-phase startup')
    args = parser.parse_args()
    if Path.home().resolve()!=Path(pwd.getpwuid(os.getuid()).pw_dir).resolve():raise SystemExit('HOME 与当前用户主目录不一致，未安装。')
    print(json.dumps(install(Path(__file__).resolve().parents[1], Path.home(),
                             direct_login=args.direct_login), indent=2))


if __name__ == '__main__':
    main()
