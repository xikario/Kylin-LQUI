#!/usr/bin/python3
"""Unit tests for the lock icon on secured Wi-Fi rows in ControlCenter."""
import copy
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from PyQt5 import QtCore, QtGui, QtWidgets, QtTest
from control_center import ControlCenter
from test_control_center import Fixture, SAMPLE, app  # noqa: F401


def _dominant_rgb(icon):
    image = icon.pixmap(QtCore.QSize(24, 24)).toImage().convertToFormat(QtGui.QImage.Format_ARGB32)
    pixels = [
        image.pixelColor(x, y)
        for x in range(image.width())
        for y in range(image.height())
        if image.pixelColor(x, y).alpha() > 0
    ]
    assert pixels, 'lock icon rendered no visible pixels'
    opaque = [c for c in pixels if c.alpha() == 255]
    color = opaque[0] if opaque else max(pixels, key=lambda c: c.alpha())
    return color.name().lower()


def _assert_close_color(testcase, actual_hex, expected_hex, tolerance=2):
    a = QtGui.QColor(actual_hex)
    e = QtGui.QColor(expected_hex)
    for ch_a, ch_e in ((a.red(), e.red()), (a.green(), e.green()), (a.blue(), e.blue())):
        testcase.assertLessEqual(abs(ch_a - ch_e), tolerance, f'{actual_hex} != {expected_hex}')


class WifiLockIconTests(unittest.TestCase):
    def setUp(self):
        self.window = ControlCenter(Fixture)
        self.window.data = copy.deepcopy(SAMPLE)
        self.window.show_page('wifi')
        self.window.poll.stop()
        QtTest.QTest.qWait(30)

    def tearDown(self):
        self.window.hide()
        self.window.poll.stop()
        self.window.material_pool.waitForDone(5000)
        QtCore.QThreadPool.globalInstance().waitForDone(5000)
        QtTest.QTest.qWait(10)
        self.window.deleteLater()
        QtTest.QTest.qWait(10)

    def test_secured_networks_show_lock_icon_and_tooltip(self):
        w = self.window
        networks = []
        for idx, (sec, connected, label) in enumerate([
            ('psk', True, '加密网络'),
            ('sae', False, 'WPA3 加密网络'),
            ('enterprise', False, '企业加密网络'),
            ('unsupported', False, '加密网络'),
        ]):
            networks.append({
                'id': f'/ap_sec_{idx}',
                'ssid': f'Net-{sec}',
                'band': '5 GHz',
                'frequency': 5180,
                'strength': 80 - idx,
                'connected': connected,
                'profile': '/saved' if connected else '',
                'security': sec,
            })
        w.data['wifi']['networks'] = networks
        w.apply_snapshot(force=True)
        QtTest.QTest.qWait(20)
        for item in networks:
            button = w.network_buttons[item['id']]
            self.assertFalse(button.icon().isNull(), item['security'])
            self.assertEqual(button.property('glyphName'), 'lock', item['security'])
            self.assertEqual(button.iconSize(), QtCore.QSize(16, 16))
            self.assertIn('加密网络', button.toolTip())

    def test_open_network_has_no_lock_icon(self):
        w = self.window
        open_net = {
            'id': '/ap_open',
            'ssid': 'HUAZHU-JiHotel',
            'band': '5 GHz',
            'frequency': 5200,
            'strength': 85,
            'connected': False,
            'profile': '',
            'security': 'open',
        }
        w.data['wifi']['networks'] = [open_net]
        w.apply_snapshot(force=True)
        QtTest.QTest.qWait(20)
        button = w.network_buttons['/ap_open']
        self.assertTrue(button.icon().isNull())
        self.assertEqual(button.property('glyphName'), '')
        self.assertIn('开放网络', button.toolTip())

    def test_secured_and_open_row_heights_match(self):
        w = self.window
        w.data['wifi']['networks'] = [
            {'id': '/sec', 'ssid': 'iPhone', 'band': '5 GHz', 'frequency': 5180,
             'strength': 90, 'connected': True, 'profile': '/p', 'security': 'psk'},
            {'id': '/open', 'ssid': 'Guest', 'band': '2.4 GHz', 'frequency': 2437,
             'strength': 75, 'connected': False, 'profile': '', 'security': 'open'},
        ]
        w.apply_snapshot(force=True)
        w.layout().activate()
        QtTest.QTest.qWait(30)
        sec_btn = w.network_buttons['/sec']
        open_btn = w.network_buttons['/open']
        self.assertEqual(sec_btn.height(), open_btn.height())

    def test_dynamic_security_change_reuses_row_and_toggles_lock(self):
        w = self.window
        net = {
            'id': '/ap_toggle',
            'ssid': 'CafeWiFi',
            'band': '2.4 GHz',
            'frequency': 2412,
            'strength': 70,
            'connected': False,
            'profile': '',
            'security': 'open',
        }
        w.data['wifi']['networks'] = [dict(net)]
        w.apply_snapshot(force=True)
        button = w.network_buttons['/ap_toggle']
        self.assertTrue(button.icon().isNull())
        self.assertEqual(button.property('glyphName'), '')

        net['security'] = 'psk'
        w.data['wifi']['networks'] = [dict(net)]
        w.apply_snapshot(force=True)
        self.assertIs(w.network_buttons['/ap_toggle'], button)
        self.assertFalse(button.icon().isNull())
        self.assertEqual(button.property('glyphName'), 'lock')
        self.assertIn('加密网络', button.toolTip())

        net['security'] = 'open'
        w.data['wifi']['networks'] = [dict(net)]
        w.apply_snapshot(force=True)
        self.assertIs(w.network_buttons['/ap_toggle'], button)
        self.assertTrue(button.icon().isNull())
        self.assertEqual(button.property('glyphName'), '')
        self.assertIn('开放网络', button.toolTip())

    def test_surface_tone_switch_recolors_lock_icon_and_syncs_glyph_ink(self):
        w = self.window
        w.data['wifi']['networks'] = [
            {'id': '/ap_tone', 'ssid': 'HomeWiFi', 'band': '5 GHz', 'frequency': 5180,
             'strength': 88, 'connected': False, 'profile': '', 'security': 'psk'},
        ]
        w.apply_surface_tone(False)
        w.apply_snapshot(force=True)
        button = w.network_buttons['/ap_tone']
        self.assertEqual(button.property('glyphInk'), '#e6edf7')
        _assert_close_color(self, _dominant_rgb(button.icon()), '#e6edf7')

        w.apply_surface_tone(True)
        self.assertEqual(button.property('glyphInk'), '#142230')
        _assert_close_color(self, _dominant_rgb(button.icon()), '#142230')

        w.apply_surface_tone(False)
        self.assertEqual(button.property('glyphInk'), '#e6edf7')
        _assert_close_color(self, _dominant_rgb(button.icon()), '#e6edf7')


if __name__ == '__main__':
    unittest.main()
