#!/usr/bin/python3
import unittest
from unittest.mock import Mock, patch
import session_bridge as bridge
import desktop_health as health


class Login(unittest.TestCase):
    def setUp(self):
        self.now = 0
        self.native = []
        self.session = Mock()
        self.session.visible_fences.return_value = (':1.3', {'pid':42}, [{'window':1}])
        self.session.module.side_effect = self.stop
        self.stub(bridge.time,'monotonic',side_effect=lambda:self.now)
        self.stub(bridge.time,'sleep',side_effect=self.tick)
        self.stub(bridge,'user_unit_active',return_value=True)
        self.native_pid=self.stub(bridge,'managed_native_pid',return_value=0)
        self.stub(bridge,'guard_running',return_value=False)
        self.stub(bridge,'read_state',return_value={})
        self.stub(bridge,'native_desktops',side_effect=lambda:self.native)
        self.surfaces = self.stub(bridge,'native_surfaces',return_value=[{'viewable':True,'desktop':True}])

    def stub(self, obj, name, **kwargs):
        mock = patch.object(obj, name, **kwargs)
        self.addCleanup(mock.stop)
        return mock.start()

    def tick(self, delta):
        self.now += delta
        if 3 <= self.now < 3+delta:
            self.native=[{'pid':22}]

    def stop(self, method):
        self.assertEqual(method, 'stopModule')
        self.native=[]
        return True

    def test_delayed_provider(self):
        self.assertTrue(bridge.reconcile(self.session)['stopRequested'])
        self.session.module.assert_called_once()
        self.assertGreaterEqual(self.now, 5)

    def test_owned_native_unit_is_released_only_by_identity(self):
        self.native_pid.return_value=22
        self.stub(bridge,'process_identity',return_value={'pid':22})
        def stop(argv,**kwargs):
            self.assertEqual(argv[-2:],['stop',bridge.NATIVE_UNIT])
            self.native=[]
        ctl=self.stub(bridge.subprocess,'run',side_effect=stop)
        self.assertTrue(bridge.reconcile(self.session)['stopRequested'])
        ctl.assert_called_once()
        self.session.module.assert_not_called()

    def test_file_window_prevents_stop(self):
        self.surfaces.return_value.append({'viewable':False,'desktop':False})
        with self.assertRaises(RuntimeError): bridge.reconcile(self.session,timeout=7)
        self.session.module.assert_not_called()

    def test_fences_not_ready(self):
        self.session.visible_fences.side_effect=RuntimeError('not mapped')
        with self.assertRaises(RuntimeError): bridge.reconcile(self.session,timeout=7)
        self.session.module.assert_not_called()

    def test_no_false_success_on_ignored_stop(self):
        self.session.module.side_effect=None
        with self.assertRaises(RuntimeError): bridge.reconcile(self.session,timeout=8)
        self.assertTrue(self.native)

    def test_owner_switch_and_unmapped_window(self):
        self.surfaces.return_value=[{'desktop':True,'viewable':False}]
        with self.assertRaises(RuntimeError): bridge.reconcile(self.session,timeout=7)
        self.session.module.assert_not_called()
        self.surfaces.return_value=[{'desktop':True,'viewable':True}]
        self.session.visible_fences.side_effect=lambda: (str(self.session.visible_fences.call_count),{'pid':42},[{}])
        with self.assertRaises(RuntimeError): bridge.reconcile(self.session,timeout=2)
        self.session.module.assert_not_called()

    def test_health_rejects_duplicates_and_missing_item(self):
        self.stub(health,'Session',return_value=self.session)
        self.stub(health,'panel_status',return_value={'taskbar':'liquid-panel','visibleTaskbarHosts':1})
        self.stub(health,'user_unit_active',side_effect=lambda name:'fallback' not in name)
        self.stub(health,'native_surface_ready',return_value=False)
        native = self.stub(health,'native_desktops',return_value=[])
        self.stub(health.Path,'read_bytes',return_value=b'')
        im = self.stub(health,'input_status',return_value=dict(inputUI='fcitx-kimpanel-ui',
                      trayReady=True,trayHost=True,trayItems=1,trayItemLive=True))
        self.assertTrue(health.inspect()['ok'])
        native.return_value=[{'pid':22}]
        self.assertFalse(health.inspect()['ok'])
        native.return_value=[]
        for n in (2,0):
            im.return_value['trayItems']=n
            self.assertFalse(health.inspect()['ok'])


if __name__=='__main__': unittest.main()
