#!/usr/bin/python3
"""Read live X11 + D-Bus state; no starts, restarts or input text collection."""
import argparse
import datetime
import json
import os
import subprocess
from pathlib import Path
import time

from session_bridge import (DISPLAY, KEY, STATE_DIR, GLib, Session, native_desktops,
                            process_identity, client_surfaces)

WATCHER = 'org.kde.StatusNotifierWatcher'


def panel_status():
    panels = {}
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():
            continue
        try:
            exe = os.readlink(proc/'exe')
            if exe not in ('/usr/bin/ukui-panel', str(Path.home()/'.local/bin/kylin-liquid-dock')):
                continue
            pid = int(proc.name)
            if not process_identity(pid):
                continue
            if exe.endswith('/kylin-liquid-dock'):
                panels[pid] = 'independent'
            else:
                plugin = '/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so'
                panels[pid] = 'liquid-panel' if plugin in (proc/'maps').read_text(errors='replace') else 'native-panel'
        except OSError:
            continue
    visible = {w['pid'] for w in client_surfaces(set(panels)) if w['dock'] and w['viewable']}
    mode = next(iter(panels.values())) if len(panels)==1 else 'missing-or-duplicate'
    return {'taskbar':mode, 'taskbarHosts':len(panels), 'visibleTaskbarHosts':len(visible)}


def input_status(session):
    status = session.call('org.kde.impanel', '/org/ukui/FcitxLiquid', 'org.ukui.FcitxLiquid', 'Status')[0]
    pid = int(status['pid'])
    identity = process_identity(pid)
    if not identity or Path(identity['executable']).name != 'fcitx-liquid-panel':
        raise RuntimeError('输入法前端不属于当前会话')
    props = session.call(WATCHER, '/StatusNotifierWatcher', 'org.freedesktop.DBus.Properties',
                         'GetAll', '(s)', (WATCHER,))[0]
    items = [i for i in props.get('RegisteredStatusNotifierItems', [])
             if i.startswith('org.kde.StatusNotifierItem-%d-' % pid)]
    ui = session.call('org.fcitx.Fcitx', '/inputmethod', 'org.fcitx.Fcitx.InputMethod', 'GetCurrentUI')[0]
    item_owner = session.owner(items[0].split('/')[0]) if len(items) == 1 else None
    return {'inputPid':pid, 'inputUI':ui, 'trayHost':bool(props.get('IsStatusNotifierHostRegistered')),
            'trayItems':len(items), 'trayItemLive':bool(item_owner), 'trayReady':status.get('trayLabel') not in (None,'','?')}


def active_units():
    # The login probe samples several times. Query one systemd snapshot, not
    # three is-active processes per sample, and fail closed on missing data.
    names = ('ukui-fences.service', 'fcitx-liquid-panel.service', 'ukui-fences-fallback.service')
    try:
        output = subprocess.check_output(['systemctl', '--user', 'show', '-p', 'Id',
                                          '-p', 'ActiveState', *names], text=True,
                                         stderr=subprocess.DEVNULL, timeout=2)
    except (OSError, subprocess.SubprocessError):
        return set()
    active = set()
    seen = set()
    for block in output.strip().split('\n\n'):
        fields = dict(line.split('=', 1) for line in block.splitlines() if '=' in line)
        if fields.get('ActiveState'):
            seen.add(fields.get('Id'))
            if fields['ActiveState'] == 'active':
                active.add(fields.get('Id'))
    return active if seen == set(names) else set()


