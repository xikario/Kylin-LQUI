"""Cold navigation, stored/effective policy, offline guidance and draft protection."""
import copy
import sys
import unittest
from pathlib import Path
from unittest.mock import patch
from PyQt5 import QtCore as C, QtWidgets as W, QtTest as T
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from apple_fixture import Fixture
from main import SettingsWindow
from settings_guide import Target, search, panel_guidance
import effects_policy

app = W.QApplication.instance() or W.QApplication([])


class Guidance(unittest.TestCase):
    def setUp(self):
        self.b = Fixture()
        self.b.pages['panel:layout'] = dict(title='任务栏布局与托盘',ok=True,fields=[
            dict(id='center', name='liquidPanelCentered', kind='boolean', label='任务栏居中', value=True),
            dict(id='feedback', name='liquidDockClickFeedback', kind='boolean', label='点击反馈', value=True),
            dict(id='reset', name='liquidPanelResetDefaults', kind='action', label='恢复任务栏默认值')])
        self.w = SettingsWindow(self.b, font_scale=1)
        self.w.poll.stop(); T.QTest.qWait(60)

    def tearDown(self):
        self.w.confirm_discard=lambda:True
        self.w.close(); self.w.deleteLater(); T.QTest.qWait(20)

    def writes(self):
        return [x for x in self.b.calls if x[1] in ('Set','Activate')]

    def test_aliases_available_cold_without_services_or_values(self):
        for term, field in [('任务栏长度','liquidPanelCenteredLength'), ('图标变大','liquidDockHoverMagnification'),
                            ('输入法皮肤','preset'), ('候选词数量','Interface/PageSize'), ('桌面没了','')]:
            self.assertEqual(search(term,{}, {})[0].field,field)
        self.assertGreaterEqual(len(search('开机启动',{},{})),3)
        self.assertFalse(search('PRIVATE',{}, {'abc':[dict(kind='text',label='说明',name='a',value='PRIVATE'),
            dict(secret=True,kind='text',label='PRIVATE',name='b')]}))
        calls=len(self.b.calls)
        self.w.search.setText('任务栏居中')
        self.assertEqual(len(self.b.calls),calls)
        self.assertNotIn('panel:layout', self.w.page_cache)
        T.QTest.keyClick(self.w.search,C.Qt.Key_Return);T.QTest.qWait(180)
        self.assertEqual(self.w.current,'panel:layout')
        self.assertTrue(self.w.fields['center']['row'].findChild(W.QFrame,'searchMark').isVisible())
        self.assertFalse(self.writes())

    def test_tab_destination_switches_only_the_tab(self):
        self.b.pages['input:general']=dict(title='输入法',ok=True,fields=[
            dict(id='tabs', name='qt_tabwidget_tabbar',kind='tabs',options=['外观与界面','字体'],value=0),
            dict(id='font', name='Fonts/Size', kind='number',label='字号',min=8,max=25,value=12)])
        self.w.jump(Target('input:general','字体','Fonts/Size','字体'));T.QTest.qWait(200)
        self.assertEqual([c[2][1] for c in self.writes()],['tabs'])
        self.assertEqual(self.w.fields['tabs']['control'].currentIndex(),1)
        self.assertTrue(self.w.fields['font']['row'].findChild(W.QFrame,'searchMark'))

    def test_effect_cap_changes_explanation_not_stored_preferences(self):
        source=self.b.pages['panel:layout'];before=copy.deepcopy(source)
        with patch.object(effects_policy,'level',return_value='balanced'):
            self.w.open_page('panel:layout');T.QTest.qWait(70)
            entry=self.w.fields['feedback'];self.assertFalse(entry['control'].isEnabled())
            self.assertFalse(entry['control'].isChecked());self.assertTrue(self.w.policy_link.isVisible())
            self.assertIn('已保留：开启',entry['row'].help.text())
        with patch.object(effects_policy,'level',return_value='full'), patch.object(effects_policy,'reduced_motion',return_value=False):
            self.w.receive_page(source)
            self.assertTrue(entry['control'].isEnabled());self.assertTrue(entry['control'].isChecked())
        self.assertEqual(source,before);self.assertFalse(self.writes())

    def test_reset_cancel_never_calls_backend(self):
        self.w.open_page('panel:layout'); T.QTest.qWait(50)
        with patch('prompt_sheet.confirm',return_value=False) as dialog:
            self.w.fields['reset']['control'].click()
            self.assertIn('全宽',dialog.call_args.args[2]);self.assertTrue(dialog.call_args.kwargs['risky'])
        self.assertFalse(self.writes())

    def test_draft_cannot_be_lost_on_jump_or_close_while_saving(self):
        self.w.open_page('panel:layout');T.QTest.qWait(50)
        self.w._page_data.update(commitControl='applySettings',dirty=True)
        with patch('prompt_sheet.confirm',return_value=False):
            self.w.jump(Target('overview','桌面概览'))
        self.assertEqual(self.w.current,'panel:layout')
        self.w._page_data['applying']=True
        self.assertFalse(self.w.close());self.assertTrue(self.w.isVisible())
        self.w._page_data['applying']=False

    def test_standby_is_not_an_error_or_automatic_launch(self):
        with patch.object(self.w,'module_command',return_value=('/bin/true',[])), \
             patch.object(C.QProcess,'startDetached') as start:
            self.w.open_page('space:general');T.QTest.qWait(30)
            self.w.receive_page(dict(ok=False,offline=True))
            buttons=lambda:[x.text() for x in self.w.scroll.findChildren(W.QPushButton) if x.isVisible()]
            self.assertIn('只加载设置',buttons()); self.assertEqual(self.w.message.text(),'')
            self.w.receive_page(dict(ok=False,reason='timeout',error='超时'))
            self.assertNotIn('只加载设置',buttons());self.assertIn('重新读取',buttons())
            start.assert_not_called()

    def test_diagnostics_hidden_until_requested(self):
        self.assertFalse(self.w.diagnostics.content.isVisible())
        self.w.jump(Target('overview','诊断详情','diagnostics'));T.QTest.qWait(110)
        self.assertTrue(self.w.diagnostics.content.isVisible())
        self.assertFalse(self.w.help.bubble.isWindow())
