#!/usr/bin/env python3
"""Dock adaptation against the real OEM taskbar in private X11/D-Bus/config."""
import argparse, ast, configparser, ctypes, json, os, pathlib, re, shutil, signal, socket, sqlite3, subprocess, sys, tempfile, time, datetime

ROOT=pathlib.Path(__file__).resolve().parents[1]
BUILD=pathlib.Path(os.environ.get('LQUI_PANEL_TEST_BUILD',str(ROOT/'build')))
parser=argparse.ArgumentParser()
parser.add_argument('--output',type=pathlib.Path,default=ROOT/'build/artifacts/dock-port')
parser.add_argument('--inspect',action='store_true')
parser.add_argument('--calendar-native',action='store_true')
parser.add_argument('--cohesive',action='store_true')
parser.add_argument('--system-items',action='store_true')
parser.add_argument('--system-items-only',action='store_true')
parser.add_argument('--blank-menu-only',action='store_true',help='Check centered Dock geometry across native background context menus')
parser.add_argument('--calendar-regression-only',action='store_true')
parser.add_argument('--calendar-editor-only',action='store_true')
parser.add_argument('--wechat-count-only',action='store_true')
parser.add_argument('--wechat-attention-only',action='store_true')
parser.add_argument('--indicators-only',action='store_true')
parser.add_argument('--settings-only',action='store_true',help='Only settings protocol/client checks on the isolated native host')
parser.add_argument('--settings-center',type=pathlib.Path)
parser.add_argument('--launcher',type=pathlib.Path)
args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
if args.wechat_count_only:args.wechat_attention_only=True
if args.system_items_only or args.calendar_regression_only:args.system_items=True
assert os.environ.get('DOCK_ISOLATED')=='1','Run on a private Xvfb and D-Bus session'
owned=subprocess.check_output(['gdbus','call','--session','--dest','org.freedesktop.DBus','--object-path','/org/freedesktop/DBus','--method','org.freedesktop.DBus.NameHasOwner','org.ukui.AiStationPanel'],text=True)
assert 'false' in owned,'Refusing the running user panel bus; use a fresh dbus-run-session'

def nodes(w):
    yield w
    for child in w.get('children',[]):yield from nodes(child)
def named(r,name):return next((w for w in nodes(r['panel']) if w['name']==name),None)
def fixed(r):
    return {name:tuple(named(r,name)[k] for k in ('x','y','w','h')) for name in ('aiStationCluster','aiStationOrb','Calendar','StartMenuButton') if named(r,name)}
def anchored(r):
    panel=r['panel'];left=panel['x'];right=left+panel['w']
    return {name:(x-left if name=='StartMenuButton' else right-x-w,y,w,h) for name,(x,y,w,h) in fixed(r).items()}
def check(ok,message):
    assert ok,message
    print('PASS',message,flush=True)

def clear_active_window():
    # Test-only EWMH event on the private Xvfb server: a pinned placeholder
    # must not become active merely because both its ID and this value are 0.
    x=ctypes.CDLL('libX11.so.6');x.XOpenDisplay.argtypes=[ctypes.c_char_p];x.XOpenDisplay.restype=ctypes.c_void_p
    x.XDefaultRootWindow.argtypes=[ctypes.c_void_p];x.XDefaultRootWindow.restype=ctypes.c_ulong
    x.XInternAtom.argtypes=[ctypes.c_void_p,ctypes.c_char_p,ctypes.c_int];x.XInternAtom.restype=ctypes.c_ulong
    x.XChangeProperty.argtypes=[ctypes.c_void_p,ctypes.c_ulong,ctypes.c_ulong,ctypes.c_ulong,ctypes.c_int,ctypes.c_int,ctypes.c_void_p,ctypes.c_int]
    x.XCloseDisplay.argtypes=[ctypes.c_void_p]
    display=x.XOpenDisplay(None);assert display
    try:
        zero=ctypes.c_ulong(0)
        x.XChangeProperty(display,x.XDefaultRootWindow(display),x.XInternAtom(display,b'_NET_ACTIVE_WINDOW',0),x.XInternAtom(display,b'WINDOW',0),32,0,ctypes.byref(zero),1)
    finally:x.XCloseDisplay(display)

