"""Exercise the native appearance editor without contacting a running desktop."""
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from PyQt5 import QtCore as C, QtGui as G, QtTest as T, QtWidgets as W
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from apple_fixture import Fixture
from main import SettingsWindow
from fence_studio import MaterialPicker
from native_glass import NativeGlass

app = W.QApplication.instance() or W.QApplication([])
app.setQuitOnLastWindowClosed(False)


class StudioTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        env = patch.dict(os.environ, XDG_CONFIG_HOME=tmp.name)
        env.start()
        self.addCleanup(env.stop)
        self.fx = Fixture()
        self.w = SettingsWindow(self.fx,font_scale=1,initial_page='fences:appearance')
        self.w.poll.stop()
        self.w.resize(1040,740)
        self.w.activateWindow()
        T.QTest.qWait(60)
        self.scene = self.w.scroll.widget().fence_scene
        self.picker = self.scene.picker
        self.assertIsInstance(self.picker,MaterialPicker)

    def tearDown(self):
        self.w.close()
        self.w.deleteLater()
        T.QTest.qWait(15)

    def writes(self):
        return [args for _,method,args in self.fx.calls if method in ('Set','Activate')]

    def choose(self,index):
        T.QTest.mouseClick(self.picker,C.Qt.LeftButton,pos=self.picker.cell(index).center())
        T.QTest.qWait(35)

    def test_sample_actions_are_local_and_quiet(self):
        self.scene.group.button(2).click()
        self.scene.expand.click()
        self.scene.fold.click()
        self.assertTrue(self.scene.fold.isChecked())
        self.assertEqual(self.scene.panel().height(),38)
        self.scene.fold.click()
        self.assertGreater(self.scene.panel().height(),160)
        self.scene.expand.click()
        self.w.toggle_theme()
        self.w.search.setText('动态效果')
        self.assertFalse(self.scene.isVisible())
        self.w.search.clear()
        T.QTest.qWait(100)
        self.assertTrue(self.scene.isVisible())
        self.assertGreaterEqual(self.picker.height(),80)
        self.assertEqual(self.writes(),[])

    def test_choice_commits_once_and_keyboard_works(self):
        self.choose(1)
        self.assertEqual(self.writes(),[])
        self.choose(2)
        self.assertEqual(self.picker.currentIndex(),2)
        self.assertEqual(len(self.writes()),1)
        self.assertEqual(self.writes()[0][:2],['appearance','runtime-glassScrim'])
        self.assertEqual(json.loads(self.writes()[0][-1])['value'],2)
        T.QTest.keyClick(self.picker,C.Qt.Key_Left)
        T.QTest.qWait(35)
        self.assertEqual(self.picker.currentIndex(),1)
        self.assertEqual(len(self.writes()),2)

    def test_server_refresh_and_error_rollback(self):
        data=copy.deepcopy(self.fx.pages['fences:appearance'])
        next(f for f in data['fields'] if f['name']=='glassScrim')['value']=3
        self.w.receive_page(data)
        self.assertEqual(self.picker.currentIndex(),3)
        self.assertEqual(self.writes(),[])
        with patch.object(self.fx,'call',side_effect=lambda m,k,a,cb:cb({'ok':False,'error':'未保存'})):
            self.choose(0)
            self.assertEqual(self.picker.currentIndex(),3)
            self.assertIn('未保存',self.w.message.text())
            self.scene.switch.click()
            self.assertTrue(self.scene.switch.isChecked())

    def test_theme_resize_and_disabled_options(self):
        self.picker.model().item(2).setEnabled(False)
        self.choose(2)
        self.assertEqual(self.writes(),[])
        for size in [(720,480),(1040,740)]:
            self.w.resize(*size)
            self.w.toggle_theme()
            T.QTest.qWait(45)
            self.assertGreaterEqual(self.picker.height(),80)
            self.assertTrue(self.scene.rect().contains(self.scene.panel()))
            self.assertFalse(self.scene.group.button(2).geometry().intersects(self.scene.expand.geometry()))
        self.assertEqual(self.w.scroll.horizontalScrollBar().maximum(),0)

    def test_no_native_bridge_fallback(self):
        with patch('fence_studio.NativeGlass',side_effect=OSError('no bridge')):
            self.scene.baked_key=None
            self.scene.bake()
        self.assertFalse(self.scene.property('nativeMaterial'))
        self.assertEqual(len(self.picker.samples),4)
        self.assertNotEqual(self.scene.frames[0],self.scene.frames[3])
        self.assertEqual(self.writes(),[])

    def test_native_swatch_cache_is_separate_from_popup(self):
        if not (Path(__file__).resolve().parents[2]/'ukui-panel-liquid/build/liblqui-glass-bridge.so').exists():
            self.skipTest('build lqui-glass-bridge for native checks')
        image=G.QImage(360,180,G.QImage.Format_RGB32)
        image.fill(G.QColor('#568bca'))
        p=G.QPainter(image)
        p.fillRect(45,30,120,60,G.QColor('#ce7d4a'))
        p.end()
        bridge=NativeGlass(image,image.rect())
        self.addCleanup(bridge.close)
        rect=C.QRect(12,12,240,130)
        popup=bridge.render(rect,1,18)
        samples=[bridge.render(rect,1,18,fence_preset=i) for i in range(4)]
        self.assertTrue(all(not img.isNull() and img.pixelColor(0,0).alpha()==0 for img in samples))
        self.assertTrue(all(samples[i]!=samples[i+1] for i in range(3)))
        self.assertEqual(bridge.cached(rect,1,18),popup)
        self.assertEqual(bridge.render(rect,1,18,fence_preset=1),samples[1])
        self.assertEqual(bridge.render_count,5)
        bridge.cache.clear()
        self.assertEqual(bridge.render(rect,1,18),popup)


if __name__=='__main__':unittest.main()
