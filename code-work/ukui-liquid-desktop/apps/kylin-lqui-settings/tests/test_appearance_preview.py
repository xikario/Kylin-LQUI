import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from PyQt5 import QtCore as C, QtTest as T, QtWidgets as W
from appearance_preview import preview_area
from apple_fixture import Fixture
from main import SettingsWindow


class AppearancePreviewTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app=W.QApplication.instance() or W.QApplication([])
        cls.app.setQuitOnLastWindowClosed(False)

    def test_placement_on_small_and_offset_screens(self):
        for screen,owner in [(C.QRect(-1600,0,1600,900),C.QRect(-1380,100,900,640)),
                             (C.QRect(0,0,800,600),C.QRect(0,0,800,600))]:
            for y in (owner.top()+50,owner.center().y(),owner.bottom()-55):
                anchor=C.QRect(owner.left()+200,y,owner.width()-240,36)
                rect=preview_area(screen,owner,anchor,C.QSize(516,690))
                self.assertFalse(rect.isEmpty())
                self.assertTrue(screen.contains(rect))
                self.assertFalse(anchor.intersects(rect))

    def test_drag_updates_sample_and_preview_never_submits_settings(self):
        fixture=Fixture()
        controls=[('settingWidth',480,360,1000,10),('settingHeight',680,420,1400,10),
                  ('settingDelay',850,200,3000,50),('settingFont',11,8,20,1)]
        fixture.pages['ai:general']={'ok':True,'title':'任务栏 AI 助手','fields':[dict(kind='number',id=n,name=n,label=n,value=v,min=lo,max=hi,step=step,enabled=True)
                                                        for n,v,lo,hi,step in controls]}
        class Placement:
            def request(self,size,screen,done):
                done(C.QRect(screen.left()+80,screen.top()+60,size.width(),size.height()))
            def cancel(self):
                pass
        w=SettingsWindow(fixture,font_scale=1,station_placement=Placement())
        try:
            w.open_page('ai:general');T.QTest.qWait(240)
            self.assertTrue(w.peek_button.isVisible())
            self.assertFalse(w.peek.isVisible())
            slider=w.fields['settingWidth']['control']
            slider.setFocus();slider.setSliderDown(True);slider.setSliderPosition(16);T.QTest.qWait(90)
            self.assertTrue(w.peek.isVisible())
            self.assertEqual(w.peek.canvas.values['settingWidth'],520)
            target=C.QRect(W.QApplication.primaryScreen().geometry().topLeft()+C.QPoint(80,60),C.QSize(520,680))
            self.assertEqual(w.peek.geometry(),target)
            self.assertEqual(w.peek.canvas.size(),target.size())
            self.assertTrue(w.peek.windowFlags() & C.Qt.WindowTransparentForInput)
            self.assertFalse(w.peek.isActiveWindow())
            writes=lambda:[c for c in fixture.calls if c[1] in ('Set','Activate')]
            self.assertEqual(writes(),[])
            slider.setSliderDown(False);T.QTest.qWait(50)
            self.assertEqual(len(writes()),1)
            w.peek_button.click();T.QTest.qWait(20)
            T.QTest.keyClick(slider,C.Qt.Key_Escape);T.QTest.qWait(20)
            self.assertFalse(w.peek.isVisible());self.assertFalse(w.peek_button.isChecked())
            w.peek_button.click();w.open_page('fences:appearance');T.QTest.qWait(40)
            self.assertFalse(w.peek.isVisible())
            self.assertEqual(len(writes()),1)
        finally:
            w.confirm_discard=lambda:True
            w.close();w.deleteLater();T.QTest.qWait(25)
