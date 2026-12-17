#!/usr/bin/python3
"""Round-trip the real Fences backend and Qt settings in a fresh Xvfb + D-Bus."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def exercise(root, out, executable):
    import dbus
    from PyQt5 import QtWidgets as W, QtCore as C, QtGui as G, QtTest as T
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
    from main import SettingsWindow
    from backend import Backend
    bus = dbus.SessionBus()
    if (not root.name.startswith('lqui-appearance-') or root != Path.home() or
            any(bus.name_has_owner(s) for s in ('org.ukui.fences','org.gnome.SessionManager'))):
        raise RuntimeError('Refusing to write to an existing desktop')
    config = root/'config'
    (config/'kylin').mkdir(parents=True)
    (config/'kyfences').mkdir()
    (root/'Desktop').mkdir()
    (config/'user-dirs.dirs').write_text('XDG_DESKTOP_DIR="'+str(root/'Desktop')+'"\n')
    (config/'kylin/ukui-fences.conf').write_text('[appearance]\nfenceLiquidGlass=true\n'
        'glassScrim=1\n[systemMonitor]\nautoStart=false\n')
    (config/'kyfences/layout.json').write_text(json.dumps({'fences':[{
        'id':'example','title':'项目与素材','x':65,'y':110,'w':450,'h':280}]}))
    W.QApplication.setAttribute(C.Qt.AA_EnableHighDpiScaling)
    W.QApplication.setAttribute(C.Qt.AA_UseHighDpiPixmaps)
    app = W.QApplication([])
    app.setFont(G.QFont('Noto Sans CJK SC',10))
    app.setQuitOnLastWindowClosed(False)

    class OnlyFences(Backend):
        def call(self,module,method,args,callback):
            if module=='fences':
                super().call(module,method,args,callback)
            else:
                C.QTimer.singleShot(0,lambda:callback({'ok':False,'offline':True}))

    def wait(predicate):
        until=time.monotonic()+12
        while time.monotonic()<until:
            if proc.poll() is not None:raise RuntimeError('private Fences exited')
            if predicate():return
            T.QTest.qWait(30)
        raise AssertionError('private Fences did not reach expected state')

    with (out/'desktop.log').open('w') as log:
        proc = subprocess.Popen([str(executable),'--autostart'],stdout=log,stderr=log)
        try:
            wait(lambda:bus.name_has_owner('org.ukui.fences'))
            assert dbus.Interface(bus.get_object('org.freedesktop.DBus','/org/freedesktop/DBus'),'org.freedesktop.DBus').GetConnectionUnixProcessID('org.ukui.fences')==proc.pid
            remote=dbus.Interface(bus.get_object('org.ukui.fences','/ukuiFences'),'org.ukui.fences')
            wait(lambda:bool(remote.fencesDesktopVisible()))
            w=SettingsWindow(OnlyFences(app),font_scale=1,initial_page='fences:appearance')
            w.poll.stop()
            w.resize(1040,740)
            w.activateWindow()
            wait(lambda:not w.busy)
            scene=w.scroll.widget().fence_scene
            assert scene, w.view_state()
            wait(lambda:scene.property('nativeMaterial'))
            T.QTest.qWait(500)
            def shot(name):
                T.QTest.qWait(200)
                assert w.grab().save(str(out/(name+'.png')))
                print(name,scene.picker.currentText(),w.view_state(),flush=True)
            shot('light')
            wait(lambda:scene.baked_key==scene.sceneKey() and not scene.timer.isActive())
            start=scene.bakes
            before_key=scene.baked_key
            for i in [0,2,3,1]:
                T.QTest.mouseClick(scene.picker,C.Qt.LeftButton,pos=scene.picker.cell(i).center())
                wait(lambda:not w.busy and remote.glassScrim()==i)
                assert scene.picker.currentIndex()==i
            T.QTest.qWait(130)
            assert scene.bakes==start, (start,scene.bakes,before_key,scene.baked_key)
            scene.switch.click();wait(lambda:not w.busy and not remote.fenceLiquidGlassEnabled())
            scene.switch.click();wait(lambda:not w.busy and remote.fenceLiquidGlassEnabled())
            scene.group.button(1).click();w.toggle_theme();T.QTest.qWait(350)
            shot('dark')
            T.QTest.mouseClick(scene.picker,C.Qt.LeftButton,pos=scene.picker.cell(2).center())
            wait(lambda:not w.busy and remote.glassScrim()==2)
            scene.expand.click();T.QTest.qWait(350);shot('expanded')
            scene.expand.click()
            scene.group.button(2).click()
            w.toggle_theme()
            w.resize(720,480)
            wait(lambda:scene.compact and scene.baked_key==scene.sceneKey())
            assert not w.scroll.horizontalScrollBar().maximum()
            assert scene.property('nativeMaterial') and remote.glassScrim()==2
            shot('compact')
            reset=next(e['control'] for e in w.fields.values() if e['field']['name']=='fencesAppearanceResetDefaults')
            reset.click()
            wait(lambda:not w.busy and not remote.fenceLiquidGlassEnabled() and remote.glassScrim()==1
                 and not scene.switch.isChecked() and scene.picker.currentIndex()==1)
            assert not scene.switch.isChecked() and scene.picker.currentIndex()==1
            w.close();w.deleteLater();T.QTest.qWait(30)
            print('PASS: private D-Bus settings, all presets, cache reuse, switches, reset')
        finally:
            proc.terminate()
            proc.wait(timeout=6)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--fences',type=Path,default=Path(__file__).resolve().parents[2]/'ukui-fences/build/ukui-fences')
    parser.add_argument('--private',type=Path,help=argparse.SUPPRESS)
    args=parser.parse_args()
    out=args.out.resolve()
    out.mkdir(parents=True,exist_ok=True)
    if args.private:
        exercise(args.private,out,args.fences.resolve())
        return
    with tempfile.TemporaryDirectory(prefix='lqui-appearance-') as folder:
        env=dict(os.environ,HOME=folder,XDG_RUNTIME_DIR=folder,XDG_CONFIG_HOME=folder+'/config',
                 XDG_DATA_HOME=folder+'/data',XDG_CACHE_HOME=folder+'/cache',XDG_STATE_HOME=folder+'/state',
                 GSETTINGS_BACKEND='memory',GIO_USE_VFS='local',QT_QPA_PLATFORM='xcb',
                 QT_FONT_DPI='96',QT_AUTO_SCREEN_SCALE_FACTOR='0',QT_SCREEN_SCALE_FACTORS='1',
                 LQUI_SETTINGS_LEGACY='1',PYTHONDONTWRITEBYTECODE='1')
        for key in ('SESSION_MANAGER','UKUI_FENCES_MANAGED','DBUS_SESSION_BUS_ADDRESS'):
            env.pop(key,None)
        subprocess.run(['xvfb-run','-a','-s','-screen 0 2600x1700x24','dbus-run-session','--',
                        sys.executable,'-B',str(Path(__file__).resolve()),'--private',folder,'--out',
                        str(out),'--fences',str(args.fences.resolve())],env=env,check=True,timeout=90)


if __name__=='__main__':main()
