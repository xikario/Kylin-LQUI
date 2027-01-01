"""Read-only appearance samples displayed by the unified settings window."""
from PyQt5 import QtCore as C, QtGui as G, QtWidgets as W, QtDBus as D
import effects_policy

# Only these controls can open a sample from an edit. All data is local.
SAMPLES = {
    'ai:general': ('AI 小站外观', ('settingWidth','settingHeight','settingFont','settingDelay')),
    'fences:monitor': ('系统监视外观', ('monitorTitle','monitorFont','monitorFontSize',
                                     'monitorOpacity','monitorCompact','monitorCardGlow')),
    'fences:icons': ('桌面图标文字', ('desktopFontFamily','desktopFontSize','desktopFontBold','desktopFontItalic','desktopFontColor')),
    'launcher:general': ('开始菜单文字', ('launcherFont','launcherFontSize')),
}


def preview_area(available, window, anchor, preferred):
    """Choose space beside the settings window, then above/below the active row."""
    area=available.adjusted(8,8,-8,-8)
    gap=10
    right=C.QRect(area);right.setLeft(max(area.left(),window.right()+gap))
    left=C.QRect(area);left.setRight(min(area.right(),window.left()-gap))
    top=C.QRect(area);top.setBottom(min(area.bottom(),anchor.top()-gap))
    bottom=C.QRect(area);bottom.setTop(max(area.top(),anchor.bottom()+gap))
    def fit_score(rect):
        return min(rect.width(),preferred.width())*min(rect.height(),preferred.height())
    candidates=[rect for rect in (right,left,top,bottom) if rect.width()>=220 and rect.height()>=130]
    if not candidates:
        return C.QRect()
    side=next((rect for rect in (right,left) if rect in candidates and rect.width()>=min(300,preferred.width()*.74)
               and rect.height()>=preferred.height()),None)
    space=side if side is not None else max(candidates,key=fit_score)
    size=preferred.boundedTo(space.size())
    x=(space.left() if space==right else space.right()-size.width()+1 if space==left
       else anchor.center().x()-size.width()//2)
    y=(space.bottom()-size.height()+1 if space==top else space.top() if space==bottom
       else window.center().y()-size.height()//2)
    return C.QRect(max(space.left(),min(x,space.right()-size.width()+1)),
                   max(space.top(),min(y,space.bottom()-size.height()+1)),size.width(),size.height())


class SampleCanvas(W.QWidget):
    def __init__(self,parent=None):
        super().__init__(parent)
        self.page='';self.values={};self.image=G.QImage();self.folded=False
        self.setMinimumSize(1,1)

    @staticmethod
    def box(p,rect,fill,radius=9):
        p.setPen(C.Qt.NoPen);p.setBrush(G.QColor(fill))
        p.drawRoundedRect(C.QRectF(rect),radius,radius)

    def ink(self,p,rect,text,color,px=None,pt=None,bold=False,flags=C.Qt.AlignLeft|C.Qt.AlignVCenter,family='',italic=False):
        font=G.QFont(self.font())
        if family and family!='系统默认':font.setFamily(family)
        if px is not None:font.setPixelSize(max(1,int(px)))
        if pt is not None:font.setPointSizeF(max(1,float(pt)))
        font.setBold(bool(bold));font.setItalic(bool(italic))
        p.setFont(font);p.setPen(G.QColor(color));p.drawText(C.QRectF(rect),int(flags),text)

    def paintEvent(self,event):
        p=G.QPainter(self);p.setRenderHints(G.QPainter.Antialiasing|G.QPainter.TextAntialiasing|G.QPainter.SmoothPixmapTransform)
        area=C.QRectF(self.rect()).adjusted(1,1,-1,-1)
        if area.width()<2 or area.height()<2:return
        v=self.values
        if self.page=='ai:general':
            w,h=self.width(),self.height()
            self.box(p,C.QRectF(0,0,w,h),'#EFF6F5',17)
            p.setPen(G.QPen(G.QColor('#82A59A'),1));p.setBrush(C.Qt.NoBrush)
            p.drawRoundedRect(C.QRectF(.5,.5,w-1,h-1),17,17)
            if self.folded:
                self.ink(p,area,'窗口已收起 · 延时示例','#46635C',px=15,flags=C.Qt.AlignCenter)
                return
            self.ink(p,C.QRectF(122,10,w-142,34),f'原位预览　{w} × {h}　{v["settingFont"]} pt',
                     '#46635C',px=12,flags=C.Qt.AlignRight|C.Qt.AlignVCenter)
            self.box(p,C.QRectF(18,23,9,9),'#218875',4)
            self.ink(p,C.QRectF(36,10,w-54,34),'AI 小站','#192D3C',px=18,bold=True)
            p.setPen(G.QPen(G.QColor('#CFDEDB'),1));p.drawLine(C.QPointF(16,51),C.QPointF(w-16,51))
            pt=v['settingFont']
            margin=16
            bw=w*.65
            question='把今天的待办整理一下。'
            body_font=G.QFont(self.font());body_font.setPointSize(pt)
            metrics=G.QFontMetricsF(body_font)
            lines=metrics.boundingRect(C.QRectF(0,0,bw-24,h),int(C.Qt.TextWordWrap),question)
            bubble_height=max(48,lines.height()+22)
            bubble=C.QRectF(w-bw-margin,64,bw,bubble_height)
            self.box(p,bubble,'#D4EDE2',12)
            self.ink(p,bubble.adjusted(12,0,-12,0),question,'#192D3C',pt=pt,flags=C.Qt.AlignVCenter|C.Qt.TextWordWrap)
            answer=C.QRectF(margin,bubble.bottom()+18,w-32,h-90-bubble.bottom()-18)
            p.save();p.setClipRect(answer)
            self.ink(p,answer,'可以，今天可以这样安排：\n\n09:30　核对项目进度\n14:00　整理会议记录\n16:30　发送本周小结','#192D3C',pt=pt,flags=C.Qt.AlignTop|C.Qt.TextWordWrap)
            p.restore()
            self.box(p,C.QRectF(margin,h-70,w-2*margin,54),'#FFFFFF',14)
            self.ink(p,C.QRectF(30,h-66,w-70,46),'输入消息…','#536D69',pt=pt)
        elif self.page=='fences:monitor':
            light=effects_policy.light_glass()
            self.box(p,area,'#E8EFF2')
            p.setOpacity(v.get('monitorOpacity',100)/100.)
            card=area.adjusted(8,8,-8,-8)
            bg='#F2F7FC' if light else '#283442'
            self.box(p,card,bg,12)
            text='#253443' if light else '#F2F6FA'
            x,y=card.x()+12,card.y()+5;w=card.width()-24
            family=v.get('monitorFont','');px=v.get('monitorFontSize',10)
            self.ink(p,C.QRectF(x,y,w,28),v.get('monitorTitle') or '桌面资源监控',text,px=px,bold=True,family=family)
            for i,(name,percent) in enumerate((('CPU',32),('内存',48))):
                yy=y+33+i*(25 if v.get('monitorCompact') else 37)
                self.ink(p,C.QRectF(x,yy,w*.5,17),name,text,px=px,family=family)
                self.ink(p,C.QRectF(x+w*.5,yy,w*.5,17),str(percent)+'%',text,px=px,family=family,flags=C.Qt.AlignRight|C.Qt.AlignVCenter)
                bar=C.QRectF(x,yy+19,w,4);self.box(p,bar,'#ADB8C2' if light else '#465465',2)
                bar.setWidth(w*percent/100);self.box(p,bar,'#74CEF4' if v.get('monitorCardGlow') else '#55A5BF',2)
        elif self.page in ('fences:icons','launcher:general'):
            desktop=self.page=='fences:icons';self.box(p,area,'#374657' if desktop else '#F0F3F7')
            names=['项目资料','会议记录'] if desktop else ['文件管理器','系统设置']
            family=v.get('desktopFontFamily' if desktop else 'launcherFont','')
            size=v.get('desktopFontSize' if desktop else 'launcherFontSize',12)
            for i,name in enumerate(names):
                row=C.QRectF(14,14+i*42,area.width()-28,36)
                icon=G.QIcon.fromTheme(('folder','text-x-generic')[i] if desktop else ('system-file-manager','preferences-system')[i])
                icon.paint(p,row.toRect().adjusted(0,4,-max(0,int(row.width())-28),-4))
                color=str(v.get('desktopFontColor','#FFFFFF')).rsplit(' · ',1)[-1] if desktop else '#263649'
                if not G.QColor(color).isValid():color='#FFFFFF' if desktop else '#263649'
                self.ink(p,row.adjusted(40,0,0,0),name,color,px=size if desktop else None,pt=None if desktop else size,
                         family=family,bold=v.get('desktopFontBold',False),italic=v.get('desktopFontItalic',False))
        elif self.page=='fences:topbar' and not self.image.isNull():
            p.drawImage(C.QRectF(self.rect()),self.image)
        elif not self.image.isNull():
            self.box(p,area,'#EDF0F4')
            size=C.QSizeF(self.image.size());size.scale(area.size(),C.Qt.KeepAspectRatio)
            rect=C.QRectF(C.QPointF(),size);rect.moveCenter(area.center());p.drawImage(rect,self.image)
        else:
            self.ink(p,area,'等待页面预览…','#647481',px=13,flags=C.Qt.AlignCenter)


class AppearancePreview(W.QFrame):
    dismissed=C.pyqtSignal()
    def __init__(self,owner):
        super().__init__(owner,C.Qt.Tool|C.Qt.FramelessWindowHint|C.Qt.WindowDoesNotAcceptFocus|C.Qt.NoDropShadowWindowHint)
        self.setAttribute(C.Qt.WA_ShowWithoutActivating)
        self.setObjectName('appearancePeek');self.setAccessibleName('外观预览')
        self.setAttribute(C.Qt.WA_WindowPropagation)
        layout=W.QVBoxLayout(self);layout.setContentsMargins(10,7,10,8);layout.setSpacing(5)
        head=W.QHBoxLayout();self.title=W.QLabel();self.title.setObjectName('appearancePreviewTitle');head.addWidget(self.title,1)
        close=W.QToolButton();close.setText('×');close.setAccessibleName('关闭预览');close.setFocusPolicy(C.Qt.NoFocus)
        close.setStyleSheet('border:0;background:transparent;padding:0;min-height:20px;');close.clicked.connect(self.dismissed);head.addWidget(close)
        layout.addLayout(head);self.canvas=SampleCanvas();layout.addWidget(self.canvas,1)
        self.caption=W.QLabel();self.caption.setWordWrap(True);self.caption.setProperty('secondary',True);layout.addWidget(self.caption)
        self.close_button=close
        self.station=False
        self.bar_service='org.kylin.Lqui.ResourceBar'
        self.bar_bus=D.QDBusConnection.sessionBus()
        self.bar_watcher=D.QDBusServiceWatcher(self.bar_service,self.bar_bus,D.QDBusServiceWatcher.WatchForOwnerChange,self)
        self.bar_watcher.serviceOwnerChanged.connect(self._bar_owner_changed)
        interface=self.bar_bus.interface()
        registered = interface.isServiceRegistered(self.bar_service) if interface else None
        self.bar_online = bool(registered and registered.isValid() and registered.value())
        self.bar_covered=False
        self.timeout=C.QTimer(self);self.timeout.setSingleShot(True);self.timeout.timeout.connect(self.dismissed)
        self.fold=C.QTimer(self);self.fold.setSingleShot(True);self.fold.timeout.connect(self.fold_sample)

    def _cover_bar(self,cover):
        if self.bar_covered==cover or not self.bar_online:return True
        msg=D.QDBusMessage.createMethodCall(self.bar_service,'/ResourceBar',self.bar_service,'CoverForPreview')
        msg.setAutoStartService(False)
        msg.setArguments([cover])
        reply=self.bar_bus.call(msg,D.QDBus.Block,500)
        self.bar_covered=cover and reply.type()!=D.QDBusMessage.ErrorMessage and reply.arguments()==[True]
        return not cover or self.bar_covered or reply.errorName() in (
            'org.freedesktop.DBus.Error.ServiceUnknown','org.freedesktop.DBus.Error.NameHasNoOwner')

    def _bar_owner_changed(self,name,old,new):
        self.bar_covered=False;self.bar_online=bool(new)
        if new and self.isVisible() and self.canvas.page=='fences:topbar':
            if not self._cover_bar(True):self.dismissed.emit()

    def hideEvent(self,event):
        super().hideEvent(event)
        if self.bar_covered:self._cover_bar(False)

    def fold_sample(self):
        self.canvas.folded=True;self.canvas.update()


    def stop(self):
        self.fold.stop();self.timeout.stop();self.hide()

    def set_station_mode(self,station):
        if self.station==station:return
        self.station=station
        self.setWindowTitle('AI 小站 · 原位预览' if station else '外观预览')
        self.hide()
        self.clearMask()
        # A click-through sample must keep keyboard focus in the editor.
        kind = C.Qt.ToolTip if station else C.Qt.Tool
        flags = (self.windowFlags() & ~C.Qt.WindowType_Mask) | kind
        self.setWindowFlags(flags | C.Qt.WindowTransparentForInput if station
                            else flags & ~C.Qt.WindowTransparentForInput)
        self.setAttribute(C.Qt.WA_TransparentForMouseEvents,station)
        self.setAttribute(C.Qt.WA_TranslucentBackground,True)
        for widget in (self.title,self.close_button,self.caption):
            widget.setVisible(not station)
        self.layout().setContentsMargins(*((0,0,0,0) if station else (10,7,10,8)))
        self.layout().setSpacing(0 if station else 5)
        self.setStyleSheet('QFrame#appearancePeek{background:transparent;border:0;}' if station else '')

    def show_sample(self,page,values,image,active,anchor,pinned,interaction=False,station_rect=None):
        owner=self.parentWidget()
        if not owner.isVisible() or owner.isMinimized():self.stop();return
        screen=W.QApplication.screenAt(anchor.center())
        if not screen:screen=W.QApplication.primaryScreen()
        if not screen:return
        self.set_station_mode(page=='ai:general' or (page=='fences:topbar' and station_rect is not None and station_rect.isValid()))
        if self.station:self.setWindowTitle(('顶部资源条' if page=='fences:topbar' else 'AI 小站')+' · 原位预览')
        if self.station:
            if station_rect is None or not station_rect.isValid():self.stop();return
            geom=station_rect
            target_screen=W.QApplication.screenAt(geom.center())
            if target_screen:
                if self.windowHandle() is None:self.winId()
                if self.windowHandle().screen()!=target_screen:self.windowHandle().setScreen(target_screen)
        else:
            preferred=C.QSize(340,200 if page in SAMPLES else 245)
            screen_area=screen.availableGeometry()
            owner_frame=owner.frameGeometry()
            geom=preview_area(screen_area,owner_frame,anchor,preferred)
            min_side=min(300,preferred.width()*.74)+18
            outside_space=max(screen_area.right()-owner_frame.right(),owner_frame.left()-screen_area.left())
            if outside_space<min_side and hasattr(owner,'content_column_global_rect') and hasattr(owner,'scroll'):
                vp=owner.scroll.viewport()
                vp_rect=C.QRect(vp.mapToGlobal(C.QPoint()),vp.size()).intersected(screen_area)
                col_rect=owner.content_column_global_rect()
                right_gap=vp_rect.right()-col_rect.right()-18
                left_gap=col_rect.left()-vp_rect.left()-18
                if right_gap>=220 or left_gap>=220:
                    gutter_geom=preview_area(vp_rect,col_rect,anchor,preferred)
                    if not gutter_geom.isEmpty():geom=gutter_geom
        if geom.isEmpty():self.stop();return
        new=not self.isVisible() or self.canvas.page!=page
        self.canvas.page=page;self.canvas.image=image;self.canvas.values=values
        self.title.setText(SAMPLES[page][0] if page in SAMPLES else '壁纸预览' if page=='fences:wallpaper' else {'fences:clock':'时钟样式预览','fences:topbar':'资源顶栏预览'}.get(page,'候选窗预览'))
        if self.station:
            if new or interaction:self.fold.stop();self.canvas.folded=False
            if interaction and active=='settingDelay':self.fold.start(int(values['settingDelay']))
        elif page=='fences:monitor':self.caption.setText('示例读数 · '+str(values['monitorOpacity'])+'% 不透明度')
        elif page in SAMPLES:self.caption.setText('字体排版示例')
        else:self.caption.setText('本地示例 · '+('天气使用演示数据' if page=='fences:clock' else '指标使用演示数据') if page in ('fences:clock','fences:topbar') else '来自当前设置页的预览')
        self.setGeometry(geom)
        if self.station:
            # Keep the active settings row visible through the life-size footprint.
            hole=geom.intersected(anchor.adjusted(-6,-4,6,4))
            if hole.isEmpty():self.clearMask()
            else:
                local=hole.translated(-geom.topLeft()).intersected(self.rect().adjusted(2,2,-2,-2))
                self.setMask(G.QRegion(self.rect()).subtracted(G.QRegion(local)))
        self.canvas.update()
        if page=='fences:topbar' and not self._cover_bar(True):
            self.stop();return
        if new:self.show();self.raise_()
        if pinned:self.timeout.stop()
        elif interaction:
            self.timeout.start(max(2200,int(values.get('settingDelay',0))+1100 if active=='settingDelay' else 0))
