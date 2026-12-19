import shutil
import subprocess
import sys
import unittest
from pathlib import Path

from PyQt5 import QtCore, QtGui, QtTest, QtWidgets

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from ui_components import DownwardCombo


class ComboAnchorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app=QtWidgets.QApplication.instance() or QtWidgets.QApplication([])

    def test_current_option_stays_legible_with_a_light_selection_palette(self):
        combo=DownwardCombo()
        combo.addItems(['Codex','Command Code'])
        combo.setCurrentIndex(1)
        option=QtWidgets.QStyleOptionViewItem()
        option.initFrom(combo.view())
        option.state|=QtWidgets.QStyle.State_Selected
        option.palette.setColor(QtGui.QPalette.HighlightedText,QtCore.Qt.white)
        image=QtGui.QImage(240,36,QtGui.QImage.Format_RGB32)
        image.fill(QtCore.Qt.white)
        option.rect=image.rect()
        painter=QtGui.QPainter(image)
        combo.itemDelegate().paint(painter,option,combo.model().index(1,0))
        painter.end()
        def ink(left,right):
            return sum(image.pixelColor(x,y).red()<100 for x in range(left,right) for y in range(3,33))
        self.assertGreater(ink(8,28),6,'committed choice has a visible check')
        self.assertGreater(ink(32,160),25,'selected text stays dark on the light fill')
        combo.deleteLater()

    def test_last_row_at_screen_bottom_can_open_upwards(self):
        area = self.app.primaryScreen().availableGeometry()
        combo = DownwardCombo()
        combo.setWindowFlag(QtCore.Qt.FramelessWindowHint, True)
        combo.addItems(['普通', '增强', '关闭'])
        combo.setGeometry(area.left()+50, area.bottom()-30, 200, 30)
        combo.show()
        QtTest.QTest.qWait(30)
        combo.showPopup()
        QtTest.QTest.qWait(30)
        try:
            popup = combo.view().window()
            self.assertTrue(popup.isVisible())
            self.assertLessEqual(popup.geometry().bottom(), combo.mapToGlobal(QtCore.QPoint()).y())
            self.assertTrue(area.contains(popup.geometry()))
        finally:
            combo.hidePopup()
            combo.close()
            combo.deleteLater()

    def test_hover_never_moves_popup_or_scrolls_the_list(self):
        for count,selected in ((4,2),(50,30)):
            with self.subTest(count=count):
                combo=DownwardCombo()
                combo.setGeometry(90,120,280,36)
                combo.addItems(['Option %d' % i for i in range(count)])
                combo.setCurrentIndex(selected)
                combo.show()
                try:
                    QtTest.QTest.qWait(30)
                    combo.showPopup()
                    QtTest.QTest.qWait(80)
                    view=combo.view()
                    popup=view.window()
                    self.assertTrue(popup.windowFlags() & QtCore.Qt.NoDropShadowWindowHint)
                    if self.app.platformName()=='xcb' and shutil.which('xprop'):
                        prop=subprocess.check_output(['xprop','-id',hex(int(popup.winId())),'_KDE_NET_WM_SHADOW'])
                        self.assertNotIn(b' = ',prop,'native style installed compositor shadow tiles')
                    geometry=popup.geometry()
                    self.assertEqual(geometry.top(),combo.mapToGlobal(QtCore.QPoint(0,combo.height())).y())
                    combo.resize(combo.width()-24,combo.height())
                    QtTest.QTest.qWait(30)
                    geometry=popup.geometry()
                    self.assertEqual(geometry.x(),combo.mapToGlobal(QtCore.QPoint(0,0)).x())
                    self.assertEqual(geometry.width(),combo.width())
                    offset=view.verticalScrollBar().value()
                    for y in (view.viewport().height()-2,2):
                        QtTest.QTest.mouseMove(view.viewport(),QtCore.QPoint(12,y))
                        QtTest.QTest.qWait(320)
                        self.assertEqual(popup.geometry(),geometry)
                        self.assertEqual(view.verticalScrollBar().value(),offset)
                        self.assertEqual(combo.currentIndex(),selected)
                    QtTest.QTest.keyClick(view,QtCore.Qt.Key_Escape)
                    self.assertFalse(popup.isVisible())
                finally:
                    combo.close()
                    combo.deleteLater()
