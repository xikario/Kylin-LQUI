"""Settings theme contracts, exercised without a running desktop or user configuration."""
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PyQt5 import QtCore, QtGui, QtTest, QtWidgets

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from apple_fixture import Fixture
from effects_policy import path as appearance_settings_path
from main import SettingsWindow
from ui_tokens import COLORS, DARK_COLORS, build_settings_style


def contrast(first, second):
    def luminance(hex_color):
        rgb = QtGui.QColor(hex_color).getRgbF()[:3]
        linear = [v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4 for v in rgb]
        return sum(a * b for a, b in zip(linear, (.2126, .7152, .0722)))
    dark, light = sorted((luminance(first), luminance(second)))
    return (light + .05) / (dark + .05)


class SettingsTheme(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QtWidgets.QApplication.instance() or QtWidgets.QApplication([])
        cls.app.setQuitOnLastWindowClosed(False)

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        config = patch.dict(os.environ, XDG_CONFIG_HOME=temp.name)
        config.start()
        self.addCleanup(config.stop)
        self.fixture = Fixture()
        self.ini = QtCore.QSettings(appearance_settings_path(), QtCore.QSettings.IniFormat)

    def open_window(self):
        window = SettingsWindow(self.fixture, font_scale=1, initial_page='fences:appearance')
        window.poll.stop()
        QtTest.QTest.qWait(50)
        self.addCleanup(self.close_window, window)
        return window

    @staticmethod
    def close_window(window):
        window.confirm_discard = lambda: True
        window.close()
        window.deleteLater()
        QtTest.QTest.qWait(10)

    def test_default_and_unknown_themes_keep_light_tokens_and_scaling(self):
        style = build_settings_style()
        self.assertEqual(style, build_settings_style(scale=1, theme='light'))
        for unknown in ('system', 'invalid', None):
            self.assertEqual(style, build_settings_style(1, unknown))
        self.assertEqual(COLORS['window'], '#F5F5F7')
        self.assertIn('QLineEdit#search{background:#FFFFFF;', style)
        self.assertIn('selection-background-color:#DCEBFF;selection-color:#095DB5;', style)
        for theme in ('light', 'dark'):
            self.assertIn('font-size:21px;', build_settings_style(1.5, theme))

    def test_dark_sheet_parses_and_uses_semantic_colors(self):
        style = build_settings_style(theme='dark')
        for key in ('window', 'sidebar', 'surface', 'border', 'text', 'secondary', 'divider',
                    'accent', 'selected', 'selectedText', 'hover', 'pressed', 'disabledText',
                    'error', 'warning', 'primary', 'primaryHover', 'primaryPressed', 'scrollbar'):
            with self.subTest(key=key):
                self.assertIn(DARK_COLORS[key], style)
        for selector in ('QFrame[card="true"]', 'QFrame#windowMotionSurface'):
            self.assertIn('border-radius:12px;', style.split(selector + '{')[1].split('}')[0])
        errors = []
        previous = QtCore.qInstallMessageHandler(lambda _, __, message: errors.append(message))
        try:
            widget = QtWidgets.QPushButton('应用')
            widget.setProperty('primary', True)
            widget.setStyleSheet(style)
            widget.ensurePolished()
            self.assertEqual(widget.palette().button().color(), QtGui.QColor(DARK_COLORS['primary']))
        finally:
            QtCore.qInstallMessageHandler(previous)
        self.assertFalse([msg for msg in errors if 'stylesheet' in msg.lower() or 'unknown property' in msg.lower()])

    def test_dark_foregrounds_meet_contrast_on_their_actual_backgrounds(self):
        pairs = [(ink, bg) for ink in ('text', 'secondary', 'warning', 'error')
                 for bg in ('window', 'surface', 'sidebar')]
        pairs.extend([('selectedText', 'selected'), ('selectedText', 'hover'),
                      ('disabledText', 'disabledSurface'), ('guideText', 'guideHover')])
        pairs.extend(('primaryText', bg) for bg in ('primary', 'primaryHover', 'primaryPressed'))
        for ink, bg in pairs:
            with self.subTest(ink=ink, bg=bg):
                self.assertGreaterEqual(contrast(DARK_COLORS[ink], DARK_COLORS[bg]), 4.5)
        self.assertGreaterEqual(contrast(DARK_COLORS['accent'], DARK_COLORS['surface']), 3)

    def test_live_toggle_updates_existing_controls_painters_and_persists(self):
        self.ini.setValue('effects/motion', 'system')
        self.ini.sync()
        window = self.open_window()
        toggle = window.window_header.theme_button
        combo = window.fields['runtime-glassScrim']['control']
        icon = window.window_header.controls['close']
        light_icon = icon.icon().pixmap(18, 18).toImage()
        self.assertEqual(window.theme, 'light')
        self.assertFalse(self.ini.contains('settings/theme'))
        window.search.setText('玻璃')
        QtTest.QTest.mouseClick(toggle, QtCore.Qt.LeftButton)
        self.assertEqual(window.theme, 'dark')
        self.assertEqual(toggle.accessibleName(), '切换到浅色简约')
        self.assertEqual(window.search.text(), '玻璃')
        self.assertIs(combo, window.fields['runtime-glassScrim']['control'])
        self.assertIn(build_settings_style(1, 'dark'), window.styleSheet())
        self.assertEqual(window.palette().window().color(), QtGui.QColor(DARK_COLORS['window']))
        self.assertEqual(window.search.palette().base().color(), QtGui.QColor(DARK_COLORS['surface']))
        self.assertEqual(window.search.palette().placeholderText().color(), QtGui.QColor(DARK_COLORS['secondary']))
        self.assertNotEqual(icon.icon().pixmap(18, 18).toImage(), light_icon)

        nav = window.navigation
        rect = nav.visualItemRect(nav.currentItem())
        image = nav.viewport().grab().toImage()
        self.assertEqual(image.pixelColor(rect.left()+9, rect.center().y()), QtGui.QColor(DARK_COLORS['selected']))
        combo.showPopup()
        QtTest.QTest.qWait(30)
        view = combo.view()
        item = view.visualRect(view.model().index(combo.currentIndex(), 0))
        image = view.viewport().grab().toImage()
        self.assertEqual(image.pixelColor(item.right()-12, item.center().y()), QtGui.QColor(DARK_COLORS['selected']))
        combo.hidePopup()

        self.ini.sync()
        self.assertEqual(self.ini.value('settings/theme'), 'dark')
        reloaded = self.open_window()
        self.assertEqual(reloaded.theme, 'dark')
        self.assertEqual(reloaded.palette().window().color(), QtGui.QColor(DARK_COLORS['window']))
        toggle = reloaded.window_header.theme_button
        toggle.setFocus()
        QtTest.QTest.keyClick(toggle, QtCore.Qt.Key_Space)
        self.assertEqual(toggle.accessibleName(), '切换到深色液态')
        self.assertIn(build_settings_style(), reloaded.styleSheet())
        self.assertEqual(reloaded.palette().window().color(), QtGui.QColor(COLORS['window']))
        self.ini.sync()
        self.assertEqual(self.ini.value('settings/theme'), 'light')
        self.assertEqual(self.ini.value('effects/motion'), 'system')
        self.assertFalse([call for call in self.fixture.calls if call[1] in ('Set', 'Activate')])

    def test_mouse_toggle_preserves_a_focused_draft(self):
        self.fixture.pages['fences:appearance'] = {
            'ok': True, 'title': '外观',
            'fields': [{'id': 'entry', 'name': 'entry', 'kind': 'text', 'label': '名称',
                        'value': '', 'placeholder': '输入名称'}],
        }
        window = self.open_window()
        editor = window.fields['entry']['control']
        window.activateWindow()
        editor.setFocus()
        QtTest.QTest.keyClicks(editor, 'draft')
        self.assertTrue(editor.hasFocus())
        QtTest.QTest.mouseClick(window.window_header.theme_button, QtCore.Qt.LeftButton)
        self.assertTrue(editor.hasFocus())
        self.assertEqual(editor.text(), 'draft')
        self.assertTrue(editor.isModified())
        self.assertEqual(editor.palette().placeholderText().color(), QtGui.QColor(DARK_COLORS['secondary']))
        self.assertFalse([call for call in self.fixture.calls if call[1] == 'Set'])

    def test_invalid_stored_preference_loads_light_without_writing(self):
        self.ini.setValue('settings/theme', 'obsolete')
        self.ini.sync()
        window = self.open_window()
        self.assertEqual(window.theme, 'light')
        self.assertIn(build_settings_style(), window.styleSheet())
        self.assertEqual(self.ini.value('settings/theme'), 'obsolete')