def inspect():
    units = active_units()
    native = native_desktops()
    windows = client_surfaces({p['pid'] for p in native}) if native else []
    state = {'display': DISPLAY, 'fencesActive': 'ukui-fences.service' in units,
             'inputActive': 'fcitx-liquid-panel.service' in units,
             'fallbackActive': 'ukui-fences-fallback.service' in units,
             'nativeRunning': bool(native),
             'nativeVisible': any(w['desktop'] and w['viewable'] for w in windows)}
    errors = []
    state.update(panel_status())
    try:
        session = Session()
        _, fences, windows = session.visible_fences()
        env = Path('/proc', str(fences['pid']), 'environ').read_bytes().split(b'\0')
        state.update(fencesPid=fences['pid'], visibleFencesWindows=len(windows),
                     safeMode=any(e.startswith(b'UKUI_FENCES_SAFE_MODE=') for e in env))
        state.update(input_status(session))
    except (GLib.Error, RuntimeError, KeyError, OSError, ValueError) as error:
        errors.append(str(error))
    expected = {'taskbar':'liquid-panel', 'visibleTaskbarHosts':1, 'fencesActive':True, 'inputActive':True, 'nativeRunning':False, 'nativeVisible':False,
                'fallbackActive':False, 'safeMode':False, 'inputUI':'fcitx-kimpanel-ui',
                'trayHost':True, 'trayItems':1, 'trayItemLive':True, 'trayReady':True}
    errors.extend(k for k, value in expected.items() if state.get(k) != value)
    state.update(ok=not errors, errors=errors, when=datetime.datetime.now().astimezone().isoformat())
    return state


def record(state):
    # One first observation per UKUI login; service restarts never count as new boots.
    session = Session()
    owner = session.owner('org.gnome.SessionManager')
    if not owner:
        raise RuntimeError('无法确定登录会话，不记录登录样本')
    pid = session.call('org.freedesktop.DBus','/org/freedesktop/DBus','org.freedesktop.DBus',
                       'GetConnectionUnixProcessID','(s)',(owner,))[0]
    manager = process_identity(pid)
    if not manager:
        raise RuntimeError('登录会话与 DISPLAY 不一致')
    boot = Path('/proc/sys/kernel/random/boot_id').read_text().strip()
    # A mid-session deployment is not evidence of a cold login.
    age = float(Path('/proc/uptime').read_text().split()[0])-int(manager['startTicks'])/os.sysconf('SC_CLK_TCK')
    folder = STATE_DIR/('login-checks' if age < 150 else 'session-checks')
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    path = folder/('%s-%s-%s.json' % (boot, manager['startTicks'], KEY))
    try:
        with path.open('x') as out:
            json.dump(dict(state, boot=boot, managerStartTicks=manager['startTicks']),out,indent=2,ensure_ascii=False)
    except FileExistsError:
        pass


def check_panel_install(state):
    # A running panel may still map the previous (unlinked) plugin. Verify the
    # next launch once per health report, not on every live window sample.
    launcher = Path.home()/'.local/bin/ukui-panel-liquid'
    try:
        result = subprocess.run([str(launcher), '--check-compatibility'],
                                capture_output=True, timeout=5)
        reason = result.stderr.strip() if result.returncode else b''
        state['panelLaunchReady'] = result.returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        reason = b''
        state['panelLaunchReady'] = False
    if not state['panelLaunchReady']:
        state['ok'] = False
        state['errors'].append('液态任务栏插件与启动器校验不一致，请成套重新安装后再登录。'
                               if reason == b'plugin-mismatch' else
                               '液态任务栏启动检查未通过，请检查安装、兼容性或崩溃保护状态。')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--wait', type=int, default=0)
    parser.add_argument('--record', action='store_true')
    args = parser.parse_args()
    deadline = time.monotonic()+args.wait
    stable = None
    previous = None
    while True:
        state = inspect()
        now = time.monotonic()
        identities = state.get('fencesPid'), state.get('inputPid')
        if not state['ok']:
            stable = None
        elif stable is None or identities != previous:
            stable = now
        previous = identities
        if not args.wait or (stable is not None and now-stable >= 2):
            break
        if now >= deadline:
            if state['ok']:
                state['ok'] = False
                state['errors'].append('状态稳定不足 2 秒')
            break
        time.sleep(.5)
    check_panel_install(state)
    print(json.dumps(state,ensure_ascii=False,indent=2))
    if args.record:
        record(state)
    return 0 if state['ok'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
