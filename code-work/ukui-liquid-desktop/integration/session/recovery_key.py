#!/usr/bin/python3
"""Passive X11 grab for exactly Ctrl+Alt+Shift+P. Idle in XNextEvent."""
import ctypes as c
import subprocess
import time

x=c.CDLL('libX11.so.6')
ptr=c.c_void_p
x.XOpenDisplay.restype=ptr
x.XDefaultRootWindow.restype=c.c_ulong
x.XKeysymToKeycode.restype=c.c_ubyte
x.XKeysymToKeycode.argtypes=[ptr,c.c_ulong]
x.XGrabKey.argtypes=[ptr,c.c_int,c.c_uint,c.c_ulong,c.c_int,c.c_int,c.c_int]
x.XNextEvent.argtypes=[ptr,ptr]


def main():
    display=ptr(x.XOpenDisplay(None))
    if not display:
        raise SystemExit('X11 display unavailable')
    root=x.XDefaultRootWindow(display)
    def grab():
        key=x.XKeysymToKeycode(display,ord('p'))
        if not key:
            raise SystemExit('No P key mapped')
        # X11 Shift, Control, Mod1. Allow CapsLock and NumLock independently.
        for locks in (0,2,16,18):
            x.XGrabKey(display,key,1|4|8|locks,root,0,1,1)
        x.XSync(display,0)  # BadAccess fails visibly in the service journal.
    grab()
    event=(c.c_long*24)()
    kind=c.c_int.from_buffer(event)
    last=-1.0
    while True:
        x.XNextEvent(display,event)
        if kind.value==34:  # MappingNotify
            x.XRefreshKeyboardMapping(event)
            x.XUngrabKey(display,0,1<<15,c.c_ulong(root))
            grab()
        elif kind.value==2 and time.monotonic()-last>.65:
            last=time.monotonic()
            shown=subprocess.run(['gdbus','call','--session','--timeout','2','--dest','org.ukui.LquiRecovery',
                                  '--object-path','/Recovery','--method','org.ukui.LquiRecovery.present'],
                                 stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            if shown.returncode==0:
                continue
            subprocess.run(['systemctl','--user','--no-block','start','kylin-lqui-recovery.service'],timeout=4)


if __name__=='__main__':main()
