#!/usr/bin/python3
"""Exercise the real user manager with uniquely named, short-lived dummy processes."""
import configparser
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def ctl(*args, check=True):
    return subprocess.run(['systemctl','--user',*args],capture_output=True,text=True,
                          timeout=12,check=check).stdout.strip()


def main():
    runtime = Path(os.environ['XDG_RUNTIME_DIR'])
    units = runtime / 'systemd/user'
    units.mkdir(mode=0o700,parents=True,exist_ok=True)
    template = configparser.ConfigParser(interpolation=None)
    template.read(ROOT/'ukui-fences.service')
    with tempfile.TemporaryDirectory(dir=runtime,prefix='lqui-ha-test-') as path:
        base = Path(path)
        guard, fallback = base.name+'.service', base.name+'-fallback.service'
        log = base/'starts.jsonl'
        marker = base/'recovered'
        watchdog = base/'watchdog.py'
        shutil.copyfile(ROOT/'ukui-fences-watchdog.py',watchdog)
        fixture = base/'dummy'
        fixture.write_text('''#!/usr/bin/python3
import json,os,signal,time
with open('starts.jsonl','a') as out:
    out.write(json.dumps(dict(pid=os.getpid(), at=time.monotonic(),
        safe=os.getenv('UKUI_FENCES_SAFE_MODE'), noGL=os.getenv('UKUI_LIQUID_GLASS_NO_GL')))+'\\n')
os.kill(os.getpid(),signal.SIGKILL)
''')
        fixture.chmod(0o700)
        # Copy only rate/restart parameters. No real desktop Exec or dependency
        # may enter this graph, even if the production unit changes later.
        limits = '\n'.join(f'{k}={template["Unit"][k]}' for k in ('StartLimitIntervalSec','StartLimitBurst'))
        restart = '\n'.join(f'{k}={template["Service"][k]}' for k in ('Restart','RestartSec','KillMode'))
        try:
            (units/guard).write_text(f'''[Unit]
Description=Isolated LQUI restart fixture
{limits}
OnFailure={fallback}
Conflicts={fallback}
[Service]
WorkingDirectory={base}
Environment=UKUI_FENCES_BIN={fixture} UKUI_FENCES_WATCHDOG_STATE_DIR={base}
ExecStart=/usr/bin/python3 {watchdog}
{restart}
''')
            (units/fallback).write_text(f'''[Unit]
Description=Isolated LQUI recovery marker
Conflicts={guard}
[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/bin/touch {marker}
''')
            ctl('daemon-reload')
            ctl('start',guard)
            deadline = time.monotonic()+7
            while not marker.is_file() and time.monotonic() < deadline:
                time.sleep(.08)
            starts = [json.loads(line) for line in log.read_text().splitlines()]
            state = json.loads((base/'watchdog-state.json').read_text())
            assert len(starts)==3 and len({r['pid'] for r in starts})==3, starts
            assert not starts[0]['safe'] and all(r['safe']=='1' and r['noGL']=='1' for r in starts[1:]), starts
            assert state['shortCrashes']==3 and state['safeMode'], state
            assert ctl('is-failed',guard)=='failed' and ctl('is-active',fallback)=='active'
            assert marker.is_file() and marker.stat().st_mtime >= log.stat().st_mtime
            delays = [round((b['at']-a['at'])*1000) for a,b in zip(starts,starts[1:])]
            print(json.dumps(dict(restartMs=delays,shortCrashes=3,fallbackMarker=True)))
            assert max(delays) < 1000, delays
        finally:
            ctl('stop',guard,fallback,check=False)
            ctl('reset-failed',guard,check=False)
            for name in (guard,fallback):
                (units/name).unlink(missing_ok=True)
            ctl('daemon-reload')


if __name__=='__main__': main()
