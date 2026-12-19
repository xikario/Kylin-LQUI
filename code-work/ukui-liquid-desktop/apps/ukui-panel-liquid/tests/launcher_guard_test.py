import base64,hashlib,importlib.machinery,importlib.util,json,os,signal,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
path=Path(__file__).resolve().parents[1]/'scripts/ukui-panel-liquid'
loader=importlib.machinery.SourceFileLoader('launcher_guard',str(path));spec=importlib.util.spec_from_loader(loader.name,loader);guard=importlib.util.module_from_spec(spec);loader.exec_module(guard)
REAL_X_ALIVE=getattr(guard,'x_alive',None)

class FakeChild:
    def __init__(self,pid,code):
        self.pid=pid;self._code=code
    def poll(self):
        return None
    def send_signal(self,_sig):
        pass
    def wait(self):
        return self._code

class GuardTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
        self.panel=self.root/'panel';self.panel.write_text('#!/usr/bin/python3\nimport sys\nsys.exit(42)\n');self.panel.chmod(0o755)
        plugin=self.root/'.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so';plugin.parent.mkdir(parents=True);plugin.touch()
        self.bridge=plugin.parents[2]/'liblqui-calendar-geometry-bridge.so';self.bridge.write_bytes(b'fixture bridge');guard.CALENDAR_BRIDGE_SHA256=guard.digest(self.bridge)
        guard.PANEL=self.panel;guard.PLUGIN_SHA256=guard.digest(plugin)
        self.guard_lib=plugin.parents[2]/'liblqui-panel-dbus-guard.so';self.guard_lib.write_bytes(b'fixture guard');guard.DBUS_GUARD_SHA256=guard.digest(self.guard_lib)
        guard.HOST_MANIFEST_B64=base64.b64encode(json.dumps({str(self.panel):guard.digest(self.panel)}).encode()).decode()
        for context in [patch.object(guard.Path,'home',return_value=self.root),patch.dict(os.environ,XDG_RUNTIME_DIR=str(self.root)),patch.object(guard.sys,'argv',['fixture'])]:context.start();self.addCleanup(context.stop)
        real_spawn=guard.subprocess.Popen
        def spawn(*args,**kwargs):
            self.last_cmd=args[0] if args else kwargs.get('args')
            self.child_env=kwargs.get('env',{}).copy();kwargs['env']=self.child_env.copy();kwargs['env'].pop('LD_PRELOAD',None)
            self.last_popen_kwargs=kwargs
            return real_spawn(*args,**kwargs)
        context=patch.object(guard.subprocess,'Popen',side_effect=spawn);context.start();self.addCleanup(context.stop)
        for sig in (signal.SIGTERM,signal.SIGINT,signal.SIGHUP,signal.SIGQUIT):self.addCleanup(signal.signal,sig,signal.getsignal(sig))
        for context in [patch.object(guard,'x_alive',return_value=True),patch.object(guard,'EXTERNAL_STOP_GRACE',0),patch.object(guard,'NATIVE_RESTART_BACKOFF',0)]:context.start();self.addCleanup(context.stop)
        # Keep decisions independent of the developer's actual login state.
        bus = patch.object(guard.SessionLifetime, 'property', return_value=None)
        bus.start(); self.addCleanup(bus.stop)
        session = patch.dict(os.environ, XDG_SESSION_ID='')
        session.start(); self.addCleanup(session.stop)
        self.assertFalse(hasattr(guard,'native_fallback'))
    def plugin_dir(self):
        return self.root/'.local/lib/ukui-panel-liquid/plugins'
    def events(self):
        log=self.root/'.local/state/ukui-panel-liquid/launcher-events.jsonl'
        return [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []
    def kill_self_panel(self,sig='SIGTERM'):
        self.panel.write_text('#!/usr/bin/python3\nimport os,signal\nos.kill(os.getpid(),signal.'+sig+')\n')
        guard.HOST_MANIFEST_B64=base64.b64encode(json.dumps({str(self.panel):guard.digest(self.panel)}).encode()).decode()

    def test_host_change_is_detected(self):
        self.assertTrue(guard.compatible());self.panel.write_text('changed');self.assertFalse(guard.compatible())
    def test_crash_falls_back_and_keeps_supervising_native(self):
        children=[FakeChild(101,42),FakeChild(102,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,2)
            self.assertEqual(spawn.call_args_list[0][0][0][:2],[str(self.panel),'-style'])
            self.assertEqual(spawn.call_args_list[1][0][0],[str(self.panel)])
            self.assertTrue(spawn.call_args_list[1][1].get('start_new_session'))
        self.assertTrue((self.root/'kylin-lqui-panel-failed.json').is_file())
        self.assertIn('liquid-exit-42',[e.get('reason') for e in self.events() if e['event']=='native-fallback'])
        with patch.object(guard.subprocess,'Popen',return_value=FakeChild(201,0)) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_args[0][0],[str(self.panel)])
    def test_modified_plugin_never_enters_liquid_mode(self):
        plugin=self.root/'.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so'
        plugin.write_bytes(b'changed')
        with patch.object(guard.subprocess,'Popen',return_value=FakeChild(1,0)) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,1)
            self.assertEqual(spawn.call_args[0][0],[str(self.panel)])
            self.assertEqual(spawn.call_args[1]['env']['LD_PRELOAD'],str(self.guard_lib))
        log=self.root/'.local/state/ukui-panel-liquid/launcher-events.jsonl'
        self.assertIn('plugin-mismatch',log.read_text())
    def test_invalid_guard_is_not_preloaded_into_native_fallback(self):
        self.guard_lib.write_bytes(b'changed')
        with patch.object(guard.subprocess,'Popen',return_value=FakeChild(1,0)) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertNotIn(str(self.guard_lib),spawn.call_args[1]['env'].get('LD_PRELOAD',''))
    def test_original_fallback_drops_inherited_private_preloads(self):
        with patch.dict(os.environ,LD_PRELOAD=str(self.bridge)+':'+str(self.guard_lib)):
            env=guard.build_env('native',self.plugin_dir(),self.bridge,self.guard_lib,False)
            self.assertNotIn('LD_PRELOAD',env)
    def test_clean_shutdown_does_not_quarantine(self):
        self.kill_self_panel()
        with patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())
        self.assertEqual(self.child_env['LD_PRELOAD'],str(self.guard_lib)+':'+str(self.bridge))
    def test_external_stop_without_replacement_restores_a_panel(self):
        self.kill_self_panel()
        native=FakeChild(202,0)
        real_spawn=None
        calls=[]
        def spawn(cmd,*args,**kwargs):
            calls.append(cmd)
            if len(calls)==1:
                return real_spawn(cmd,*args,**kwargs)
            return native
        real_spawn=guard.subprocess.Popen
        with patch.object(guard.subprocess,'Popen',side_effect=spawn), \
                patch.object(guard,'panel_running',side_effect=[False,True]):
            self.assertEqual(guard.main(),0)
        self.assertEqual(calls[1],[str(self.panel)])
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())
        self.assertIn('external-stop-no-panel',[e.get('reason') for e in self.events()])
    def test_session_teardown_is_not_a_crash(self):
        self.panel.write_text('#!/usr/bin/python3\nimport sys\nsys.exit(1)\n')
        guard.HOST_MANIFEST_B64=base64.b64encode(json.dumps({str(self.panel):guard.digest(self.panel)}).encode()).decode()
        with patch.object(guard,'x_alive',return_value=False):
            self.assertEqual(guard.main(),0)
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())
        self.assertIn('session-ended',[e['event'] for e in self.events()])
    def test_reboot_while_x_is_still_alive_does_not_trip_fuse(self):
        with patch.object(guard.SessionLifetime, 'property', side_effect=lambda system, *a: system), \
             patch.object(guard.subprocess, 'Popen', return_value=FakeChild(1, 1)) as spawn:
            self.assertEqual(guard.main(), 0)
            self.assertEqual(spawn.call_count, 1)
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())
        self.assertEqual(self.events()[-1]['reason'], 'system-shutdown')

    def test_graphical_target_stops_during_exit_grace(self):
        with patch.object(guard.SessionLifetime, 'target_state', side_effect=['active', 'active', 'inactive']), \
             patch.object(guard.subprocess, 'Popen', return_value=FakeChild(1, 1)) as spawn:
            self.assertEqual(guard.main(), 0)
            self.assertEqual(spawn.call_count, 1)
        self.assertEqual(self.events()[-1]['reason'], 'graphical-session-stopped')

    def test_termination_while_waiting_does_not_recover(self):
        def request_stop(_):
            signal.raise_signal(signal.SIGTERM)
        with patch.object(guard.time, 'sleep', side_effect=request_stop), \
             patch.object(guard.subprocess, 'Popen', return_value=FakeChild(1, 1)) as spawn:
            self.assertEqual(guard.main(), 0)
            self.assertEqual(spawn.call_count, 1)
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())

    def test_inactive_target_without_transition_is_not_logout(self):
        with patch.object(guard.SessionLifetime, 'target_state', return_value='inactive'):
            lifetime = guard.SessionLifetime()
            self.assertIsNone(lifetime.ending())
            lifetime.session = self.root/'session'
            lifetime.session.write_text('STATE=online\nACTIVE=0\n')
            self.assertIsNone(lifetime.ending())
            lifetime.session.write_text('STATE=closing\n')
            self.assertEqual(lifetime.ending(), 'login-closing')
            lifetime.session.unlink()
            self.assertEqual(lifetime.ending(), 'login-removed')

    def test_crash_records_signal_name(self):
        children=[FakeChild(101,-signal.SIGSEGV),FakeChild(102,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children), \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
        exits=[e for e in self.events() if e['event']=='liquid-exit']
        self.assertEqual(exits[-1]['signal'],'SIGSEGV')
    def test_stale_failure_marker_does_not_disable_liquid_forever(self):
        import time
        marker=self.root/'kylin-lqui-panel-failed.json'
        plugin_hash=guard.PLUGIN_SHA256
        self.panel.write_text('#!/usr/bin/python3\n');guard.HOST_MANIFEST_B64=base64.b64encode(json.dumps({str(self.panel):guard.digest(self.panel)}).encode()).decode()
        marker.write_text(json.dumps({'plugin':plugin_hash,'exitCode':1,'time':time.time()-7200}))
        with patch.object(guard,'panel_running',return_value=True):self.assertEqual(guard.main(),0)
        self.assertIn('LD_PRELOAD',self.child_env)
        self.assertEqual(self.last_cmd[:2],[str(self.panel),'-style'])
        del self.child_env
        marker.write_text(json.dumps({'plugin':plugin_hash,'exitCode':1,'time':time.time()}))
        with patch.object(guard.subprocess,'Popen',return_value=FakeChild(9,0)) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_args[0][0],[str(self.panel)])
    def test_x_alive_checks_the_display_socket(self):
        import socket
        with patch.dict(os.environ,DISPLAY=':987654'):self.assertFalse(REAL_X_ALIVE())
        with patch.dict(os.environ):
            os.environ.pop('DISPLAY',None);self.assertTrue(REAL_X_ALIVE())
        folder=self.root/'x11';folder.mkdir();path=folder/'X77'
        server=socket.socket(socket.AF_UNIX);server.bind(str(path));server.listen(1);self.addCleanup(server.close)
        with patch.dict(os.environ,DISPLAY=':77.0'),patch.object(guard,'X11_SOCKET_DIR',str(folder)):self.assertTrue(REAL_X_ALIVE())
    def test_missing_or_changed_bridge_preserves_original_panel(self):
        for value in (None,b'changed'):
            if value is None:self.bridge.unlink()
            else:self.bridge.write_bytes(value)
            with patch.object(guard.subprocess,'Popen',return_value=FakeChild(1,0)) as spawn, \
                    patch.object(guard,'panel_running',return_value=True):
                self.assertEqual(guard.main(),0)
                self.assertEqual(spawn.call_args[0][0],[str(self.panel)])
            if value is None:
                self.bridge.write_bytes(b'fixture bridge')
    def test_isolated_crash_after_stable_uptime_recovers_in_liquid_mode(self):
        children=[FakeChild(101,-signal.SIGSEGV),FakeChild(102,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children) as spawn, \
                patch.object(guard.time,'monotonic',side_effect=[0.0,130.0,131.0,132.0,132.0]), \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,2)
            self.assertEqual(spawn.call_args_list[1][0][0][:2],[str(self.panel),'-style'])
        self.assertFalse((self.root/'kylin-lqui-panel-failed.json').exists())
        self.assertIn('liquid-recover',[e['event'] for e in self.events()])
    def test_repeated_crash_within_recovery_cooldown_trips_circuit_breaker(self):
        children=[FakeChild(101,-signal.SIGSEGV),FakeChild(102,-signal.SIGSEGV),FakeChild(103,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children) as spawn, \
                patch.object(guard.time,'monotonic',side_effect=[0.0,130.0,131.0,300.0,301.0,302.0,302.0]), \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,3)
            self.assertEqual(spawn.call_args_list[2][0][0],[str(self.panel)])
        self.assertTrue((self.root/'kylin-lqui-panel-failed.json').is_file())
        self.assertIn('liquid-recover',[e['event'] for e in self.events()])
        self.assertIn('native-fallback',[e['event'] for e in self.events()])
    def test_recovery_aborts_if_host_or_plugin_changed(self):
        plugin=self.root/'.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so'
        class MutatingChild(FakeChild):
            def wait(self):
                plugin.write_bytes(b'mutated')
                return -signal.SIGSEGV
        with patch.object(guard.subprocess,'Popen',side_effect=[MutatingChild(101,0),FakeChild(102,0)]) as spawn, \
                patch.object(guard.time,'monotonic',side_effect=[0.0,130.0,131.0,132.0,132.0]), \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,2)
            self.assertEqual(spawn.call_args_list[1][0][0],[str(self.panel)])
        reasons=[e.get('reason') for e in self.events() if e['event']=='native-fallback']
        self.assertEqual(reasons,['recovery-plugin-mismatch'])
    def test_sighup_is_ignored_and_child_uses_new_session(self):
        seen={'sighup':None,'new_session':None}
        def spawn(*args,**kwargs):
            seen['sighup']=signal.getsignal(signal.SIGHUP)
            seen['new_session']=kwargs.get('start_new_session')
            return FakeChild(11,0)
        with patch.object(guard.subprocess,'Popen',side_effect=spawn), \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
        self.assertEqual(seen['sighup'],signal.SIG_IGN)
        self.assertTrue(seen['new_session'])
        self.assertFalse(any(e.get('requested_stop') for e in self.events() if e['event'].endswith('-exit')))
    def test_child_sighup_does_not_quit_supervisor(self):
        children=[FakeChild(101,-signal.SIGHUP),FakeChild(102,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children) as spawn, \
                patch.object(guard,'panel_running',return_value=True):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_count,2)
            self.assertEqual(spawn.call_args_list[1][0][0],[str(self.panel)])
        self.assertIn('native-fallback',[e['event'] for e in self.events()])
        self.assertTrue((self.root/'kylin-lqui-panel-failed.json').is_file())
    def test_fuse_expiry_allows_liquid_again(self):
        marker=self.root/'kylin-lqui-panel-failed.json'
        marker.write_text(json.dumps({'plugin':guard.PLUGIN_SHA256,'exitCode':11,'time':0}))
        children=[FakeChild(301,-signal.SIGSEGV),FakeChild(302,0)]
        with patch.object(guard.subprocess,'Popen',side_effect=children) as spawn, \
                patch.object(guard,'panel_running',return_value=True), \
                patch.object(guard,'failure_marker_active',side_effect=[True,False]):
            self.assertEqual(guard.main(),0)
            self.assertEqual(spawn.call_args_list[0][0][0],[str(self.panel)])
            self.assertEqual(spawn.call_args_list[1][0][0][:2],[str(self.panel),'-style'])
        self.assertIn('native-start',[e['event'] for e in self.events()])
        self.assertIn('liquid-start',[e['event'] for e in self.events()])

if __name__=='__main__':unittest.main()
