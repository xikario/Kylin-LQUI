#!/usr/bin/python3
"""Real Dock on Xvfb with synthetic pins and an SNI client, no user's panel."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

import dbus
from PyQt5.QtWidgets import QApplication, QSystemTrayIcon
from PyQt5.QtGui import QIcon, QImage, QPixmap, QColor


def main():
    if os.environ.get('DISPLAY') in (None, ':0', ':0.0') or not str(Path.home()).startswith('/tmp/'):
        raise SystemExit('Use scripts/preview-isolated.sh')
    bus = dbus.SessionBus()
    watcher = 'org.kde.StatusNotifierWatcher'
    if any(bus.name_has_owner(n) for n in (watcher,'org.gnome.SessionManager','org.ukui.fences')):
        raise SystemExit('Not an empty test bus')
    binary, output = map(Path, sys.argv[1:])
    config = Path(os.environ['XDG_CONFIG_HOME'])/'ukui'
    config.mkdir(parents=True)
    pins = ['system-search','system-file-manager','internet-web-browser','accessories-text-editor']
    settings = ['[taskbar]', 'apps\\size=%d' % len(pins)]
    for i, icon in enumerate(pins,1):
        entry = config/(icon+'.desktop')
        entry.write_text('[Desktop Entry]\nType=Application\nName=%s\nIcon=%s\nExec=/bin/true\n' % (icon,icon))
        settings.append('apps\\%d\\desktop=%s' % (i,entry))
    (config/'panel.conf').write_text('\n'.join(settings)+'\n')
    with (output/'dock.log').open('w') as log:
        dock = subprocess.Popen([str(binary)], stdout=log, stderr=log)
        try:
            deadline = time.monotonic()+8
            while not bus.name_has_owner(watcher):
                if dock.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError('no private watcher')
                time.sleep(.1)
            app = QApplication([])
            pix = QPixmap(24,24)
            pix.fill(QColor('#418af3'))
            tray = QSystemTrayIcon(QIcon(pix))
            tray.setToolTip('fixture')
            tray.show()
            props = dbus.Interface(bus.get_object(watcher,'/StatusNotifierWatcher'),'org.freedesktop.DBus.Properties')
            until = time.monotonic()+3.6
            while time.monotonic() < until:
                app.processEvents()
                time.sleep(.02)
            registered = props.Get(watcher, 'RegisteredStatusNotifierItems')
            assert props.Get(watcher,'IsStatusNotifierHostRegistered') and len(registered)==1, registered
            win = subprocess.check_output(['xdotool','search','--onlyvisible','--pid',str(dock.pid),
                                          '--name','^kylin-liquid-dock$'],text=True).strip().splitlines()[0]
            xprop = subprocess.check_output(['xprop','-id',win,'_NET_WM_WINDOW_TYPE','_NET_WM_STRUT_PARTIAL'],text=True)
            assert '_NET_WM_WINDOW_TYPE_DOCK' in xprop, xprop
            strut = list(map(int,re.findall(r'\d+',xprop.splitlines()[-1].split('=')[-1])))
            shot = app.primaryScreen().grabWindow(int(win))
            assert len(strut)==12 and strut[3]==shot.height()>0 and strut[11]>strut[10], (strut,shot.size())
            assert shot.save(str(output/'offline-dock.png'))
            text = (output/'dock.log').read_text()
            assert all(name in text for name in pins) and 'SNI total=1' in text, text[-800:]
            assert 'QDBusArgument:' not in text
            report = dict(isolated=True, pins=len(pins), liveIcons=len(registered), strut=strut,
                          width=shot.width(), height=shot.height())
            (output/'preview.json').write_text(json.dumps(report,indent=2)+'\n')
            print(report)
            tray.hide()
        finally:
            dock.terminate()
            dock.wait(timeout=5)


if __name__ == '__main__':
    main()
