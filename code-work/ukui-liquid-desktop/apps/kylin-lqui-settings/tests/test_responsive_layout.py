"""Responsive layout, centred header/canvas alignment, and wide-page tests."""
import os
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

TMP = tempfile.TemporaryDirectory(prefix='lqui-responsive-test-')
os.environ['HOME'] = TMP.name
os.environ['XDG_CONFIG_HOME'] = os.path.join(TMP.name, '.config')
os.environ['XDG_CACHE_HOME'] = os.path.join(TMP.name, '.cache')
os.environ['XDG_STATE_HOME'] = os.path.join(TMP.name, '.local', 'state')
os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')

from PyQt5 import QtCore, QtGui, QtTest, QtWidgets
from main import SettingsWindow
from appearance_preview import preview_area
from ui_components import SettingsGroup


class FakeBackend:
    def __init__(self):
        self.pages = {}

    def call(self, module, method, args, cb):
        if method == 'Catalog':
            cb({'ok': True, 'pages': []})
            return
        if method == 'Page':
            key = f'{module}:{args[0]}'
            cb(self.pages.get(key, {'ok': False, 'offline': True}))
            return
        cb({'ok': True})

    def process(self, argv, cb):
        if 'status.py' in str(argv):
            cb({'ok': True, 'components': [
                {'id': 'panel', 'name': '液态任务栏', 'processes': [{'pid': 1}], 'startupState': '已启用'},
                {'id': 'fences', 'name': '桌面与分区', 'processes': [{'pid': 2}], 'startupState': '已启用'},
                {'id': 'launcher', 'name': '开始菜单', 'processes': [{'pid': 3}], 'startupState': '已启用'},
                {'id': 'ai-station', 'name': 'AI 小站', 'processes': [{'pid': 4}], 'startupState': '已启用'},
                {'id': 'input-ui', 'name': '输入法候选窗', 'processes': [{'pid': 5}], 'startupState': '已启用'},
            ]})
            return
        cb({'ok': True, 'fences': True, 'native': False, 'taskbar': 'liquid-panel', 'visibleTaskbarHosts': 1, 'menu': True})


def _sample_field(fid, name, label, kind='boolean', value=True, group='基础', columns=1):
    return {
        'id': fid, 'name': name, 'label': label, 'kind': kind,
        'value': value, 'group': group, 'columns': columns,
    }


def _long_fields(prefix='f', count=24):
    return [_sample_field(f'{prefix}{i}', f'{prefix}{i}', f'测试选项 {i}', group='常规设置') for i in range(count)]


class ResponsiveLayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QtWidgets.QApplication.instance() or QtWidgets.QApplication([])

    def _make_window(self, font_scale=1.0):
        backend = FakeBackend()
        backend.pages['fences:monitor'] = {
            'ok': True,
            'ui': {
                'version': 1,
                'groups': [
                    {'key': 'font', 'title': '字体设置', 'order': 1, 'columns': 2},
                    {'key': 'sampling', 'title': '采样设置', 'order': 2, 'columns': 2},
                ],
            },
            'fields': [
                {'id': 'm1', 'name': 'monitorFont', 'label': '监视字体', 'kind': 'choice', 'options': ['默认', '等宽'], 'value': 0, 'ui': {'group': 'font'}},
                {'id': 'm2', 'name': 'monitorFontSize', 'label': '字号', 'kind': 'number', 'min': 8, 'max': 24, 'value': 12, 'ui': {'group': 'font'}},
                {'id': 'm3', 'name': 'monitorOpacity', 'label': '透明度', 'kind': 'number', 'min': 20, 'max': 100, 'value': 80, 'ui': {'group': 'sampling'}},
                {'id': 'm4', 'name': 'monitorCompact', 'label': '紧凑模式', 'kind': 'boolean', 'value': False, 'ui': {'group': 'sampling'}},
            ],
        }
        backend.pages['fences:appearance'] = {
            'ok': True,
            'fields': _long_fields('a', 26),
        }
        backend.pages['ai:general'] = {
            'ok': True,
            'fields': [
                _sample_field('g1', 'settingWidth', '窗口宽度', 'number', 480, '常规'),
                _sample_field('g2', 'settingHeight', '窗口高度', 'number', 640, '常规'),
                _sample_field('g3', 'settingDefaultReplyMode', '默认问答模式', 'choice', 0, '常规'),
                {'id': 'n1', 'name': 'settingNormalModel', 'label': '普通思考模型', 'kind': 'choice', 'options': ['a', 'b'], 'value': 0, 'group': '普通思考'},
                {'id': 'q1', 'name': 'settingQuickModel', 'label': '快问快答模型', 'kind': 'choice', 'options': ['a', 'b'], 'value': 0, 'group': '快问快答'},
            ],
        }
        win = SettingsWindow(backend=backend, font_scale=font_scale, initial_page='overview')
        win.show()
        QtTest.QTest.qWait(80)
        return win

    def _settle(self, win, width, height=900):
        win.resize(width, height)
        win.reflow()
        QtTest.QTest.qWait(60)
        win.reflow()
        QtTest.QTest.qWait(40)

    def _assert_header_matches_canvas(self, win, label):
        canvas = win.scroll.widget()
        self.assertIsNotNone(canvas, label)
        hdr_tl = win.header_column.mapTo(win, QtCore.QPoint(0, 0))
        can_tl = canvas.mapTo(win, QtCore.QPoint(0, 0))
        visible_canvas_w = min(win.scroll.viewport().width(), canvas.width())
        self.assertLessEqual(abs(hdr_tl.x() - can_tl.x()), 1, f'{label}: header.x={hdr_tl.x()} canvas.x={can_tl.x()}')
        self.assertLessEqual(abs(win.header_column.width() - visible_canvas_w), 1, f'{label}: header.w={win.header_column.width()} visible_canvas.w={visible_canvas_w}')

    def test_caps_centering_and_alignment_across_widths_and_scales(self):
        for scale in (1.0, 1.25):
            win = self._make_window(font_scale=scale)
            try:
                for page in ('overview', 'ai:general', 'fences:monitor', 'fences:appearance', 'integration', 'fences:session', 'panel:layout'):
                    win.open_page(page)
                    QtTest.QTest.qWait(60)
                    for width in (720, 1040, 1920, 2560):
                        self._settle(win, width, 900)
                        canvas = win.scroll.widget()
                        vw = win.scroll.viewport().width()
                        expected_cap = round((1240 if win.is_wide_page() else 960) * scale)
                        self.assertEqual(win.content_cap(), expected_cap, (scale, page, width))
                        min_w = max(vw, canvas.minimumSizeHint().width())
                        self.assertLessEqual(canvas.width(), min_w, (scale, page, width))
                        self.assertLessEqual(canvas.width(), expected_cap, (scale, page, width))
                        if width >= 1920 and vw > expected_cap + 120:
                            cx = canvas.mapTo(win.scroll.viewport(), QtCore.QPoint(0, 0)).x()
                            self.assertGreater(cx, 50, f'Not centered at {width} scale={scale} page={page}: x={cx}')
                        self._assert_header_matches_canvas(win, f's={scale} p={page} w={width}')
            finally:
                win.close()

    def test_scrollbar_visible_keeps_header_aligned(self):
        win = self._make_window(font_scale=1.0)
        try:
            win.open_page('fences:appearance')
            self._settle(win, 1920, 500)
            bar = win.scroll.verticalScrollBar()
            self.assertGreater(bar.maximum(), 0)
            self._assert_header_matches_canvas(win, 'scrollbar-visible-1920')
        finally:
            win.close()

    def test_wide_pages_toggle_columns(self):
        win = self._make_window(font_scale=1.0)
        try:
            # Overview: side-by-side at 1920, stacked at 1040
            win.open_page('overview')
            self._settle(win, 1040, 900)
            ov = win.scroll.widget()
            grid = ov._overview_grid
            self.assertEqual(grid.columnStretch(1), 0)
            self.assertEqual(grid.getItemPosition(grid.indexOf(win.effects_card))[:2], (0, 0))
            self.assertEqual(grid.getItemPosition(grid.indexOf(ov._overview_modules_group))[:2], (1, 0))
            self._settle(win, 1920, 900)
            self.assertGreaterEqual(grid.columnStretch(1), 1)
            self.assertEqual(grid.getItemPosition(grid.indexOf(win.effects_card))[:2], (0, 0))
            self.assertEqual(grid.getItemPosition(grid.indexOf(ov._overview_modules_group))[:2], (0, 1))

            # Help (integration): 2 cols at 1920, 1 col at 1040
            win.open_page('integration')
            self._settle(win, 1040, 900)
            hgrid = win.scroll.widget()._help_grid
            self.assertEqual(hgrid.columnStretch(1), 0)
            self._settle(win, 1920, 900)
            self.assertGreaterEqual(hgrid.columnStretch(1), 1)

            # Monitor page: requested 2-col groups switch cleanly at 1920 vs 1040
            win.open_page('fences:monitor')
            self._settle(win, 1040, 900)
            self.assertTrue(all(g.columns == 1 for g in win.groups if g.requested_columns == 2))
            self._settle(win, 1920, 900)
            self.assertTrue(any(g.columns == 2 for g in win.groups if g.requested_columns == 2))
        finally:
            win.close()

    def test_maximized_preview_uses_side_gutter(self):
        win = self._make_window(font_scale=1.0)
        try:
            win.open_page('fences:monitor')
            self._settle(win, 1920, 1080)
            col = win.content_column_global_rect()
            vp = win.scroll.viewport()
            vp_rect = QtCore.QRect(vp.mapToGlobal(QtCore.QPoint(0, 0)), vp.size())
            anchor = QtCore.QRect(col.center() - QtCore.QPoint(60, 20), QtCore.QSize(120, 40))
            gutter = preview_area(vp_rect, col, anchor, QtCore.QSize(340, 200))
            if vp_rect.right() - col.right() - 18 >= 220 or col.left() - vp_rect.left() - 18 >= 220:
                self.assertFalse(gutter.intersects(col), f'Preview overlapped column: {gutter} vs {col}')
        finally:
            win.close()


if __name__ == '__main__':
    unittest.main()
