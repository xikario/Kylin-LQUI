"""Concentric radius tokens and QSS focus-radius contracts."""
import math
import re
import sys
import unittest
from pathlib import Path

from PyQt5 import QtCore, QtGui, QtWidgets

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from ui_tokens import RADII, build_settings_style
from design import STYLE
from fusion_view import FUSION_STYLE
import popup_style


def _block(style, selector):
    return style.split(selector + '{', 1)[1].split('}', 1)[0]


def _radius(block):
    match = re.search(r'border-radius:(\d+)px', block)
    return int(match.group(1)) if match else None


def _cubic_point(p0, c1, c2, p3, t):
    u = 1.0 - t
    return (u*u*u*p0[0] + 3*u*u*t*c1[0] + 3*u*t*t*c2[0] + t*t*t*p3[0],
            u*u*u*p0[1] + 3*u*u*t*c1[1] + 3*u*t*t*c2[1] + t*t*t*p3[1])


def _super_distance(x, y, s, n=3.0):
    x, y = abs(x), abs(y)
    f = x**n + y**n - s**n
    gx = n * (x**(n - 1) if x > 1e-18 else 0.0)
    gy = n * (y**(n - 1) if y > 1e-18 else 0.0)
    g = math.hypot(gx, gy)
    return abs(f) / g if g > 1e-18 else abs(f)


class RadiiTokens(unittest.TestCase):
    def test_concentric_radius_ladder(self):
        self.assertEqual(RADII, {'popup': 24, 'card': 16, 'item': 10, 'control': 8, 'pill': 999})
        self.assertEqual(popup_style.RADIUS, RADII['popup'])
        self.assertEqual(popup_style.CORNER_CUBIC_SEGMENTS, 6)
        self.assertIn('kCornerCubicSegments = 6',
                      Path(__file__).resolve().parents[3]
                      .joinpath('shared/liquid-glass/src/GlassCorners.h').read_text())

    def test_generated_qss_keeps_focus_radius(self):
        style = build_settings_style()
        pairs = [
            ('QLineEdit,QComboBox,QPlainTextEdit,QListWidget',
             'QLineEdit:focus,QComboBox:focus,QPlainTextEdit:focus,QListWidget:focus'),
            ('QPushButton,QToolButton', 'QPushButton:focus,QToolButton:focus'),
            ('QPushButton[tabNav="true"]', 'QPushButton[tabNav="true"]:focus'),
        ]
        for normal, focus in pairs:
            with self.subTest(normal=normal):
                self.assertEqual(_radius(_block(style, normal)), RADII['control'])
                self.assertEqual(_radius(_block(style, focus)), RADII['control'])
        self.assertEqual(_radius(_block(style, 'QLineEdit#search')), RADII['control'])
        self.assertEqual(_radius(_block(style, 'QLineEdit#search:focus')), RADII['control'])
        self.assertEqual(_radius(_block(style, 'QFrame[card="true"]')), RADII['card'])
        self.assertEqual(_radius(_block(style, 'QListWidget#navigation::item')), RADII['item'])
        self.assertNotIn('border-radius:10px;', _block(style, 'QPushButton:focus,QToolButton:focus'))
        self.assertIn('border-radius:%spx' % RADII['control'], STYLE)
        self.assertIn('border-radius:%spx' % RADII['control'], FUSION_STYLE)
        self.assertIn('border-radius:%spx' % RADII['item'], FUSION_STYLE)


class PopupBezierParity(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QtWidgets.QApplication.instance() or QtWidgets.QApplication([])

    def test_python_matches_cpp_and_stays_under_0001px(self):
        header = Path(__file__).resolve().parents[3].joinpath('shared/liquid-glass/src/GlassCorners.h').read_text()
        half = header.split('static constexpr qreal half[][2] = {', 1)[1].split('};', 1)[0]
        values = tuple((float(x),float(y)) for x,y in re.findall(r'\{([0-9.]+), ([0-9.]+)\}', half))
        self.assertEqual(values, popup_style.G2_HALF)
        worst = 0.0
        for radius in (16, 18, 24, 32):
            rect = QtCore.QRectF(0, 0, 240, 160)
            path = popup_style.shape(rect, radius)
            s = popup_style.corner_span(rect.width(), rect.height(), radius)
            cubics = 0
            current = None
            for i in range(path.elementCount()):
                el = path.elementAt(i)
                if el.type in (QtGui.QPainterPath.MoveToElement, QtGui.QPainterPath.LineToElement):
                    current = (el.x, el.y)
                    continue
                if el.type != QtGui.QPainterPath.CurveToElement:
                    continue
                c1 = (el.x, el.y)
                c2e = path.elementAt(i + 1)
                p3e = path.elementAt(i + 2)
                c2, p3 = (c2e.x, c2e.y), (p3e.x, p3e.y)
                cubics += 1
                # Map sample into the nearest corner's local superellipse frame.
                for sample in range(81):
                    x, y = _cubic_point(current, c1, c2, p3, sample / 80.0)
                    local = None
                    if x >= rect.right() - s and y <= rect.top() + s:
                        local = (x - (rect.right() - s), (rect.top() + s) - y)
                    elif x >= rect.right() - s and y >= rect.bottom() - s:
                        local = (x - (rect.right() - s), y - (rect.bottom() - s))
                    elif x <= rect.left() + s and y >= rect.bottom() - s:
                        local = ((rect.left() + s) - x, y - (rect.bottom() - s))
                    elif x <= rect.left() + s and y <= rect.top() + s:
                        local = ((rect.left() + s) - x, (rect.top() + s) - y)
                    if local is None:
                        continue
                    worst = max(worst, _super_distance(local[0], local[1], s))
                current = p3
            self.assertEqual(cubics, 4 * popup_style.CORNER_CUBIC_SEGMENTS)
        self.assertLess(worst, 0.0001)

    def test_unit_corner_has_matching_tangent_and_signed_curvature(self):
        last = None
        points = [complex(x, y) for x, y in popup_style.G2_CORNER]
        for i in range(0, 18, 3):
            a, b, c, d = points[i:i+4]
            u, v = b-a, d-c
            start = 2*(u.conjugate()*(c-b)).imag / (3*abs(u)**3)
            end = 2*((c-b).conjugate()*v).imag / (3*abs(v)**3)
            if last is None:
                self.assertAlmostEqual(start, 0, places=10)
            else:
                self.assertLess(abs(u/abs(u)-last[0]), 1e-10)
                self.assertAlmostEqual(start, last[1], places=10)
            last = (v/abs(v), end)
        self.assertAlmostEqual(last[1], 0, places=10)


if __name__ == '__main__':
    unittest.main()
