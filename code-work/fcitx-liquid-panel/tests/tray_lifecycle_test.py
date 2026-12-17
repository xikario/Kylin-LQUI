#!/usr/bin/python3
"""Real Qt tray against a disposable SNI watcher; no real engine or desktop."""
import os
import sys
import time
import subprocess
import tempfile
from pathlib import Path

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

WATCHER = 'org.kde.StatusNotifierWatcher'
PROPS = 'org.freedesktop.DBus.Properties'
DBusGMainLoop(set_as_default=True)


class Tray(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, '/StatusNotifierWatcher')
        self.items = set()
        self.host = True
        self.accept = True
        self.requests = 0

    @dbus.service.method('org.freedesktop.DBus.Introspectable', in_signature='', out_signature='s',
                         path_keyword='path', connection_keyword='connection')
    def Introspect(self, path, connection):
        xml = super().Introspect(path, connection)
        start = '<interface name="' + WATCHER + '">'
        return xml.replace(start, start + '<property name="IsStatusNotifierHostRegistered" type="b" access="read"/>'
                           '<property name="RegisteredStatusNotifierItems" type="as" access="read"/>'
                           '<property name="ProtocolVersion" type="i" access="read"/>')

    @dbus.service.method(PROPS, in_signature='s', out_signature='a{sv}')
    def GetAll(self, interface):
        return {'IsStatusNotifierHostRegistered': dbus.Boolean(self.host),
                'ProtocolVersion': dbus.Int32(0),
                'RegisteredStatusNotifierItems': dbus.Array(sorted(self.items), signature='s')}

    @dbus.service.method(PROPS, in_signature='ss', out_signature='v')
    def Get(self, interface, prop):
        return self.GetAll(interface)[prop]

    @dbus.service.method(WATCHER, in_signature='s', out_signature='')
    def RegisterStatusNotifierItem(self, name):
        self.requests += 1
        if self.accept and self.host:
            self.items.add(str(name) + '/StatusNotifierItem')

    @dbus.service.signal(WATCHER, signature='')
    def StatusNotifierHostRegistered(self):
        pass

    @dbus.service.signal(WATCHER, signature='')
    def StatusNotifierHostUnregistered(self):
        pass

    @dbus.service.signal(WATCHER, signature='s')
    def StatusNotifierItemUnregistered(self, item):
        pass


def wait(check, description, seconds=7):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        while GLib.MainContext.default().iteration(False):
            pass
        if panel.poll() is not None:
            raise RuntimeError('panel exited unexpectedly')
        if check():
            print('PASS', description, flush=True)
            return
        time.sleep(.025)
    raise AssertionError((description, tray.requests, tray.items))


def healthy():
    if len(tray.items) != 1:
        return False
    service = next(iter(tray.items)).split('/')[0]
    if not bus.name_has_owner(service):
        return False
    status = control.Status(timeout=2)
    return status['pid'] == panel.pid and status['trayRegistered'] and service.startswith(
        'org.kde.StatusNotifierItem-%d-' % panel.pid)


if __name__ == '__main__':
    if os.environ.get('LQUI_TEST_PRIVATE_BUS') != '1':
        raise SystemExit('Use xvfb-run -a dbus-run-session -- env LQUI_TEST_PRIVATE_BUS=1 ...')
    bus = dbus.SessionBus()
    if any(bus.name_has_owner(n) for n in (WATCHER, 'org.kde.impanel', 'org.fcitx.Fcitx', 'org.gnome.SessionManager')):
        raise SystemExit('Refusing a bus with an existing desktop or input method')
    engine = dbus.service.BusName('org.fcitx.Fcitx', bus, do_not_queue=True)
    tray = Tray(bus)
    with tempfile.TemporaryDirectory(prefix='lqui-tray-') as home:
        env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=home+'/config', XDG_CACHE_HOME=home+'/cache',
                   XDG_DATA_HOME=home+'/data', XDG_RUNTIME_DIR=home, XDG_STATE_HOME=home+'/state',
                   GSETTINGS_BACKEND='memory', QT_QPA_PLATFORM='xcb', QT_QPA_PLATFORMTHEME='',
                   QT_STYLE_OVERRIDE='Fusion', QT_IM_MODULE='compose', UKUI_LIQUID_GLASS_NO_GL='1')
        panel = subprocess.Popen([sys.argv[1]], env=env)
        try:
            wait(lambda: bus.name_has_owner('org.kde.impanel'), 'input ready before SNI watcher')
            control = dbus.Interface(bus.get_object('org.kde.impanel','/org/ukui/FcitxLiquid',introspect=False),
                                     'org.ukui.FcitxLiquid')
            time.sleep(.6)
            bus.request_name(WATCHER, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
            wait(healthy, 'late watcher registers one live item')
            tray.host = False
            tray.items.clear()
            tray.StatusNotifierHostUnregistered()
            time.sleep(.45)
            tray.host = True
            tray.StatusNotifierHostRegistered()
            wait(healthy, 'host replaced without restarting input')
            old = tray.items.pop()
            tray.StatusNotifierItemUnregistered(old)
            wait(healthy, 'dropped item recovered')
            bus.release_name(WATCHER)
            tray.items.clear()
            time.sleep(.45)
            bus.request_name(WATCHER, dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
            wait(healthy, 'watcher restarts, same panel PID')
            count = tray.requests
            for _ in range(5):
                tray.StatusNotifierHostRegistered()
            time.sleep(.5)
            wait(healthy, 'duplicate host events do not duplicate the icon')
            assert count == tray.requests
        finally:
            panel.terminate()
            panel.wait(timeout=5)
