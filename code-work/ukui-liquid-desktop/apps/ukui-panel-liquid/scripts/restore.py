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
if '--restart' in sys.argv:
    for name in ['ukui-panel','ukui-panel.desktop']:
        subprocess.run(['gdbus','call','--session','--dest','org.gnome.SessionManager','--object-path','/org/gnome/SessionManager','--method','org.gnome.SessionManager.stopModule',name],timeout=10,check=False)
    time.sleep(1)
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():continue
        try:
            if proc.stat().st_uid!=os.getuid():continue
            if ('DISPLAY='+os.environ.get('DISPLAY','')).encode() not in (proc/'environ').read_bytes().split(b'\0'):continue
            if os.readlink(str(proc/'exe'))=='/usr/bin/ukui-panel' and 'libukuiliquidpanel.so' in (proc/'maps').read_text():os.kill(int(proc.name),signal.SIGTERM)
        except OSError:pass
    time.sleep(1)
    subprocess.Popen(['/usr/bin/ukui-panel'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
print('Original panel startup restored.')
