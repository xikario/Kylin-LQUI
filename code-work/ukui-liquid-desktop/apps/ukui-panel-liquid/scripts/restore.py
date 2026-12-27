#!/usr/bin/env python3
"""Restore original startup; --restart also switches the running panel."""
from pathlib import Path
import hashlib
import subprocess,sys,time,os,signal
home=Path.home()
entries=[home/'.config/autostart'/name for name in ['ukui-panel.desktop','ukui-panel-liquid-session.desktop']]
for entry in entries:
    if entry.exists() and 'X-LiquidPanel-Managed=true' not in entry.read_text():
        raise SystemExit('Refusing to remove an unrelated autostart entry: '+str(entry))
for entry in entries:
    if entry.exists():entry.unlink()
login = home / '.local/bin/ukui-panel'
try:
    if (not login.is_symlink() and login.is_file() and login.stat().st_uid == os.getuid()
            and login.stat().st_size < 65536
            and hashlib.sha256(login.read_bytes()).hexdigest() == '@LQUI_LOGIN_SHA256@'):
        login.unlink()
except OSError as error:
    print('Panel command left untouched:', error, file=sys.stderr)
def normalize_display(value):
    host, sep, rest = value.rpartition(':')
    if sep and host in ('', 'unix'):
        parts = rest.split('.')
        if parts[0].isdigit() and (len(parts) == 1 or (len(parts) == 2 and parts[1] == '0')):
            return ':' + parts[0]
    return value


def env_display(raw_env):
    for entry in raw_env.split(b'\0'):
        if entry.startswith(b'DISPLAY='):
            return normalize_display(entry[8:].decode('utf-8', 'ignore'))
    return None


def iter_python_script(argv):
    skip_next = False
    for arg in argv[1:]:
        if skip_next:
            skip_next = False
            continue
        if arg in (b'-W', b'-X', b'-c', b'-m'):
            if arg in (b'-c', b'-m'):
                return None
            skip_next = True
            continue
        if arg == b'--':
            continue
        if arg.startswith(b'-'):
            continue
        return arg.decode('utf-8', 'ignore')
    return None


if '--restart' in sys.argv:
    target_display = normalize_display(os.environ.get('DISPLAY', ''))
    for name in ['ukui-panel','ukui-panel.desktop']:
        subprocess.run(['gdbus','call','--session','--dest','org.gnome.SessionManager','--object-path','/org/gnome/SessionManager','--method','org.gnome.SessionManager.stopModule',name],timeout=10,check=False)
    time.sleep(1)
    # Stop managed ukui-panel-liquid supervisors first so they cannot respawn a panel.
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit() or int(proc.name) == os.getpid():continue
        try:
            if proc.stat().st_uid!=os.getuid():continue
            if target_display and env_display((proc/'environ').read_bytes()) != target_display:continue
            argv = (proc/'cmdline').read_bytes().split(b'\0')
            script = iter_python_script(argv)
            if script and Path(script).name == 'ukui-panel-liquid':
                os.kill(int(proc.name),signal.SIGTERM)
        except OSError:pass
    time.sleep(0.5)
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():continue
        try:
            if proc.stat().st_uid!=os.getuid():continue
            if target_display and env_display((proc/'environ').read_bytes()) != target_display:continue
            exe = os.readlink(str(proc/'exe'))
            if exe.endswith(' (deleted)'):exe = exe[:-10]
            if exe=='/usr/bin/ukui-panel' and 'libukuiliquidpanel.so' in (proc/'maps').read_text():os.kill(int(proc.name),signal.SIGTERM)
        except OSError:pass
    time.sleep(1)
    already_running = False
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():continue
        try:
            if proc.stat().st_uid!=os.getuid():continue
            if target_display and env_display((proc/'environ').read_bytes()) != target_display:continue
            exe = os.readlink(str(proc/'exe'))
            if exe.endswith(' (deleted)'):exe = exe[:-10]
            if exe=='/usr/bin/ukui-panel':already_running = True;break
        except OSError:pass
    if not already_running:
        subprocess.Popen(['/usr/bin/ukui-panel'],cwd=str(home),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
print('Original panel startup restored.')
