#!/usr/bin/python3
"""Independent current-session repair. Never change login providers or Dock policy."""
import argparse
import fcntl
import json
import os
from pathlib import Path
import signal
import subprocess as sp
import sys
import time

from desktop_health import panel_status
from session_bridge import (Session, GLib, process_identity, native_surface_ready, client_surfaces,
                            user_unit_active, guard_running, read_state)

BIN = Path.home()/'.local/bin'
BRIDGE = Path(__file__).with_name('session_bridge.py')
MENU = 'org.ukui.kaishicaidan.v2'
FENCES = 'ukui-fences.service'


def status():
    bus = Session()
    try:
        pid = bus.visible_fences()[1]['pid']
    except (RuntimeError, GLib.Error):
        pid = 0
    panel = panel_status()
    return dict(ok=True, fences=pid, native=native_surface_ready(),
                menu=bool(bus.owner(MENU)), trial=guard_running(read_state()),
                managed=user_unit_active(FENCES), **panel)


def wait_for(check, seconds=12):
    end = time.monotonic()+seconds
    while not check():
        if time.monotonic() >= end:
            raise RuntimeError('未能确认组件已就绪，请查看诊断信息')
        time.sleep(.25)


def run(*cmd, timeout=45):
    sp.run(cmd, timeout=timeout, check=True, stdout=sp.DEVNULL)


def start(*cmd):
    # An independent transient unit survives closing the recovery window.
    argv = ['systemd-run','--user','--collect','--quiet','--property=PartOf=graphical-session.target',
            '--setenv=DISPLAY='+os.environ['DISPLAY']]
    if os.environ.get('XAUTHORITY'):
        argv.append('--setenv=XAUTHORITY='+os.environ['XAUTHORITY'])
    argv.extend(['--', *cmd])
    run(*argv, timeout=6)


def panel_launchers():
    for entry in Path('/proc').iterdir():
        if not entry.name.isdigit():
            continue
        try:
            argv = (entry/'cmdline').read_bytes().split(b'\0')
            if len(argv)>1 and argv[1]==os.fsencode(BIN/'ukui-panel-liquid'):
                identity = process_identity(entry.name)
                if identity and Path(identity['executable']).name.startswith('python'):
                    yield identity
        except OSError:
            continue


def panel(original):
    expected = 'native-panel' if original else 'liquid-panel'
    def ready():
        state = panel_status()
        return state['taskbar']==expected and state['visibleTaskbarHosts']==1
    if ready():
        return
    wrapper = BIN/'ukui-panel-liquid'
    if not os.access(wrapper,os.X_OK):
        raise RuntimeError('缺少任务栏启动器')
    current = panel_status()
    owners = list(panel_launchers())
    if current['taskbar']=='independent' or len(owners)>1 or current['visibleTaskbarHosts']>1:
        raise RuntimeError('当前任务栏配置不明确，已保留现有进程')
    if current['taskbarHosts'] > 1:
        raise RuntimeError('检测到多个任务栏，已保留现有进程')
    if owners:
        # The wrapper forwards TERM only to its own panel and disables respawn.
        owner = owners[0]
        if process_identity(owner['pid'])!=owner:
            raise RuntimeError('任务栏正在切换，请重新检测')
        os.kill(owner['pid'],signal.SIGTERM)
        wait_for(lambda: process_identity(owner['pid'])!=owner, 6)
    if panel_status()['taskbarHosts']:
        raise RuntimeError('已有非托管任务栏，已保留现有进程')
    try:
        start(wrapper, '--original' if original else '--retry-liquid')
        wait_for(ready)
    except (RuntimeError, sp.SubprocessError):
        if not panel_status()['taskbarHosts'] and not list(panel_launchers()):
            start('/usr/bin/ukui-panel')
        raise


def repair(action):
    state = status()
    if action=='rescue':
        errors = []
        for missing, task in ((not (state['fences'] or state['native']), 'native'),
                              (not state['visibleTaskbarHosts'], 'panel'), (not state['menu'], 'menu')):
            if missing:
                try:
                    repair(task)
                except (OSError, RuntimeError, sp.SubprocessError, GLib.Error) as exc:
                    errors.append(str(exc))
        if errors:
            raise RuntimeError(' · '.join(errors))
    elif action=='native':
        pid = state['fences']
        if pid and any(w['viewable'] and not w['desktop'] for w in client_surfaces({pid})):
            raise RuntimeError('请先完成 Fences 文件操作并关闭对话框')
        if state['managed'] or state['trial']:
            run(sys.executable, BRIDGE, '--restore')
        else:
            run(sys.executable, BRIDGE, '--ensure-native')
        wait_for(native_surface_ready)
    elif action=='fences':
        if state['trial']:
            raise RuntimeError('请先结束临时试运行')
        run('systemctl','--user','reset-failed',FENCES)
        run('systemctl','--user','start',FENCES,'ukui-fences-takeover.service')
        wait_for(lambda: status()['fences'] and not native_surface_ready())
    elif action=='menu':
        bus=Session()
        if state['menu']:
            bus.call(MENU,'/ukuiKaishicaidanV2',MENU,'quitApp')
            wait_for(lambda: not bus.owner(MENU),5)
        start(BIN/'ukui-kaishicaidan-launcher','--autostart')
        wait_for(lambda: bus.owner(MENU))
    elif action in ('panel','original'):
        panel(action=='original')
    elif action=='trial':
        if state['trial'] or not state['native'] or not state['fences']:
            raise RuntimeError('试运行要求 Fences 和原生桌面同时可见')
        start(sys.executable, BRIDGE, '--trial','60')
        wait_for(lambda: guard_running(read_state()))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['status','native','fences','menu','panel','original','trial','rescue','logs'])
    action=parser.parse_args().action
    if action=='logs':
        result=sp.run(['journalctl','--user','-b','-n','18','--no-pager','-o','short-iso','-u',FENCES,
                       '-u','ukui-fences-takeover.service','-u','ukui-fences-fallback.service'],
                      capture_output=True,text=True,timeout=6)
        logs=result.stdout or result.stderr
        events=Path.home()/'.local/state/ukui-panel-liquid/launcher-events.jsonl'
        if events.is_file():
            with events.open('rb') as stream:
                stream.seek(max(0,events.stat().st_size-8192))
                logs+='\n任务栏最近事件\n'+'\n'.join(stream.read(8192).decode(errors='replace').splitlines()[-6:])
        print(json.dumps(dict(ok=True,logs=logs)))
        return
    if action!='status':
        runtime_dir = Path(os.environ.get('XDG_RUNTIME_DIR') or ('/run/user/' + str(os.getuid())))
        with (runtime_dir/'lqui-recovery.lock').open('a') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            repair(action)
    print(json.dumps(status()))


if __name__=='__main__':
    try:
        main()
    except Exception as exc:
        print(json.dumps(dict(ok=False,error=str(exc))))
        sys.exit(1)
