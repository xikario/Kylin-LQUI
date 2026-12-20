#!/usr/bin/python3
"""One-shot login repair for OEM UKUI which ignores required-panel overrides."""
from pathlib import Path
import fcntl
from functools import lru_cache
import importlib.util
import os
import subprocess
import time


def display_key(value):
    # :0 and :0.0 describe the same local X server. Do not fold other seats.
    server, sep, screen = value.rpartition('.')
    return server if sep and server.startswith(':') and screen == '0' else value


def panels():
    result = {}
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():
            continue
        try:
            if proc.stat().st_uid != os.getuid() or os.readlink(proc/'exe') != '/usr/bin/ukui-panel':
                continue
            environment = (proc/'environ').read_bytes().split(b'\0')
            display = next((os.fsdecode(e[8:]) for e in environment if e.startswith(b'DISPLAY=')), '')
            if not display or display_key(display) != display_key(os.environ.get('DISPLAY', '')):
                continue
            loaded = 'libukuiliquidpanel.so' in (proc/'maps').read_text()
            # A direct style launch may still be loading the plugin. Never
            # confuse it with OEM's plain panel during early login.
            if not loaded and b'ukuiliquidpanel' in (proc/'cmdline').read_bytes().split(b'\0'):
                result[int(proc.name)] = None
            else:
                result[int(proc.name)] = loaded
        except (OSError, ProcessLookupError):
            continue
    return result


def wait_for(predicate, seconds):
    deadline = time.monotonic()+seconds
    delay = .04
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(delay)
        delay = min(.25, delay * 1.6)
    return bool(predicate())


def compatible_launcher(launcher,log):
    return subprocess.run([str(launcher),'--check-compatibility'],stdout=log,stderr=log,timeout=5).returncode==0


def session_closing():
    sid = os.environ.get('XDG_SESSION_ID', '')
    if sid.isalnum():
        try:
            return 'STATE=closing' in (Path('/run/systemd/sessions') / sid).read_text().splitlines()
        except OSError:
            pass
    return False


@lru_cache(maxsize=1)
def surface_probe():
    # Full desktop installations share the recovery center's X11 probe.
    # The standalone panel package can still use its D-Bus readiness check.
    path = Path.home()/'.local/libexec/ukui-liquid-desktop/session_bridge.py'
    if not path.is_file():
        return None
    spec = importlib.util.spec_from_file_location('panel_session_bridge', path)
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    return getattr(bridge, 'client_surfaces', None)


def panel_ready(pid):
    # A mapped library is not a running event loop. Check the same owner
    # without activating a second panel or sending a stop during construction.
    try:
        from gi.repository import Gio, GLib
    except ImportError:
        return False
    try:
        bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        def query(method, name):
            return bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus',
                                 'org.freedesktop.DBus', method, GLib.Variant('(s)', (name,)),
                                 None, Gio.DBusCallFlags.NO_AUTO_START, 250, None).unpack()[0]
        owner = query('GetNameOwner', 'org.ukui.panel')
        if query('GetConnectionUnixProcessID', owner) != pid:
            return False
        probe = surface_probe()
        if probe and not any(w['viewable'] and w['dock'] for w in probe({pid})):
            return False
        # Peer.Ping alone can be answered by Qt's D-Bus thread before the
        # GUI event loop is ready to process the session manager's stop.
        bus.call_sync(owner, '/', 'org.freedesktop.DBus.Introspectable', 'Introspect', None, None,
                      Gio.DBusCallFlags.NO_AUTO_START, 250, None)
        return True
    except GLib.Error:
        return False


def ensure_panel(log):
    home = Path.home()
    launcher = home/'.local/bin/ukui-panel-liquid'
    plugin = home/'.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so'
    if not launcher.is_file() or not os.access(launcher, os.X_OK) or not plugin.is_file():
        raise RuntimeError('Launcher or plugin missing; original panel left untouched')
    # Application-phase startup normally follows Panel. Also tolerate a slow
    # session startup without launching a competing instance immediately.
    wait_for(lambda: bool(panels()), 20)
    current = panels()
    if None in current.values():
        wait_for(lambda: None not in panels().values(), 5)
        current = panels()
        if None in current.values():
            print('Style launch still pending; preserving its supervisor.', file=log)
            return
    if any(current.values()):
        print('Liquid plugin already loaded; no change.', file=log, flush=True)
        return
    if current and not compatible_launcher(launcher,log):
        print('Host changed or liquid panel previously crashed; native panel retained.',file=log,flush=True)
        return
    if len(current) == 1 and not wait_for(lambda: panel_ready(next(iter(current))), 6):
        print('Native panel not ready or owner changed; no takeover.', file=log)
        return
    if session_closing() or current != panels() or len(current) > 1:
        print('Panel ownership changed or ambiguous; left untouched.', file=log)
        return
    if current:
        print('Stopping native session panel: '+str(list(current)), file=log, flush=True)
        subprocess.run(['gdbus', 'call', '--session', '--dest', 'org.gnome.SessionManager',
                        '--object-path', '/org/gnome/SessionManager', '--method',
                        'org.gnome.SessionManager.stopModule', 'ukui-panel.desktop'],
                       stdout=log, stderr=log, timeout=10, check=True)
        # Do not forcibly kill an unmanaged panel or create a restart race.
        if not wait_for(lambda: not panels(), 8):
            raise RuntimeError('Session panel did not stop; no duplicate launched')
    if session_closing() or panels():
        print('A replacement panel appeared; no duplicate launched.', file=log)
        return
    def launch(program):
        return subprocess.Popen([str(program)], stdin=subprocess.DEVNULL,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                cwd=str(Path.home()), start_new_session=True)
    try:
        child = launch(launcher)
    except OSError:
        if not session_closing() and not panels():
            launch('/usr/bin/ukui-panel')
        raise
    def ready():
        found = panels()
        return (any(enabled is False or (enabled and panel_ready(pid))
                    for pid, enabled in found.items()) or child.poll() is not None)
    responsive = wait_for(ready, 15)
    found = panels()
    if any(found.values()):
        print('Liquid plugin loaded; supervisor=%d ready=%s' % (child.pid, responsive), file=log, flush=True)
        return
    if False in found.values():
        print('Native fallback running; keeping its supervisor.', file=log)
        return
    if child.poll() == 0:
        print('Supervisor finished cleanly; no fallback during logout.', file=log)
        return
    # A missing/unloadable plugin must not leave the desktop without a panel.
    if child.poll() is None:
        child.terminate()
        try:
            child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            raise RuntimeError('Panel still running without plugin; inspect log')
    if not panels() and not session_closing():
        launch('/usr/bin/ukui-panel')
    raise RuntimeError('Liquid plugin failed to load; native panel retained/restored')


def main():
    runtime = Path(os.environ.get('XDG_RUNTIME_DIR', '/run/user/'+str(os.getuid())))
    with (runtime/'ukui-panel-liquid-start.lock').open('w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return
        logdir = Path.home()/'.local/state/ukui-panel-liquid'
        logdir.mkdir(parents=True, exist_ok=True)
        with (logdir/'session-start.log').open('w', buffering=1) as log:
            print(time.strftime('%Y-%m-%d %H:%M:%S'), file=log)
            started = time.monotonic()
            try:
                ensure_panel(log)
            except Exception as error:
                print('ERROR: '+str(error), file=log)
                raise
            finally:
                print('Login check elapsed_ms=%d' % ((time.monotonic()-started)*1000), file=log)


if __name__ == '__main__':
    main()