with tempfile.TemporaryDirectory(prefix='panel-dock-oem-') as directory:
    temp=pathlib.Path(directory);home=pathlib.Path.home()
    for name in ('config/ukui','cache','data','log'):(temp/name).mkdir(parents=True,exist_ok=True)
    if args.calendar_editor_only:
        calendar_db=temp/'config/.kylin_calendar_Schedule2.db';today=datetime.date.today();d=str(today)
        row=dict(id='1999999999001',start_day=str(today.day),start_month=str(today.month),start_hour='23',start_minute='00',end_hour='23',end_minute='30',end_day=str(today.day),end_month=str(today.month),descript='LQUI safe edit fixture',start_date=d,end_date=d,remind='不提醒',repeat='不重复',beginrepeat='无限重复',endrepeat='2099-12-31',beginDateTime=d+'T00:00:00',endDateTime=d+'T00:00:00',isAllDay=0,isLunar=0,allDayremind='不提醒')
        with sqlite3.connect(calendar_db) as db:
            db.execute('CREATE TABLE Schedule ('+','.join(k+' TEXT NOT NULL' for k in row)+')')
            db.execute('INSERT INTO Schedule VALUES ('+','.join('?' for _ in row)+')',list(row.values()))
    for name in ('panel.conf','panel-commission.ini','liquid-panel.ini'):
        src=home/'.config/ukui'/name
        if src.exists() and not args.settings_only:shutil.copy2(src,temp/'config/ukui'/name)
    config=configparser.ConfigParser();config.read(temp/'config/ukui/liquid-panel.ini')
    if not config.has_section('dock'):config.add_section('dock')
    config['dock']['adaptive']='true';config['dock']['clickFeedback']='true'
    if args.wechat_attention_only:
        from PyQt5.QtCore import QSettings
        pins=QSettings(str(temp/'config/ukui/panel.conf'),QSettings.IniFormat)
        apps=[('wechat','WeChat','微信','wechat'),('cn.lanxin','lanxin','蓝信','cn.lanxin'),
              ('com.alibabainc.dingtalk','DingTalk','钉钉','com.alibabainc.dingtalk'),
              ('google-chrome-arm64','Google Chrome','Google Chrome 浏览器','google-chrome'),('other','Other','其他','other')]
        pins.beginWriteArray('taskbar/apps',len(apps))
        for i,(app_id,name,local_name,wmclass) in enumerate(apps):
            desktop=temp/'data'/(app_id+'.desktop')
            desktop.write_text(f'[Desktop Entry]\nType=Application\nName={name}\nName[zh_CN]={local_name}\nStartupWMClass={wmclass}\nExec=/bin/true\nIcon=applications-utilities\n')
            pins.setArrayIndex(i);pins.setValue('desktop',str(desktop))
        pins.endArray();pins.sync()
        if 'appearance' not in config:config['appearance']={}
        config['appearance']['reducedMotion']='false'
    with (temp/'config/ukui/liquid-panel.ini').open('w') as f:config.write(f)
    safeBin=temp/'safe-bin';safeBin.mkdir()
    for program in ('systemctl','loginctl','ukui-session','ukui-screensaver-command','mate-session-save','pkexec','sudo','crontab'):
        stub=safeBin/program;stub.write_text('#!/bin/sh\nexit 1\n');stub.chmod(0o755)
    endpoint=temp/'probe.sock'
    env=dict(os.environ,XDG_CONFIG_HOME=str(home/'.config'),XDG_CACHE_HOME=str(home/'.cache'),XDG_DATA_HOME=str(temp/'data'),
             GSETTINGS_BACKEND='memory',LQUI_SETTINGS_LEGACY='1',QT_PLUGIN_PATH=str(BUILD/'test-plugins')+':'+str(BUILD/'plugins'),
             UKUI_PANEL_LAYOUT_PROBE_SOCKET=str(endpoint),UKUI_LIQUID_GLASS_NO_GL='1',PATH=str(safeBin)+':'+os.environ['PATH'],DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(temp/'no-system-bus'),PULSE_SERVER='unix:'+str(temp/'no-pulse'))
    bridge=BUILD/'liblqui-calendar-geometry-bridge.so'
    if bridge.exists() and os.environ.get('LQUI_CALENDAR_NO_BRIDGE')!='1':env['LD_PRELOAD']=str(bridge)+(':'+env['LD_PRELOAD'] if env.get('LD_PRELOAD') else '')
    if args.system_items:
        control_launcher=temp/'open-control';control_log=temp/'control-open.jsonl'
        control_launcher.write_text('#!/usr/bin/python3\nimport sys,json\nwith open('+repr(str(control_log))+',"a") as f:f.write(json.dumps(sys.argv[1:])+"\\n")\n');control_launcher.chmod(0o755)
        env['LQUI_CONTROL_CENTER_LAUNCHER']=str(control_launcher)
    fixture=subprocess.Popen(['/usr/bin/python3',str(ROOT/'tests/oem_appdb_fixture.py')],env=dict(os.environ,LAYOUT_APP_DATA=str(temp/'data')),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    wm_env=dict(os.environ,XDG_CONFIG_HOME=str(temp/'config'),XDG_CACHE_HOME=str(temp/'cache'),XDG_DATA_HOME=str(temp/'data'),GSETTINGS_BACKEND='memory')
    wm=subprocess.Popen(['/usr/bin/ukui-kwin_x11','--no-kactivities'],env=wm_env,stdout=open(args.output/'kwin.log','w'),stderr=subprocess.STDOUT)
    command=['bwrap','--die-with-parent','--ro-bind','/','/','--dev-bind','/dev','/dev','--proc','/proc','--bind','/tmp','/tmp',
             '--bind',str(temp/'config'),str(home/'.config'),'--bind',str(temp/'cache'),str(home/'.cache'),'--bind',str(temp/'log'),str(home/'.log'),
             '/usr/bin/ukui-panel','-style','layoutprobe']
    if args.wechat_attention_only:
        # Both clients belong to the same private session and user namespace.
        # The actual panel also sees the tray exporter's own /proc file links.
        wechat_exe=temp/'wechat'
        shutil.copy2('/usr/bin/python3',wechat_exe)
        runner=temp/'run-focus-test.py'
        runner.write_text("""import subprocess,sys
panel=subprocess.Popen(['/usr/bin/ukui-panel','-style','layoutprobe'])
fixture=subprocess.Popen(sys.argv[1:])
try:
    sys.exit(panel.wait())
finally:
    fixture.terminate()
    fixture.wait(timeout=4)
""")
        command[-3:]=['/usr/bin/python3',str(runner),str(wechat_exe),str(ROOT/'tests/system_items_fixture.py'),'--wechat-blink',str(temp)]
    process=subprocess.Popen(command,env=env,stdout=open(args.output/'stdout.log','w'),stderr=subprocess.STDOUT,start_new_session=True)
    observations=[]
    launcher=None;system_items=None;recorder=None
    def call(action='state',**kw):
        with socket.socket(socket.AF_UNIX) as s:
            s.settimeout(12);s.connect(str(endpoint));s.sendall((json.dumps(dict(action=action,**kw))+'\n').encode());r=json.loads(s.makefile('rb').readline())
        observations.append(dict(action=action,**r));check(r['ok'],action);return r
    def capture(name,path):
        target=temp/path;call('capture',name=name,path=str(target));shutil.copy2(target,args.output/path)
    try:
        for _ in range(100):
            if endpoint.exists():break
            assert process.poll() is None,'panel exited';time.sleep(.1)
        time.sleep(2)
        if args.wechat_attention_only:
            import dbus
            bus=dbus.SessionBus()
            def tray(item):
                return dbus.Interface(bus.get_object('org.kylin.TestSystemItems.'+item,'/StatusNotifierItem'),'org.kylin.TestBlink')
            def observe(seconds,target="wechat"):
                transitions=[]
                end=time.monotonic()+seconds
                while time.monotonic()<end:
                    state=call(wait=100)
                    buttons=[w for w in nodes(state['panel']) if w['class']=='UKUITaskButton' and w['visible']]
                    watched=next(w for w in buttons if w['name'].endswith('/'+target+'.desktop'))
                    assert all(not w['trayAttention'] for w in buttons if w!=watched)
                    lit=watched['trayAttention']
                    if not transitions or transitions[-1]!=lit:transitions.append(lit)
                return transitions
            if args.wechat_count_only:
                wx=tray('WeChat')
                first=[True,False,True,False,True,False,True];repeat=[False,True,False,True,False,True]
                wx.SetBadgeCount(4722)
                time.sleep(6)
                check(observe(1.2)==[False],'existing 4722 messages establish a baseline; old tray frames stay quiet')
                wx.WriteActivity('both');wx.SetBadgeCount(4722)
                check(observe(2.3)==[False],'muted store writes and a flat navigation count do not alert')
                wx.SetBadgeCount(4723)
                check(observe(4.5) in (first,[False]+first),'4722 to 4723 in an uninterrupted blink flashes three times and holds')
                wx.SetBadgeCount(4724)
                check(observe(4.5) in (repeat,[True]+repeat),'the next count increase re-flashes the held dot')
                wx.SetBadgeCount(4720);wx.WriteActivity('both')
                check(observe(2.0)==[True],'read/sync decreases and subsequent unchanged counts never re-flash')
                wx.Animate(False);time.sleep(2.8);wx.SetBadgeCount(4721)
                check(observe(3.2)==[True],'count growth alone without a native tray alert never re-flashes')
                focus=subprocess.Popen(['/usr/bin/python3',str(ROOT/'tests/oem_pin_app.py'),'--identity','wechat','--wm-class','wechat',
                                        '--record',str(temp/'badge-focus.jsonl')],env=env)
                try:
                    wid=subprocess.check_output(['xdotool','search','--sync','--onlyvisible','--name','^Liquid pin fixture: wechat$'],env=env,text=True,timeout=6).splitlines()[0]
                    subprocess.run(['xdotool','windowactivate','--sync',wid],env=env,check=True,timeout=5)
                    check(observe(.8)[-1] is False,'focusing WeChat acknowledges the existing badge')
                    wx.Animate(True);wx.SetBadgeCount(4725)
                    check(observe(1.8)==[False],'a focused chat silently absorbs navigation-count changes')
                    subprocess.run(['xdotool','windowminimize',wid],env=env,check=True,timeout=5)
                    wx.SetBadgeCount(4726)
                    check(observe(4.8) in (first,[False]+first),'the first increase immediately after minimizing is not discarded')
                finally:
                    focus.terminate();focus.wait(timeout=4)
                call('shutdown',wait=0);check(process.wait(timeout=8)==0,'navigation-count fixture exits cleanly')
                raise SystemExit(0)
            def check_native_surface(app_id,label,wmclass):
                # Capture the screen backing store, including any native QSS
                # background pass which a direct QStyle render would omit.
                from PIL import ImageGrab
                import numpy as np
                call('away',wait=150)
                state=call(wait=0)
                button=next(w for w in nodes(state['panel']) if w['class']=='UKUITaskButton'
                            and w['visible'] and w['name'].endswith('/'+app_id+'.desktop'))
                host=state['panel'];geometry=host['nativeGeometry'];scale=geometry['dpr']
                left=geometry['serverX']+round((button['x']-host['x'])*scale)
                top=geometry['serverY']+round((button['y']-host['y'])*scale)
                width=round(button['w']*scale);height=round(button['h']*scale)
                def pixels():return np.asarray(ImageGrab.grab((left,top,left+width,top+height)).convert('RGB')).astype(int)
                call('taskUrgencyStyle',name=button['name'],wait=100)
                calm=pixels()
                call('taskUrgency',name=button['name'],value=True,wait=50)
                phases=[]
                end=time.monotonic()+3.4
                while time.monotonic()<end:
                    current=pixels()
                    r,g,b=current.transpose(2,0,1)
                    ys,xs=np.where((np.abs(current-calm).max(axis=2)>25)&(r>100)&(g-b>30)&(r-b>65))
                    lit=len(xs)>7
                    if len(xs):assert xs.min()>width*.55 and ys.max()<height*.48,(app_id,len(xs))
                    if not phases or phases[-1]!=lit:phases.append(lit)
                    time.sleep(.065)
                check(phases==[True,False,True,False,True,False,True],app_id+' shows only a flashing and held corner dot under a native urgency stylesheet')
                call('taskUrgency',name=button['name'],value=False,wait=60)
                focus=subprocess.Popen(['xmessage','-name',wmclass,'-title','Notification focus fixture','Focus fixture'],env=env)
                try:
                    wid=subprocess.check_output(['xdotool','search','--sync','--onlyvisible','--name','^Notification focus fixture$'],env=env,text=True,timeout=5).splitlines()[0]
                    subprocess.run(['xdotool','windowactivate','--sync',wid],env=env,check=True,timeout=5)
                    def marked():
                        state=call(wait=150)
                        return {w['name'].rsplit('/',1)[-1] for w in nodes(state['panel'])
                                if w['class']=='UKUITaskButton' and w['visible'] and w['trayAttention']}
                    sidebar.EmitForApp(label)
                    check(not marked(),app_id+' clears and suppresses alerts while focused')
                    subprocess.run(['xdotool','windowminimize',wid],env=env,check=True,timeout=5)
                    time.sleep(.3);sidebar.EmitForApp(label)
                    check(marked()=={app_id+'.desktop'},label+' notification matches only its own background launcher')
                    subprocess.run(['xdotool','windowactivate','--sync',wid],env=env,check=True,timeout=5)
                    check(not marked(),app_id+' acknowledges its own standard notification')
                finally:
                    focus.terminate();focus.wait(timeout=4)
            sidebar=dbus.Interface(bus.get_object('org.ukui.Sidebar','/org/ukui/Sidebar/notification'),'org.kylin.TestNotifications')
            for app_id,_,local_name,wmclass in apps[:4]:
                check_native_surface(app_id,local_name,wmclass)
            # Two origins can request attention at once. Acknowledging one
            # must leave the other visible.
            tray('Other').SetStatus('NeedsAttention')
            sidebar.EmitForApp('蓝信')
            time.sleep(3.2)
            def marked_apps():
                return {w['name'].rsplit('/',1)[-1] for w in nodes(call(wait=120)['panel'])
                        if w['class']=='UKUITaskButton' and w['visible'] and w['trayAttention']}
            check(marked_apps()=={'other.desktop','cn.lanxin.desktop'},'tray NeedsAttention and a desktop notification hold independently')
            for identity,remaining in [('cn.lanxin',{'other.desktop'}),('other',set())]:
                child=subprocess.Popen(['xmessage','-name',identity,'-title','Badge acknowledgement fixture','Focus'],env=env)
                try:
                    wid=subprocess.check_output(['xdotool','search','--sync','--onlyvisible','--name','^Badge acknowledgement fixture$'],env=env,text=True,timeout=6).splitlines()[0]
                    subprocess.run(['xdotool','windowactivate','--sync',wid],env=env,check=True,timeout=5)
                    check(marked_apps()==remaining,'acknowledging '+identity+' preserves other badges')
                finally:
                    child.terminate();child.wait(timeout=4)
            tray('Other').SetStatus('Active')
            first=[True,False,True,False,True,False,True]
            repeat=[False,True,False,True,False,True]
            time.sleep(2)
            wx=tray('WeChat')
            tray('Other').Animate(True)
            check(observe(2.1)==[False],'old unread frames establish a quiet baseline')
            wx.WriteActivity('session');wx.WriteActivity('checkpoint')
            check(observe(3.3)==[False],'session changes and checkpoints alone do not indicate incoming messages')
            wx.WriteActivity('both')
            check(observe(3.4)==[False],'muted arrivals with old unread frames and paired commits stay quiet')
            lx=tray('Lanxin')
            lx.SetBlank(False);lx.SetBlank(False)
            check(observe(.7,'cn.lanxin')==[False],'a normal Lanxin icon refresh is silent')
            lx.Animate(True)
            states=observe(4.7,'cn.lanxin')
            check(states in (first,[False]+first),'real Lanxin protocol with numeric Id and Active status flashes and holds')
            check(observe(2,'cn.lanxin')==[True],'continuous Lanxin tray frames do not re-flash')
            lx.Animate(False);time.sleep(2.1);lx.Animate(True)
            states=observe(4.6,'cn.lanxin')
            check(states in (repeat,[True]+repeat),'a later Lanxin blink burst re-flashes the held badge')
            child=subprocess.Popen(['xmessage','-name','cn.lanxin','-title','Lanxin acknowledgement','Focus'],env=env)
            try:
                lid=subprocess.check_output(['xdotool','search','--sync','--onlyvisible','--name','^Lanxin acknowledgement$'],env=env,text=True,timeout=5).splitlines()[0]
                subprocess.run(['xdotool','windowactivate','--sync',lid],env=env,check=True,timeout=5)
                check(observe(.6,'cn.lanxin')==[False],'focusing Lanxin clears its badge')
                lx.Animate(False)
            finally:
                child.terminate();child.wait(timeout=4)
            wx.Animate(False);time.sleep(2.6);wx.Animate(True)
            states=observe(4.6)
            check(states in (first,[False]+first),'a new WeChat native alert burst flashes then holds')
            wx.WriteActivity('both')
            check(observe(3.4)==[True],'a muted arrival cannot retrigger a held WeChat dot')
            sidebar.EmitForApp('微信')
            check(observe(3.6)==repeat,'a discrete WeChat notification retriggers during the ongoing native blink')
            # Each test client needs its own WM_CLASS before mapping. Two
            # xmessage instances otherwise share one OEM task group.
            def focus_client(identity):
                return subprocess.Popen(['/usr/bin/python3',str(ROOT/'tests/oem_pin_app.py'),'--identity',identity,'--wm-class',identity,
                                         '--record',str(temp/(identity+'-focus.jsonl'))],env=env)
            focus=focus_client('wechat')
            other=None
            try:
                def activate(title):
                    wid=subprocess.check_output(['xdotool','search','--sync','--onlyvisible','--name','^'+title+'$'],env=env,text=True,timeout=6).splitlines()[0]
                    subprocess.run(['xdotool','windowactivate','--sync',wid],env=env,check=True,timeout=5)
                    return wid
                wid=activate('Liquid pin fixture: wechat')
                check(observe(.8)==[False],'switching to WeChat acknowledges the held badge')
                wx.Animate(False)
                wx.WriteActivity('both');sidebar.EmitForApp('微信')
                check(observe(3.3)==[False],'foreground storage and desktop notifications remain silent')
                other=focus_client('other')
                activate('Liquid pin fixture: other')
                wx.Animate(True)
                check(observe(1.3)==[False],'leaving the window does not replay read activity')
                subprocess.run(['wmctrl','-ir',wid,'-b','add,above'],env=env,check=True)
                time.sleep(.3)
                sidebar.EmitForApp('微信')
                check(observe(.9)==[False],'a visibly topmost pinned WeChat stays quiet with another window focused')
                subprocess.run(['wmctrl','-ir',wid,'-b','remove,above'],env=env,check=True)
                activate('Liquid pin fixture: other')
                sidebar.EmitForApp('微信')
                check(observe(3.5)==first,'switching to another window re-arms the next message')
                activate('Liquid pin fixture: wechat')
                check(observe(.5)==[False],'returning to the chat clears the new badge')
                subprocess.run(['xdotool','windowminimize',wid],env=env,check=True,timeout=5)
                time.sleep(.3)
                wx.WriteActivity('both')
                check(observe(2.5)==[False],'a minimized WeChat ignores muted storage activity')
                sidebar.EmitForApp('微信')
                check(observe(3.5)==first,'a minimized WeChat re-arms on a new qualified notification')
                for _ in range(2):
                    subprocess.run(['wmctrl','-ir',wid,'-b','add,demands_attention'],env=env,check=True)
                    check(observe(3.6)==repeat,'explicit X11 attention re-flashes even when the urgency bit remains set')
            finally:
                focus.terminate();focus.wait(timeout=4)
                if other:other.terminate();other.wait(timeout=4)
            call('settings',wait=150)
            call('check',name='liquidPanelReducedMotion',value=True,wait=150)
            sidebar.EmitForApp('WeChat')
            check(observe(3.4)==[True],'reduced motion retains a steady badge')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'attention fixture exits cleanly')
            raise SystemExit(0)
        if args.settings_only:
            from gi.repository import Gio,GLib
            bus=Gio.bus_get_sync(Gio.BusType.SESSION,None)
            service='org.ukui.AiStationPanel';path='/org/kylin/Lqui/Settings';interface='org.kylin.Lqui.SettingsModule'
            def settings_call(method,*args):
                reply=bus.call_sync(service,path,interface,method,GLib.Variant('('+('s'*len(args))+')',args) if args else None,None,Gio.DBusCallFlags.NO_AUTO_START,4000,None).unpack()[0]
                return json.loads(reply)
            catalog=settings_call('Catalog');check(catalog.get('ok'),'native Panel settings catalog is available')
            checked=0;pages=[]
            for page in catalog['pages']:
                data=settings_call('Page',page['id']);check(data.get('ok') and data.get('fields'),'native Panel exports '+page['id'])
                pages.append(page['id'])
                for original in data['fields']:
                    current=settings_call('Page',page['id']);field=next((f for f in current['fields'] if f['id']==original['id']),None)
                    if not field or not field.get('enabled',True) or field.get('readOnly') or field.get('secret') or field['kind'] not in ('boolean','number','text','choice'):continue
                    if field['kind']=='choice' and (field.get('value',-1)<0 or field.get('optionsEnabled') and not field['optionsEnabled'][field['value']]):continue
                    result=settings_call('Set',page['id'],field['id'],json.dumps({'value':field['value']}));check(result.get('ok'),'native scalar no-op uses its current runtime ID');checked+=1
            source=ROOT.parent/'kylin-lqui-settings';sys.path.insert(0,str(source))
            os.environ.update(XDG_CONFIG_HOME=str(temp/'config'),XDG_CACHE_HOME=str(temp/'cache'),XDG_DATA_HOME=str(temp/'data'),GSETTINGS_BACKEND='memory',DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(temp/'no-system-bus'))
            from PyQt5 import QtCore,QtWidgets,QtTest
            QtCore.QCoreApplication.setAttribute(QtCore.Qt.AA_EnableHighDpiScaling);app=QtWidgets.QApplication([])
            from main import SettingsWindow
            window=SettingsWindow();window.poll.stop();views=0
            try:
                for page in pages:
                    window.open_page('panel:'+page);end=time.monotonic()+8
                    while window.busy and time.monotonic()<end:QtTest.QTest.qWait(20)
                    check(not window.busy and bool(window.fields),'new compact client renders native Panel '+page)
                    for width,height in ((1040,740),(720,480)):
                        window.resize(width,height);QtTest.QTest.qWait(60);canvas=window.scroll.widget();check(canvas.width()<=window.scroll.viewport().width(),'Panel form fits viewport')
                        for entry in window.fields.values():
                            control=entry['control']
                            if control.isVisible():check(control.mapTo(canvas,QtCore.QPoint(control.width(),0)).x()<=canvas.width()+2,'Panel control stays inside content')
                        views+=1
            finally:window.close();window.deleteLater();QtTest.QTest.qWait(30)
            (args.output/'settings-protocol.json').write_text(json.dumps({'verified':True,'pages':pages,'scalarNoOpRoundTrips':checked,'renderedViews':views,'widths':[1040,720],'privateDisplayAndBus':True,'configurationBindMounted':True},indent=2)+'\n')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'settings-only native host exits cleanly')
            raise SystemExit(0)
        if args.system_items:
            system_items=subprocess.Popen(['/usr/bin/python3',str(ROOT/'tests/system_items_fixture.py')],env=env);time.sleep(2)
        if args.cohesive:
            call('settings',wait=150);call('settingsTab',index=0,wait=50);call('click',name='liquidMaterialPreset_liquid',wait=200);call('settingsTab',index=1,wait=50);call('layout',enabled=True,percent=61,wait=250)
            from PIL import Image
            theme_pixels={};theme_geometry=None
            for index,key in enumerate(('color','glass','mist')):
                state=call('select',name='liquidIconTheme',index=index,wait=200)
                if theme_geometry is None:theme_geometry=fixed(state)
                check(fixed(state)==theme_geometry,'icon theme '+key+' preserves date group and orb geometry')
                for name in ('StartMenuButton','aiStationOrb'):
                    filename=key+'-'+name+'.png';capture(name,filename)
                    theme_pixels[(key,name)]=Image.open(args.output/filename).tobytes()
                capture('BackgroundWidget','theme-'+key+'.png')
            for name in ('StartMenuButton','aiStationOrb'):
                check(len({theme_pixels[(key,name)] for key in ('color','glass','mist')})==3,'all three themes update '+name+' artwork')
            call('select',name='liquidIconTheme',index=0,wait=100);call('closeSettings',wait=300)
        initial=call();
        if args.calendar_editor_only:
            def rows():
                with sqlite3.connect(calendar_db) as db:return db.execute('SELECT id,descript FROM Schedule ORDER BY id').fetchall()
            before=rows()
            def open_editor(action):
                call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=600);call('nameScheduleItem',wait=0)
                result=call(action,name='regressionScheduleItem',wait=600)
                editors=[w for w in result['windows'] if w['class']=='CSchceduleDlg' and w['visible']]
                (args.output/('editor-'+action+'.json')).write_text(json.dumps(result,ensure_ascii=False,indent=2))
                check(len(editors)==1,'exactly one native edit dialog opens via '+action)
                check(editors[0]['scheduleEditId']=='1999999999001','editor is bound to the original schedule id')
                check(any(w.get('editText')=='LQUI safe edit fixture' for w in nodes(editors[0])),'native editor loads the existing description')
                check(rows()==before,'opening editor does not modify the calendar database')
                return result
            open_editor('doubleClick')
            repeated=call('doubleClick',name='regressionScheduleItem',wait=200)
            check(sum(w['class']=='CSchceduleDlg' for w in repeated['windows'])==1,'repeated double click reuses the editor')
            call('scheduleEditor',cancel=True,wait=350);check(rows()==before,'cancel preserves the original event')
            open_editor('scheduleContextEdit');call('scheduleEditor',text='LQUI edited fixture',save=True,wait=600)
            check(rows()==[('1999999999001','LQUI edited fixture')],'save updates the same event without inserting a duplicate')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'native editor regression exits without crashing');raise SystemExit(0)
        if args.calendar_regression_only:
            check(not initial.get('calendarPreloadInherited',True),'calendar bridge is not inherited by launched applications')
            dimensions=re.search(r'dimensions:\s+(\d+x\d+)',subprocess.check_output(['xdpyinfo'],text=True)).group(1)
            recorder=subprocess.Popen(['ffmpeg','-v','error','-y','-f','x11grab','-video_size',dimensions,'-framerate','30','-i',os.environ['DISPLAY'],'-c:v','libx264','-preset','ultrafast','-crf','28',str(args.output/'calendar-replay.mp4')],stdout=subprocess.DEVNULL,stderr=open(args.output/'recording.log','w'))
            opened=call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=500)
            background=named(opened,'BackgroundWidget');right=background['x']+background['w']
            def calendar_of(state):return next(w for w in state['windows'] if w['class']=='LunarCalendarWidget')
            def verify_calendar(state,settled=True):
                cal=calendar_of(state);native=cal['nativeGeometry']
                check(abs(native['serverX']/native['dpr']+native['w']-right)<=2,'actual X11 window remains aligned with the Dock')
                if settled:
                    check(abs(native['x']+native['w']-right)<=2,'native QWindow remains aligned with the Dock')
                    check(abs(native['serverX']/native['dpr']-native['x'])<=2,'X11 server position agrees with the Qt window')
                    check(abs(cal['x']-native['x'])<=2 and abs(cal['y']-native['y'])<=2,'QWidget and QWindow coordinates remain consistent')
                    check(abs(native['y']+native['h']-(background['y']-8))<=2,'calendar bottom stays above the Dock when its height changes')
            verify_calendar(opened)
            call('calendarBridgePassThrough',wait=20)
            call('hover',name='kylin-calendar-plugin_DayLabel_item_widget_16',wait=30)
            shifted=call('nativeCalendarPosition',wait=40)
            call('captureScreen',path=str(temp/'native-position.png'),wait=0);shutil.copy2(temp/'native-position.png',args.output/'native-position.png')
            (args.output/'native-position.json').write_text(json.dumps(shifted,ensure_ascii=False,indent=2));verify_calendar(shifted);verify_calendar(call(wait=160))
            check(shifted.get('calendarGeometryRedirects',0)>0,'SDK geometry request was corrected before forwarding')
            for cycle in range(3):
                for index in (16,17,18,19,20,14):
                    name='kylin-calendar-plugin_DayLabel_item_widget_'+str(index)
                    call('hover',name=name,wait=20);changed=call('click',name=name,wait=40);verify_calendar(changed)
                    changed=call(wait=120);verify_calendar(changed)
                call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=180)
                opened=call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=350);verify_calendar(opened)
            for value in (True,False,True,False):
                changed=call('check',name='kylin-calendar-plugin_QCheckBox_chk_yijichoose',value=value,wait=180);verify_calendar(changed)
            call('captureScreen',path=str(temp/'calendar-final.png'),wait=0);shutil.copy2(temp/'calendar-final.png',args.output/'calendar-final.png')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'calendar interaction replay exits cleanly');raise SystemExit(0)
        if args.indicators_only:
            subprocess.run(['gdbus','call','--session','--dest','com.ukui.search.appdb.service','--object-path','/org/ukui/search/appDataBase/dbManager','--method','org.ukui.search.appDBManager.SetGrouped','true'],check=True,stdout=subprocess.DEVNULL)
            grouped=call('applications',count=3,grouped=True,wait=1300)
            check(any(w.get('dockWindows')==3 for w in nodes(grouped['panel']) if w['class']=='UKUITaskButton' and w['visible']),'real grouped windows are counted without the launcher placeholder')
            for index in (0,1,2):
                active=call('activateApplication',index=index,wait=250)
                check(sum(bool(w.get('dockGroupActive')) for w in nodes(active['panel']) if w['class']=='UKUITaskButton' and w['visible'])==1,'exactly one real active group is highlighted')
            clear_active_window();unfocused=call(wait=250)
            check(not any(w.get('dockGroupActive') for w in nodes(unfocused['panel']) if w['class']=='UKUITaskButton' and w['visible']),'zero active window leaves every marker inactive')
            check(any(w.get('dockWindows')==3 for w in nodes(unfocused['panel']) if w['class']=='UKUITaskButton' and w['visible']),'background windows retain their running count')
            closed=call('applications',count=0,wait=700)
            check(not any(w.get('dockWindows') or w.get('dockGroupActive') for w in nodes(closed['panel']) if w['class']=='UKUITaskButton' and w['visible']),'closed applications and pinned launchers have no marker')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'indicator fixture shuts down cleanly')
            raise SystemExit(0)
        if args.system_items or args.blank_menu_only:
            snapshot=fixed(initial)
            before_rapid=call(wait=500)
            rapid=call('rapidBlank',wait=1400)
            check(rapid['dock']['materialFallbacks']==before_rapid['dock']['materialFallbacks'],'rapid native blank-area clicks never replace finished glass with a placeholder')
            check(rapid['dock']['materialBuilds']<=before_rapid['dock']['materialBuilds']+1,'transient OEM press geometry is coalesced before material preparation')
            check(fixed(rapid)==snapshot,'rapid blank clicks preserve the fixed Dock geometry')
            anchors=dict(snapshot)
            for name in (rapid['panel']['name'],'StatusNotifier','ukui-panel_plugin_QFrame_statusnotifier','ukui-panel_plugin_QFrame_calendar'):
                w=named(rapid,name)
                if w:anchors[name]=tuple(w[k] for k in ('x','y','w','h'))
            call('traceDock',value=True,wait=0)
            for _ in range(2):
                opened=call('blankMenu',wait=350)
                check(opened['panelMenuVisible'],'right-clicking the empty Dock opens the native panel menu')
                subprocess.run(['xdotool','key','Escape'],check=True)
                closed=call(wait=300)
                check(not closed['panelMenuVisible'],'Escape closes the native menu')
            failures=[e for e in closed['dockMotion'] if e['name'] in anchors
                      and tuple(e[k] for k in ('x','y','w','h'))!=anchors[e['name']]]
            check(fixed(closed)==snapshot and not failures,'right-side widgets stay in place throughout menu open and close')
            call('traceDock',value=False,wait=0)
            if args.blank_menu_only:
                call('shutdown',wait=0);check(process.wait(timeout=8)==0,'blank-menu fixture exits cleanly')
                raise SystemExit(0)
        if args.system_items:
            core=[w for w in nodes(initial['panel']) if w.get('accessibleName') in ['ukui-panel_sni_QToolButton_'+name for name in ('kylin-nm','ukui-volume-control-applet-qt','ukui-power-manager-tray','ukui-sidebar','ukui-bluetooth')]]
            check(len(core)==5 and all(w['w']==25 for w in core if w['visible']),'all five system controls exist and visible entries remain compact')
            compact_width=named(initial,'StatusNotifier')['w']
            capsule=named(initial,'liquidSystemCapsule');cluster=named(initial,'aiStationCluster');orb=named(initial,'aiStationOrb')
            check(capsule['w']>compact_width+100 and capsule['x']+capsule['w']==orb['x']-7,'one capsule encloses tray, temperature, network and calendar, ending before the orb')
            capture('BackgroundWidget','unified-status.png')
            samples=[call(wait=250) for _ in range(4)];(args.output/'control-samples.json').write_text(json.dumps(samples,ensure_ascii=False))
            check(samples[-1]['controlSyncs']-samples[0]['controlSyncs']<=4,'idle control group has no relayout or repaint loop')
            for target,page in [('ukui-panel_sni_QToolButton_kylin-nm','wifi'),('ukui-panel_sni_QToolButton_ukui-volume-control-applet-qt','sound'),('ukui-panel_sni_QToolButton_ukui-power-manager-tray','power'),('ukui-panel_sni_QToolButton_ukui-sidebar','notifications'),('ukui-panel_sni_QToolButton_ukui-bluetooth','bluetooth')]:
                in_overflow=not next(w for w in nodes(initial['panel']) if w.get('accessibleName')==target)['visible']
                if in_overflow:call('click',name='StatusNotifier_arrowBtn',wait=400)
                clicked=call('click',name=target,wait=350)
                records=[json.loads(line) for line in control_log.read_text().splitlines()]
                check(records[-1][1]==page,'native '+page+' entry opens the correct control page')
                if in_overflow:check(not any(w['name']=='liquidTrayOverflow' and w['visible'] for w in clicked['windows']),'overflow closes before the control center samples its glass')
            if not next(w for w in core if w['accessibleName'].endswith('_ukui-bluetooth'))['visible']:
                call('click',name='StatusNotifier_arrowBtn',wait=300)
                before_count=len(control_log.read_text().splitlines())
                call('click',name='ukui-panel_sni_QToolButton_ukui-bluetooth',wait=0)
                call('click',name='ukui-panel_sni_QToolButton_ukui-volume-control-applet-qt',wait=350)
                records=[json.loads(line) for line in control_log.read_text().splitlines()][before_count:]
                check([r[1] for r in records]==['sound'],'a newer tray click cancels deferred overflow activation')
            before_double=len(control_log.read_text().splitlines())
            call('doubleClick',name='ukui-panel_sni_QToolButton_ukui-volume-control-applet-qt',wait=350)
            records=[json.loads(line) for line in control_log.read_text().splitlines()]
            check(len(records)==before_double+1 and records[-1][1]=='sound','double-click press also routes exactly once through the shared control center')
            native=call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=350)
            calendar=next(w for w in native['windows'] if w['class']=='LunarCalendarWidget')
            background=named(native,'BackgroundWidget')
            check(calendar['x']+calendar['w']==background['x']+background['w'],'full native calendar aligns with Dock right edge')
            visible_motion=[e for e in native.get('calendarEvents',[]) if e['opacity']>.05]
            check(all(abs(e['x']-calendar['x'])<=2 and abs(e['y']-calendar['y'])<=2 for e in visible_motion),'calendar fades in at its final position without visible geometry animation')
            (args.output/'calendar-motion.json').write_text(json.dumps(visible_motion,indent=2))
            # OEM font/style polish can resize the calendar once after mapping
            # at fractional DPI (also present in the unmodified host). Let that
            # initial work finish before measuring persistent geometry motion.
            call(wait=2500)
            calendar_positions=[]
            for _ in range(12):
                state=call(wait=100);cal=next(w for w in state['windows'] if w['class']=='LunarCalendarWidget');calendar_positions.append(tuple(cal[k] for k in ('x','y','w','h')))
            check(len(set(calendar_positions))==1,'native calendar remains stationary across twelve layout samples')
            for _ in range(4):
                shifted=call('repositionCalendar',wait=150);cal=next(w for w in shifted['windows'] if w['class']=='LunarCalendarWidget')
                check(abs(cal['x']+cal['w']-background['x']-background['w'])<=2,'late native screen-right placement is corrected back to the Dock')
            for button in ('kylin-calendar-plugin_KBorderlessButton_btnNextYear','kylin-calendar-plugin_KBorderlessButton_btnPrevYear','btn_btnToday'):
                changed=call('click',name=button,wait=250);cal=next(w for w in changed['windows'] if w['class']=='LunarCalendarWidget')
                check(abs(cal['x']+cal['w']-background['x']-background['w'])<=2,'calendar navigation retains the Dock anchor: '+button)
            call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=150)
            popup=call('click',name='StatusNotifier_arrowBtn',wait=650)
            overflow=next(w for w in popup['windows'] if w['name']=='liquidTrayOverflow')
            scrolls=[w for w in nodes(overflow) if w['class']=='QScrollArea']
            check(bool(scrolls) and all(w['scroll']['verticalMaximum']==0 and not w['scroll']['verticalVisible'] for w in scrolls),'ordinary hidden tray has no cropped row or scrollbar')
            target=next(w for w in nodes(overflow) if w['class']=='StatusNotifierButton' and 'hidden-fixture-' in w.get('accessibleName',''))
            hover=call('hover',name=target['accessibleName'],wait=1200)
            tips=[w for w in hover['windows'] if w['class']=='CustomToolTip' and w['visible']]
            (args.output/'tray-tooltip.json').write_text(json.dumps(hover,ensure_ascii=False,indent=2))
            check(bool(tips),'native overflow icon shows its application tooltip')
            check(any('hidden-fixture-' in w.get('labelText','') for tip in tips for w in nodes(tip)),'native tooltip retains the actual application name')
            check(any(w['name']=='liquidTrayOverflow' and w['visible'] for w in hover['windows']),'tooltip does not dismiss the overflow')
            gone=call('away',wait=400)
            check(not any(w['class']=='CustomToolTip' and w['visible'] for w in gone['windows']),'native tooltip disappears after leaving the icon')
            capture('liquidTrayOverflow','hidden-tray.png');call('click',name='StatusNotifier_arrowBtn',wait=400)
            def history_call(method):
                output=subprocess.check_output(['gdbus','call','--session','--dest','org.ukui.AiStationPanel','--object-path','/org/kylin/Lqui/Notifications','--method','org.kylin.Lqui.Notifications.'+method],text=True)
                return ast.literal_eval(output)[0] if method=='List' else output
            for text in ('first','updated'):
                subprocess.run(['gdbus','call','--session','--dest','org.ukui.Sidebar','--object-path','/org/ukui/Sidebar/notification','--method','org.ukui.Sidebar.notification.EmitFixture',text],check=True,stdout=subprocess.DEVNULL);time.sleep(.3)
            history=json.loads(history_call('List'));check(len(history)==1 and history[0]['body']=='updated','native notification signal is retained and replacement does not duplicate it')
            cache=temp/'data/kylin-lqui/notifications.json';check(cache.exists() and not cache.stat().st_mode & 0o077,'notification history has private permissions')
            history_call('Clear');check(not json.loads(history_call('List')),'clear removes captured notification history')
            disabled=call('systemControls',value=False,wait=700)
            check(named(disabled,'StatusNotifier')['w']>compact_width,'opt-out restores original tray width')
            check(named(disabled,'liquidSystemCapsule') is None,'opt-out removes the new capsule')
            restored=call('systemControls',value=True,wait=700)
            check(named(restored,'StatusNotifier')['w']==compact_width,'re-enabling compact controls recovers the same width')
            check(fixed(restored)==snapshot,'system controls preserve date ring and both orb positions')
            initial=restored
            if args.system_items_only:raise SystemExit(0)
        if args.calendar_native:
            call('systemControls',value=False,wait=300);native=call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=500)
            (args.output/'calendar-native.json').write_text(json.dumps(native,ensure_ascii=False,indent=2))
            for window in native['windows']:
                print('calendar window',window['class'],window['name'],window['title'],flush=True)
                if window['name']:capture(window['name'],'calendar-'+window['class']+'.png')
            call('click',name='kylin-calendar-plugin_CalendarButtonText_calendar_button',wait=300)
        print('Dock state:',initial.get('dock'),flush=True)
        (args.output/'initial.json').write_text(json.dumps(initial,ensure_ascii=False,indent=2))
        capture('BackgroundWidget','rest.png')
        call('hover',name='StartMenuButton',wait=500);capture('BackgroundWidget','start-hover.png');call('away',wait=500)
        if not args.inspect:
            check(initial['dock']['icon']>0 and initial['dock']['count']>0,'native taskbar uses adaptive layout')
            pages=named(initial,'TaskBar_KButtonBox');check(pages and pages['w']==0 and pages['offscreen'] and not pages['enabled'],'paired page arrows have no footprint, painting or input')
            snapshot=fixed(initial)
            def task_order(state):return [w['name'] for w in sorted(nodes(state['panel']),key=lambda w:w['x']) if w['class']=='UKUITaskButton' and w['visible']]
            order=task_order(initial)
            check(len(order)>=2,'two native task buttons available for drag regression')
            dragged=call('dragTask',name=order[0],target=order[1],wait=1200)
            check(task_order(dragged)!=order,'real pointer drag reorders native pinned tasks')
            call('shutdown',wait=0);check(process.wait(timeout=8)==0,'panel stops after saving reordered tasks')
            if endpoint.exists():endpoint.unlink()
            process=subprocess.Popen(command,env=env,stdout=open(args.output/'reorder-restart.log','w'),stderr=subprocess.STDOUT,start_new_session=True)
            for _ in range(100):
                if endpoint.exists():break
                assert process.poll() is None;time.sleep(.1)
            restarted=call(wait=1500)
            check(task_order(restarted)==task_order(dragged),'pinned order survives a native panel restart')
            call('dragTask',name=order[0],target=order[1],wait=1200)
            initial=call()
            call('settings',wait=250)
            for tab in (1,2,0,2,1):
                call('settingsTab',index=tab,wait=60)
                capture('liquidPanelAppearanceDialog','settings-tab-%s.png'%tab)
            call('closeSettings',wait=250)
            settled=call();
            expectedPositions={w['name']:(w['x'],w['w']) for w in nodes(settled['panel']) if w['class']=='UKUITaskButton'}
            for _ in range(20):
                transient=call('taskbarRealignFrame',wait=35)
                positions={w['name']:(w['x'],w['width']) for w in transient['immediateDock']}
                check(positions==expectedPositions,'native cell reset is repaired before an intermediate frame is drawn')
                check(fixed(transient)==snapshot,'native realign keeps status ring and orb geometry')
            settled=call();baselineBatches=settled['dock']['batches']
            targets=[w for w in nodes(settled['panel']) if w['class']=='UKUITaskButton' and w['visible'] and w['dockIconSize']>0]
            for target in targets[:8]+list(reversed(targets[:8])):
                moved=call('hover',name=target['name'],wait=45)
                check(fixed(moved)==snapshot,'rapid hover preserves fixed accessories')
            rested=call('away',wait=750)
            check(rested['dock']['batches']<=baselineBatches+1,'rapid hover does not repeatedly reset Dock layout')
            check(not rested['dock']['running'],'Dock settles after pointer leaves')

            buttons=[w for w in nodes(initial['panel']) if w['class']=='UKUITaskButton' and w['visible'] and w['dockIconSize']>0]
            middle=buttons[len(buttons)//2]
            hovered=call('hover',name=middle['name'],wait=350)
            check(all(abs(w['dockScale']-1)<.0001 for w in nodes(hovered['panel']) if w['class']=='UKUITaskButton'),'hover leaves every icon at its resting size')
            check(fixed(hovered)==snapshot,'hover preserves metrics/date ring and both orbs')
            capture('BackgroundWidget','hover.png')
            frames=hovered['dock']['frames']
            for target in buttons[:8]:
                moved=call('hover',name=target['name'],wait=25)
                check(moved['dock']['frames']==frames,'moving across icons starts no emphasis timer')
            # Create our own windows. Their app database fixture resolves only
            # to /bin/true, so click tests never launch a real user application.
            old_names={w['name'] for w in buttons}
            with_apps=call('applications',count=3,wait=1300)
            fake=[w for w in nodes(with_apps['panel']) if w['class']=='UKUITaskButton' and w['name'] not in old_names and w.get('dockIconSize',0)>0]
            check(bool(fake),'test windows provide a safe click target')
            target=fake[len(fake)//2]
            pressed=call('press',name=target['name'],wait=260)
            current=named(pressed,target['name'])
            others=[w for w in nodes(pressed['panel']) if w['class']=='UKUITaskButton' and w['name']!=target['name']]
            check(current['dockScale']<.94,'pressed icon has a distinct compression')
            check(all(w['dockScale']>.97 for w in others),'neighbour feedback stays much lighter than the pressed icon')
            capture('BackgroundWidget','pressed.png')
            trace=[call('release',name=target['name'],wait=65)]
            for _ in range(8):trace.append(call(wait=20))
            peak=max(r['dock']['frames'] for r in trace)
            check(peak>pressed['dock']['frames'],'release runs a short feedback animation')
            check(all(fixed(r)==fixed(with_apps) for r in trace),'click feedback does not move the fixed status group or orbs')
            settled=call('away',wait=900);idle=call(wait=400)
            check(settled['dock']['frames']==idle['dock']['frames'] and not idle['dock']['running'],'click feedback settles and stops its timer')
            check(all(abs(w['dockScale']-1)<.0001 for w in nodes(idle['panel']) if w['class']=='UKUITaskButton'),'all icons return to resting size')
            call('applications',count=0,wait=700)
            subprocess.run(['gdbus','call','--session','--dest','com.ukui.search.appdb.service','--object-path','/org/ukui/search/appDataBase/dbManager','--method','org.ukui.search.appDBManager.SetGrouped','true'],check=True,stdout=subprocess.DEVNULL)
            grouped=call('applications',count=3,grouped=True,wait=1300)
            (args.output/'grouped-debug.json').write_text(json.dumps(grouped,ensure_ascii=False,indent=2))
            sameapp=[w for w in nodes(grouped['panel']) if w['class']=='UKUITaskButton' and w.get('dockWindows')==3 and w['visible']]
            check(len(sameapp)==1,'three windows of the same application share exactly one icon and a line indicator')
            for index in (0,1,2):
                active=call('activateApplication',index=index,wait=250)
                leader=[w for w in nodes(active['panel']) if w['class']=='UKUITaskButton' and w.get('dockWindows')==3 and w['visible']]
                check(len(leader)==1 and leader[0]['dockGroupActive'],'activating group window '+str(index+1)+' highlights the shared indicator')
            capture('BackgroundWidget','grouped-three.png')
            clear_active_window();unfocused=call(wait=250)
            check(not any(w.get('dockGroupActive') for w in nodes(unfocused['panel']) if w['class']=='UKUITaskButton' and w['visible']),'zero active window never highlights a pinned launcher or a background group')
            reactivated=call('activateApplication',index=0,wait=250)
            check(sum(bool(w.get('dockGroupActive')) for w in nodes(reactivated['panel']) if w['class']=='UKUITaskButton' and w['visible'])==1,'returning focus highlights exactly one real window group')
            two=call('closeFirstApplication',wait=700)
            check(len([w for w in nodes(two['panel']) if w['class']=='UKUITaskButton' and w.get('dockWindows')==2 and w['visible']])==1,'closing the visible group leader promotes another window without losing the icon')
            one=call('applications',count=1,wait=700)
            check(len([w for w in nodes(one['panel']) if w['class']=='UKUITaskButton' and w.get('dockWindows')==1 and w['visible']])>=1,'last window switches the running marker back to a dot')
            capture('BackgroundWidget','grouped-one.png')
            call('applications',count=0,wait=700)
            subprocess.run(['gdbus','call','--session','--dest','com.ukui.search.appdb.service','--object-path','/org/ukui/search/appDataBase/dbManager','--method','org.ukui.search.appDBManager.SetGrouped','false'],check=True,stdout=subprocess.DEVNULL)
            crowded=call('applications',count=35,wait=1500)
            check(not crowded['dock']['overflow'] and named(crowded,'liquidDockMore') is None,'crowded Dock shrinks icons without scrolling or a more button')
            check(fixed(crowded)==snapshot and crowded['panel']['w']==initial['panel']['w'],'default centered width and every fixed accessory stay unchanged')
            check(0<crowded['dock']['icon']<26,'icons continue shrinking below the former 26px scroll threshold')
            taskbar=lambda r:next(w for w in nodes(r['panel']) if w['class']=='UKUITaskBar')
            def all_inside(r):
                bar=taskbar(r);buttons=[w for w in nodes(r['panel']) if w['class']=='UKUITaskButton' and w['visible']]
                return bool(buttons) and len({b['y'] for b in buttons})==1 and all(b['x']>=bar['x']-1 and b['x']+b['w']<=bar['x']+bar['w']+1 for b in buttons)
            check(all_inside(crowded),'all applications fit completely in one row')
            check(taskbar(crowded)['scroll']['maximum']==0 and not taskbar(crowded)['scroll']['horizontalVisible'],'no invisible scrolling range or exposed scrollbar remains')
            settled=call(wait=700);check(settled['dock']['batches']-crowded['dock']['batches']<=2,'dense icon row settles without relayout')
            capture('BackgroundWidget','dense-icons.png')
            wheel=call('wheel',delta=-2400,wait=250)
            check(taskbar(wheel)['scroll']['value']==0 and fixed(wheel)==snapshot,'wheel input cannot page the fitted icon row')
            denser=call('applications',count=65,wait=1300)
            check(all_inside(denser) and not denser['dock']['overflow'] and denser['dock']['icon']<crowded['dock']['icon'],'additional windows continue proportional shrinking in the same space')
            # Optional expansion remains explicit and never rewrites base length.
            call('settings',wait=150);call('settingsTab',index=1,wait=100)
            expanded=call('check',name='liquidDockAutoExpand',value=True,wait=900)
            check(expanded['panel']['w']>denser['panel']['w'] and anchored(expanded)==anchored(initial),'explicit auto-expand opt-in grows only the application capacity')
            fixed_again=call('check',name='liquidDockAutoExpand',value=False,wait=500)
            check(fixed(fixed_again)==snapshot and fixed_again['panel']['w']==initial['panel']['w'],'disabling expansion restores the exact configured centered width')
            magnified=call('check',name='liquidDockHoverMagnification',value=True,wait=200)
            button=next(w for w in nodes(magnified['panel']) if w['class']=='UKUITaskButton' and w['visible'])
            hover=call('hover',name=button['name'],wait=650)
            check(any(w['dockScale']>1.1 for w in nodes(hover['panel']) if w['class']=='UKUITaskButton') and fixed(hover)==snapshot,'optional magnification enlarges icons without moving the Dock')
            idle=call(wait=350);check(idle['dock']['frames']==hover['dock']['frames'],'stationary magnification has no running frame timer')
            call('away',wait=650);call('check',name='liquidDockHoverMagnification',value=False,wait=150);call('closeSettings',wait=200)
            call('applications',count=0,wait=1200)
            after=call(wait=700);check(fixed(after)==snapshot,'closing apps restores same fixed controls')
            check(after['dock']['icon']==initial['dock']['icon'],'icon size recovers after crowding')
            disabled=call('dockEnable',value=False,wait=600);check(disabled['dock']['icon']==0 and named(disabled,'liquidDockMore') is None,'Dock effect can restore native layout')
            restored=call('dockEnable',value=True,wait=600);check(restored['dock']['icon']==initial['dock']['icon'] and fixed(restored)==snapshot,'enabling Dock again restores adaptive layout and fixed ring')
        if args.launcher:
            launcher=subprocess.Popen(command[:-3]+[str(args.launcher.resolve())],env=env,stdout=open(args.output/'launcher.log','w'),stderr=subprocess.STDOUT,start_new_session=True)
            def launcherState():
                output=subprocess.check_output(['gdbus','call','--session','--timeout','2','--dest','org.ukui.LiquidLauncherContext','--object-path','/StartButton','--method','org.ukui.LiquidLauncherContext.State'],text=True,stderr=subprocess.DEVNULL)
                return json.loads(ast.literal_eval(output)[0])
            def awaitState(predicate,message):
                deadline=time.monotonic()+10
                while time.monotonic()<deadline:
                    try:
                        state=launcherState()
                        if predicate(state):check(True,message);return state
                    except subprocess.CalledProcessError:pass
                    time.sleep(.1)
                raise AssertionError(message)
            awaitState(lambda s:s['nativeButton'] and not s['overlayVisible'] and not s['legacyWatcher'],'native start-button integration removes the transparent overlay and X watcher')
            subprocess.run(['gdbus','call','--session','--dest','com.ukui.search.appdb.service','--object-path','/org/ukui/search/appDataBase/dbManager','--method','org.ukui.search.appDBManager.SetGrouped','true'],check=True,stdout=subprocess.DEVNULL)
            call('applications',count=3,grouped=True,wait=1000)
            call('hover',name='StartMenuButton',wait=80);call('click',name='StartMenuButton',wait=450)
            awaitState(lambda s:s['menuVisible'],'real OEM start button opens the V2 menu without an overlay')
            call('click',name='StartMenuButton',wait=450)
            awaitState(lambda s:not s['menuVisible'],'real OEM start button closes the V2 menu exactly once')
            toggles=launcherState()['toggleRequests'];subprocess.run(['xdotool','click','--repeat','2','--delay','60','1'],check=True);time.sleep(.5)
            check(launcherState()['toggleRequests']==toggles+2,'two physical clicks deliver exactly two pointer commands')
            awaitState(lambda s:not s['menuVisible'],'two rapid real pointer clicks cancel without a delayed menu reappearance')
            steady=call('traceDock',value=True,wait=50)
            expected={w['name']:(w['x'],w['y'],w['w'],w['h']) for w in nodes(steady['panel']) if w['class']=='UKUITaskButton' and w['visible']}
            for delay in (35,70,120):
                subprocess.run(['xdotool','click','--repeat','12','--delay',str(delay),'1'],check=True)
            for _ in range(4):
                subprocess.run(['xdotool','mousedown','1'],check=True)
                call('realign',wait=50)
                subprocess.run(['xdotool','mouseup','1'],check=True)
                call(wait=70)
            moving=call('traceDock',value=False,wait=300)
            failures=[e for e in moving['dockMotion'] if e['name'] in expected and (e['x'],e['y'],e['w'],e['h'])!=expected[e['name']]]
            (args.output/'rapid-start-motion.json').write_text(json.dumps({'expected':expected,'events':moving['dockMotion'],'failures':failures},indent=2))
            check(not failures,'36 rapid start-menu clicks keep task icon geometry fixed during every paint and layout event')
            call('context',name='StartMenuButton',wait=450)
            awaitState(lambda s:s['contextVisible'],'native right click opens the existing launcher context menu')
            subprocess.run(['xdotool','key','Escape'],check=True);awaitState(lambda s:not s['contextVisible'],'launcher context menu closes without retaining input')
            requests=launcherState()['contextRequests'];subprocess.run(['xdotool','click','3'],check=True)
            state=awaitState(lambda s:s['contextVisible'],'real right-button input reaches the launcher context menu')
            check(state['contextRequests']==requests+1,'right press plus native context event produce only one menu request')
            subprocess.run(['xdotool','key','Escape'],check=True);awaitState(lambda s:not s['contextVisible'],'real right-click menu dismisses cleanly')
            subprocess.run(['xdotool','key','Super_L'],check=True);awaitState(lambda s:s['menuVisible'],'Super key still opens the menu with native button integration')
            subprocess.run(['xdotool','key','Super_L'],check=True);awaitState(lambda s:not s['menuVisible'],'Super key still closes the menu exactly once')
            call('shutdown',wait=0)
            check(process.wait(timeout=8)==0,'native panel shuts down cleanly with floating corner and status widgets')
            awaitState(lambda s:not s['nativeButton'] and not s['overlayVisible'],'panel exit leaves no invisible start-button click trap')
            if endpoint.exists():endpoint.unlink()
            process=subprocess.Popen(command,env=env,stdout=open(args.output/'panel-restarted.log','w'),stderr=subprocess.STDOUT,start_new_session=True)
            awaitState(lambda s:s['nativeButton'] and not s['overlayVisible'] and not s['legacyWatcher'],'panel restart automatically restores native button integration')
        print('PASS native Dock probe completed',flush=True)
        if args.settings_center:
            gui_env=dict(env,HOME=str(temp),XDG_CONFIG_HOME=str(temp/'config'),XDG_CACHE_HOME=str(temp/'cache'))
            settings=subprocess.Popen(['/usr/bin/python3',str(args.settings_center),'--page','panel:material'],env=gui_env,stdout=open(args.output/'settings-center.log','w'),stderr=subprocess.STDOUT)
            from gi.repository import Gio,GLib
            bus=Gio.bus_get_sync(Gio.BusType.SESSION,None)
            def ui_call(method,params=None):return bus.call_sync('org.kylin.Lqui.Settings','/Settings','org.kylin.Lqui.Settings',method,params,None,Gio.DBusCallFlags.NO_AUTO_START,1000,None).unpack()
            try:
                records=[]
                for page in ('material','layout','effects','material'):
                    deadline=time.monotonic()+8;state=None
                    while time.monotonic()<deadline:
                        try:
                            ui_call('Open',GLib.Variant('(s)',('panel:'+page,)));break
                        except GLib.Error:time.sleep(.1)
                    while time.monotonic()<deadline:
                        try:state=json.loads(ui_call('State')[0])
                        except GLib.Error:time.sleep(.1);continue
                        if not state['loading'] and state['fields']>0:break
                        time.sleep(.1)
                    check(state and state['page']=='panel:'+page and not state['loading'] and state['fields']>0,'real settings client opens '+page+' without a blank loading page')
                    records.append(state)
                idle_start=call(wait=600);idle_end=call(wait=1800)
                check(idle_end['dock']['batches']-idle_start['dock']['batches']<=2,'open settings window does not cause a persistent Dock layout loop')
                (args.output/'settings-routes.json').write_text(json.dumps(records,ensure_ascii=False,indent=2))
                ui_call('CloseForUpdate')
            finally:
                if settings.poll() is None:settings.terminate()
                settings.wait(timeout=5)
        if process.poll() is None:
            call('shutdown',wait=0)
            check(process.wait(timeout=8)==0,'final panel shutdown has no teardown crash')
    finally:
        if recorder and recorder.poll() is None:recorder.send_signal(signal.SIGINT);recorder.wait(timeout=10)
        if system_items:system_items.terminate();system_items.wait(timeout=4)
        if launcher and launcher.poll() is None:
            os.killpg(launcher.pid,signal.SIGTERM);launcher.wait(timeout=5)
        (args.output/'observations.json').write_text(json.dumps(observations,ensure_ascii=False,indent=2))
        if (temp/'log/ukui-panel.log').exists():shutil.copy2(temp/'log/ukui-panel.log',args.output/'panel.log')
        if process.poll() is None:
            os.killpg(process.pid,signal.SIGTERM)
            try:process.wait(timeout=5)
            except subprocess.TimeoutExpired:os.killpg(process.pid,signal.SIGKILL);process.wait()
        wm.terminate();fixture.terminate();wm.wait(timeout=5);fixture.wait(timeout=5)
