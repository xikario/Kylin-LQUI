"""Public AT-SPI navigation controls in the private OEM test session."""
import os
import dbus
import dbus.service

ACCESSIBLE = 'org.a11y.atspi.Accessible'
ROOT = '/org/a11y/atspi/accessible/root'


class BusAddress(dbus.service.Object):
    @dbus.service.method('org.a11y.Bus', in_signature='', out_signature='s')
    def GetAddress(self):
        return os.environ['DBUS_SESSION_BUS_ADDRESS']


class Node(dbus.service.Object):
    def __init__(self, bus, path, role, name=''):
        super().__init__(bus, path)
        self.ref = (bus.get_unique_name(), dbus.ObjectPath(path))
        self.role, self.name, self.description = role, name, ''
        self.children = []

    @dbus.service.method(ACCESSIBLE, in_signature='', out_signature='s')
    def GetRoleName(self):
        return self.role

    @dbus.service.method(ACCESSIBLE, in_signature='', out_signature='a(so)')
    def GetChildren(self):
        return [child.ref for child in self.children]

    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, interface, key):
        if interface != ACCESSIBLE or key not in ('Name', 'Description'):
            raise dbus.exceptions.DBusException('Unknown property', name='org.freedesktop.DBus.Error.InvalidArgs')
        return self.name if key == 'Name' else self.description


class BadgeFixture:
    def __init__(self, app_bus):
        self.registry_bus = dbus.SessionBus(private=True)
        self.names = [dbus.service.BusName(n, self.registry_bus) for n in ('org.a11y.Bus', 'org.a11y.atspi.Registry')]
        self.address = BusAddress(self.registry_bus, '/org/a11y/bus')
        self.registry = Node(self.registry_bus, ROOT, 'desktop frame')
        self.app = Node(app_bus, ROOT, 'application', 'wechat')
        self.frame = Node(app_bus, '/test/frame', 'frame')
        self.nav = Node(app_bus, '/test/navigation', 'tool bar')
        self.chats = Node(app_bus, '/test/chats', 'push button', '微信')
        self.contacts = Node(app_bus, '/test/contacts', 'push button', '通讯录')
        self.registry.children = [self.app]
        self.app.children = [self.frame]
        self.frame.children = [self.nav]
        self.nav.children = [self.chats, self.contacts]

    def set_count(self, count):
        self.chats.description = f'{count}条新消息' if count else ''
