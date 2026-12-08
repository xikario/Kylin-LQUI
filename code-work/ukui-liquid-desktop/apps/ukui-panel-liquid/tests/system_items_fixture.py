import os,sys,dbus,dbus.service,dbus.mainloop.glib
from gi.repository import GLib
dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus=dbus.SessionBus();name=dbus.service.BusName('org.kylin.TestSystemItems',bus)
class Item(dbus.service.Object):
 def __init__(self,key,title,icon):
  self.bus=dbus.SessionBus(private=True);self.name=dbus.service.BusName('org.kylin.TestSystemItems.'+key,self.bus);self.path='/StatusNotifierItem';self.title=title;self.icon=icon;super().__init__(self.bus,self.path)
 @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='s',out_signature='a{sv}')
 def GetAll(self,interface):
  return {'Category':'Hardware','Id':self.title,'Title':self.title,'Status':'Active','WindowId':dbus.UInt32(0),'IconName':self.icon,'IconPixmap':dbus.Array([],signature='(iiay)'),'AttentionIconName':'','AttentionIconPixmap':dbus.Array([],signature='(iiay)'),'OverlayIconName':'','OverlayIconPixmap':dbus.Array([],signature='(iiay)'),'ItemIsMenu':False,'Menu':dbus.ObjectPath('/NoMenu'),'ToolTip':dbus.Struct((self.icon,dbus.Array([],signature='(iiay)'),self.title,''),signature='sa(iiay)ss')}
 @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='ss',out_signature='v')
 def Get(self,interface,key):return self.GetAll(interface)[key]
 @dbus.service.method('org.kde.StatusNotifierItem',in_signature='ii',out_signature='')
 def Activate(self,x,y):pass
 @dbus.service.method('org.kde.StatusNotifierItem',in_signature='ii',out_signature='')
 def ContextMenu(self,x,y):pass
if '--wechat-blink' in sys.argv:
 import sqlite3
 from pathlib import Path
 activity_dir=Path(sys.argv[sys.argv.index('--wechat-blink')+1])/'db_storage'
 stores={}
 for kind,name in [('session','session'),('message','message_0')]:
  directory=activity_dir/kind
  directory.mkdir(parents=True,exist_ok=True)
  db=sqlite3.connect(str(directory/(name+'.db')))
  db.execute('PRAGMA journal_mode=WAL')
  db.execute('CREATE TABLE events (id INTEGER PRIMARY KEY)')
  db.commit()
  stores[kind]=db
 class BlinkItem(Item):
  blank=False
  timer=0
  status="Active"
  @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='s',out_signature='a{sv}')
  def GetAll(self,interface):
   props=super().GetAll(interface)
   props['Status']=self.status
   pixel=bytes(4) if self.blank else bytes([255,30,195,70])
   props['IconPixmap']=dbus.Array([(16,16,dbus.ByteArray(pixel*256))],signature='(iiay)')
   return props
  @dbus.service.method('org.kylin.TestBlink',in_signature='b',out_signature='')
  def SetBlank(self,blank):
   self.blank=blank
   self.NewIcon()
  @dbus.service.signal('org.kde.StatusNotifierItem',signature='s')
  def NewStatus(self,status):pass
  @dbus.service.method('org.kylin.TestBlink',in_signature='s',out_signature='')
  def SetStatus(self,status):
   self.status=status
   self.NewStatus(status)
  @dbus.service.method('org.kylin.TestBlink',in_signature='s',out_signature='')
  def WriteActivity(self,kind):
   for key,db in stores.items():
    if kind=='checkpoint':db.execute('PRAGMA wal_checkpoint(PASSIVE)')
    if kind in ('both',key):
     db.execute('INSERT INTO events DEFAULT VALUES')
     db.commit()
  @dbus.service.method('org.kylin.TestBlink',in_signature='u',out_signature='')
  def SetBadgeCount(self,count):
   from wechat_badge_fixture import BadgeFixture
   if not hasattr(self,'badge'):self.badge=BadgeFixture(self.bus)
   self.badge.set_count(count)
  def tick(self):
   self.SetBlank(not self.blank)
   return True
  @dbus.service.method('org.kylin.TestBlink',in_signature='b',out_signature='')
  def Animate(self,on):
   if self.timer:GLib.source_remove(self.timer);self.timer=0
   self.SetBlank(on)
   if on:self.timer=GLib.timeout_add(500,self.tick)
  @dbus.service.signal('org.kde.StatusNotifierItem',signature='')
  def NewIcon(self):pass
 class LanxinItem(BlinkItem):
  @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='s',out_signature='a{sv}')
  def GetAll(self,interface):
   props=super().GetAll(interface)
   props.update(Id='1',Title='',Status='Active',Category='Communications')
   return props
 items=[BlinkItem('WeChat','wechat',''),BlinkItem('Other','other',''),LanxinItem('Lanxin','1','')]
 lanxin_exporter=dbus.service.BusName('cn.lanxin-LxGtk3Plugin',items[2].bus)
 exporter=dbus.service.BusName('org.kde.StatusNotifierItem-%d-1'%os.getpid(),items[0].bus)
 items[0].Animate(True)  # Old unread state predates the tray registration.
