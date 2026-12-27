#!/usr/bin/python3
"""Install the recovery app independently of the running desktop."""
import os
from pathlib import Path
import subprocess
import tempfile


HERE=Path(__file__).resolve().parent
ROOT=Path.home()/'.local'
HELPERS=ROOT/'libexec/ukui-liquid-desktop'
COMMAND=ROOT/'bin/kylin-lqui-recovery'


def put(path,contents,mode=0o755):
    path.parent.mkdir(parents=True,exist_ok=True)
    tmp=None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent,delete=False) as out:
            tmp=out.name
            out.write(contents);os.fchmod(out.fileno(),mode)
        os.replace(tmp,path)
        tmp=None
    finally:
        if tmp:
            try:os.unlink(tmp)
            except OSError:pass


def install():
    for name in ('recovery.py','recovery_key.py','recovery_center.py','desktop_health.py','session_bridge.py'):
        put(HELPERS/name,(HERE/name).read_bytes())
    icon=HELPERS/'kylin-lqui-recovery.svg'
    put(icon,(HERE/icon.name).read_bytes(),0o644)
    put(COMMAND,b'#!/bin/sh\nexec /usr/bin/python3 -B "$HOME/.local/libexec/ukui-liquid-desktop/recovery_center.py"\n')
    escaped=str(COMMAND).replace('%','%%')
    for char in ('\\','"','`','$'):
        escaped=escaped.replace(char,'\\'+char)
    exec_cmd='"'+escaped.replace('\\','\\\\')+'"'
    data_home=Path(os.environ.get('XDG_DATA_HOME') or (ROOT/'share'))
    put(data_home/'applications/kylin-lqui-recovery.desktop',f'''[Desktop Entry]
Type=Application
Name=桌面与恢复
Comment=恢复桌面文件、任务栏和开始菜单 (Ctrl+Alt+Shift+P)
Exec={exec_cmd}
Icon={icon}
StartupWMClass=kylin-lqui-recovery
Terminal=false
Categories=System;
'''.encode(),0o644)
    config=Path(os.environ.get('XDG_CONFIG_HOME') or (Path.home()/'.config'))
    for unit in ('kylin-lqui-recovery-key.service','kylin-lqui-recovery.service'):
        put(config/'systemd/user'/unit,(HERE.parent/'systemd'/unit).read_bytes(),0o644)
    put(config/'autostart/kylin-lqui-recovery-key.desktop',b"""[Desktop Entry]
Type=Application
Name=Kylin-LQUI recovery shortcut
Exec=/bin/sh -c "systemctl --user is-enabled --quiet kylin-lqui-recovery-key.service || exit 0; systemctl --user import-environment DISPLAY XAUTHORITY; systemctl --user --no-block start kylin-lqui-recovery-key.service"
NoDisplay=true
OnlyShowIn=UKUI;
""",0o644)
    subprocess.run(['systemctl','--user','daemon-reload'],check=True)
    subprocess.run(['systemctl','--user','enable','--now','kylin-lqui-recovery-key.service'],check=True)


if __name__=='__main__':install()