else:
 items=[Item('Network','kylin-nm','network-wireless-signal-good-symbolic'),Item('Sound','ukui-volume-control-applet-qt','audio-volume-high-symbolic'),Item('Power','ukui-power-manager-tray','battery-level-100-charging-symbolic'),Item('Notice','ukui-sidebar','ukui-tool-box-null-symbolic')]
 items.append(Item('Bluetooth','ukui-bluetooth','bluetooth-symbolic'))
 items += [Item('Hidden'+str(i),'hidden-fixture-'+str(i),'applications-utilities') for i in range(9)]
watcher_name=dbus.service.BusName('org.kde.StatusNotifierWatcher',bus)
class Watcher(dbus.service.Object):
 def __init__(self):self.items=[];super().__init__(bus,'/StatusNotifierWatcher')
 @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='s',out_signature='a{sv}')
 def GetAll(self,interface):return {'RegisteredStatusNotifierItems':dbus.Array(self.items,signature='s'),'IsStatusNotifierHostRegistered':True,'ProtocolVersion':dbus.Int32(0)}
 @dbus.service.method('org.freedesktop.DBus.Properties',in_signature='ss',out_signature='v')
 def Get(self,interface,key):return self.GetAll(interface)[key]
 @dbus.service.method('org.kde.StatusNotifierWatcher',in_signature='s',out_signature='')
 def RegisterStatusNotifierHost(self,service):pass
 @dbus.service.method('org.kde.StatusNotifierWatcher',in_signature='s',out_signature='')
 def RegisterStatusNotifierItem(self,service):
  if service not in self.items:self.items.append(service);self.StatusNotifierItemRegistered(service)
 @dbus.service.signal('org.kde.StatusNotifierWatcher',signature='s')
 def StatusNotifierItemRegistered(self,service):pass
watcher=Watcher()
for item in items:watcher.RegisterStatusNotifierItem(item.bus.get_unique_name()+item.path)
sidebar_name=dbus.service.BusName('org.ukui.Sidebar',bus)
class Sidebar(dbus.service.Object):
 def __init__(self):super().__init__(bus,'/org/ukui/Sidebar/notification')
 @dbus.service.signal('org.ukui.Sidebar.notification',signature='sssssssssasasbi((iii)(iiii)i)i')
 def Sig_Notify(self,ident,replace,app,icon,summary,body,url,default,state,actions,states,fold,timeout,date,maximum):pass
 @dbus.service.method('org.ukui.Sidebar.notification',in_signature='s',out_signature='')
 def EmitFixture(self,body):self.Sig_Notify('7','0','测试应用','','通知测试',body,'','','',[],[],False,3000,((2026,10,31),(12,0,0,0),0),10)
 @dbus.service.method('org.kylin.TestNotifications',in_signature='s',out_signature='')
 def EmitForApp(self,app):
  self.Sig_Notify('11','0',app,'','Fixture','','','','',[],[],False,3000,((2026,10,31),(12,0,0,0),0),10)
 @dbus.service.method('org.ukui.Sidebar.notification',in_signature='u',out_signature='')
 def closeNotification(self,ident):pass
sidebar=Sidebar()
GLib.MainLoop().run()
