"""Light native settings vocabulary, inspired by the NextKde reference layout."""
import math
import re
from PyQt5 import QtCore,QtGui,QtWidgets
from ui_tokens import widget_colors, RADII
import effects_policy

COLORS={'overview':'#5e70dd','fences':'#aa5ae3','panel':'#328bf0','launcher':'#fa9b37','ai':'#8067dc','input':'#45b8d1','space':'#32ad9a','peony':'#4d9adc','integration':'#42bc78'}
DESCRIPTIONS={'panel:material':'挑选材质，让任务栏融入桌面。','panel:layout':'调整图标、托盘与任务栏布局。','panel:effects':'设置窗口的运动方式。','fences:appearance':'透明、光感与可读性，找到适合你的平衡。','ai:general':'模型、截图与对话，都在这里。','input:general':'字体、候选词与输入体验。','space:general':'管理本地知识库与检索偏好。','peony:general':'让文件管理更顺手。'}
STYLE='''
QMainWindow,QWidget#body{background:transparent;color:#20232b;}
QWidget{font-family:"Noto Sans CJK SC","Noto Sans";font-size:13px;}
QFrame#sidebar{background:#f1f2f5;border:0;border-top-left-radius:12px;border-bottom-left-radius:12px;}
QLabel{background:transparent;color:#232833;}
QLabel#integratedBrand{font-size:16px;font-weight:500;}
QToolButton[windowControl="true"]{background:transparent;border:0;border-radius:%(control)spx;padding:0;}
QToolButton[windowControl="true"]:hover{background:#e1e4e9;}
QLabel#brand{font-size:27px;font-weight:700;}
QLabel#title{font-size:27px;font-weight:700;}
QLabel#subtitle,QLabel[note="true"]{color:#7a808a;}
QLabel[section="true"]{font-size:12px;font-weight:600;color:#7c818b;padding:4px 0;}
QListWidget#navigation{background:#fff;border:0;border-radius:%(card)spx;outline:0;padding:6px;}
QListWidget#navigation::item{border:0;border-radius:%(item)spx;}
QLineEdit#search{background:#e3e5eb;border:0;border-radius:%(control)spx;padding:8px 11px;}
QFrame[card="true"]{background:#fff;border:1px solid #dce0e6;border-radius:%(card)spx;}
QLineEdit,QComboBox,QPlainTextEdit,QListWidget{background:#f5f6f9;color:#262b34;border:1px solid #e1e5ec;border-radius:%(control)spx;padding:6px;selection-background-color:#d3e6ff;selection-color:#214e89;}
QLineEdit:focus,QComboBox:focus,QPlainTextEdit:focus{border-color:#7bb2fa;border-radius:%(control)spx;}
QComboBox{min-height:21px;padding-right:25px;}
QComboBox::drop-down{border:0;width:24px;}
QComboBox QAbstractItemView{background:#fff;color:#262b34;selection-background-color:#e0ecff;border:0;padding:5px;}
QPushButton{background:#f2f4f8;color:#416086;border:1px solid #dce3ed;border-radius:%(control)spx;padding:7px 12px;}
QPushButton:focus{border-radius:%(control)spx;}
QPushButton:hover{background:#e7effb;border-color:#b4ccec;}
QPushButton:pressed,QPushButton:checked{background:#c6dcf8;border-color:#7eaddf;padding:8px 11px 6px 13px;}
QPushButton:disabled{color:#a1a7b0;border-color:#e5e8ee;background:#f6f7fa;}
QPushButton[primary="true"]{background:#348ff6;color:#fff;border:1px solid #348ff6;}
QPushButton[primary="true"]:hover{background:#2682e9;border-color:#2682e9;}
QPushButton[primary="true"]:pressed{background:#1763be;border-color:#125299;padding:8px 11px 6px 13px;}
QPushButton[primary="true"]:disabled{background:#b3cbe6;color:#f8fbff;border-color:#b3cbe6;}
QSlider::groove:horizontal{height:5px;background:#d8dce3;border-radius:2px;}
QSlider::sub-page:horizontal{background:#63a8ff;border-radius:2px;}
QSlider::handle:horizontal{width:19px;margin:-5px 0;background:#eaf2fc;border:1px solid #a7bbd3;border-radius:%(control)spx;}
QScrollArea{background:transparent;border:0;}
QScrollBar:vertical{width:6px;background:transparent;margin:4px 0;}
QScrollBar::handle:vertical{background:#c2c7d0;min-height:35px;border-radius:3px;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}
QToolTip{color:#35455c;background:#f8faff;border:1px solid #c6d3e3;padding:7px;}
''' % RADII

def icon(module,size=24):
    pixmap=QtGui.QPixmap(size*2,size*2);pixmap.fill(QtCore.Qt.transparent)
    p=QtGui.QPainter(pixmap);p.setRenderHint(QtGui.QPainter.Antialiasing);p.scale(size/24*2,size/24*2)
    p.setPen(QtCore.Qt.NoPen);p.setBrush(QtGui.QColor(COLORS.get(module,'#64a1dc')));p.drawRoundedRect(QtCore.QRectF(1,1,22,22),7,7)
    p.setPen(QtGui.QPen(QtCore.Qt.white,1.35,QtCore.Qt.SolidLine,QtCore.Qt.RoundCap,QtCore.Qt.RoundJoin));p.setBrush(QtCore.Qt.NoBrush)
    if module in ('fences','launcher'):
        for x,y in ((7,7),(13,7),(7,13),(13,13)):p.drawRoundedRect(QtCore.QRectF(x,y,4,4),.8,.8)
    elif module=='panel':
        p.drawRoundedRect(QtCore.QRectF(5,8,14,8),2,2)
        for x in (8,12,16):p.drawLine(x,11,x,13)
    elif module=='ai':
        path=QtGui.QPainterPath();path.moveTo(12,5);path.lineTo(14,10);path.lineTo(19,12);path.lineTo(14,14);path.lineTo(12,19);path.lineTo(10,14);path.lineTo(5,12);path.lineTo(10,10);path.closeSubpath();p.drawPath(path)
    elif module=='input':
        font=p.font();font.setPixelSize(13);font.setBold(True);p.setFont(font);p.drawText(QtCore.QRectF(1,0,22,23),QtCore.Qt.AlignCenter,'文')
    elif module=='peony':
        path=QtGui.QPainterPath();path.moveTo(5,8);path.lineTo(10,8);path.lineTo(12,10);path.lineTo(19,10);path.lineTo(19,17);path.lineTo(5,17);path.closeSubpath();p.drawPath(path)
    elif module=='space':
        p.drawRoundedRect(QtCore.QRectF(7,5,11,13),1,1);p.drawLine(5,8,5,20);p.drawLine(5,20,15,20);p.drawLine(10,9,15,9);p.drawLine(10,12,15,12)
    elif module=='integration':p.drawLine(6,12,10,16);p.drawLine(10,16,18,7)
    else:
        p.drawRoundedRect(QtCore.QRectF(5,5,14,14),2,2);p.drawLine(9,8,9,16);p.drawLine(12,12,12,16);p.drawLine(15,10,15,16)
    p.end();pixmap.setDevicePixelRatio(2);return QtGui.QIcon(pixmap)

class _KeyboardCue:
    """Keep keyboard focus visible without outlining a mouse selection."""
    _keyboard_focus = False

    def focusInEvent(self,event):
        if event.reason() not in (QtCore.Qt.ActiveWindowFocusReason,QtCore.Qt.PopupFocusReason):
            self._keyboard_focus = event.reason() in (QtCore.Qt.TabFocusReason,
                QtCore.Qt.BacktabFocusReason,QtCore.Qt.ShortcutFocusReason)
        super().focusInEvent(event)

    def _cue(self,visible):
        if self._keyboard_focus != visible:
            self._keyboard_focus = visible
            target = self.viewport() if isinstance(self,QtWidgets.QAbstractItemView) else self
            target.update()

    def mousePressEvent(self,event):
        self._cue(False)
        super().mousePressEvent(event)

    def keyPressEvent(self,event):
        self._cue(True)
        super().keyPressEvent(event)


class NavigationDelegate(QtWidgets.QStyledItemDelegate):
    def sizeHint(self,option,index):
        width=option.widget.viewport().width() if isinstance(option.widget,QtWidgets.QAbstractItemView) else 180
        font=QtGui.QFont(option.font);font.setBold(True);metrics=QtGui.QFontMetrics(font)
        extra=16 if index.data(QtCore.Qt.UserRole+4)==2 else 0
        available=max(40,width-4-10-31-extra-(17 if index.data(QtCore.Qt.UserRole+2) or index.data(QtCore.Qt.UserRole+5) else 8)-1)
        bounds=metrics.boundingRect(QtCore.QRect(0,0,available,10000),QtCore.Qt.TextWordWrap,navigation_text(index.data()))
        return QtCore.QSize(140,max(32 if index.data(QtCore.Qt.UserRole+1) else 36,metrics.height()+14,bounds.height()+12))
    def paint(self,painter,option,index):
        painter.save();painter.setRenderHint(QtGui.QPainter.Antialiasing)
        rect=option.rect.adjusted(2,2,-2,-2);key=index.data(QtCore.Qt.UserRole) or '';module=key.split(':')[0];child=index.data(QtCore.Qt.UserRole+1);group=index.data(QtCore.Qt.UserRole+2) or index.data(QtCore.Qt.UserRole+5)
        selected=bool(option.state&QtWidgets.QStyle.State_Selected);hover=bool(option.state&QtWidgets.QStyle.State_MouseOver)
        colors = widget_colors(option.widget)
        view=option.widget
        if view is not None and not isinstance(view,LiquidNavList):
            view=view.parentWidget()
        skip=isinstance(view,LiquidNavList) and view.animating_selection()
        if (selected and not skip) or (hover and not selected):
            painter.setPen(QtCore.Qt.NoPen)
            painter.setBrush(QtGui.QColor(colors['selected' if selected and not skip else 'hover']))
            painter.drawRoundedRect(rect, 10, 10)
        if (option.state & QtWidgets.QStyle.State_HasFocus and not skip
                and getattr(view,'_keyboard_focus',False)):
            painter.setPen(QtCore.Qt.NoPen)
            painter.setBrush(QtGui.QColor(colors['selectedText']))
            painter.drawRoundedRect(QtCore.QRectF(rect.left()+4,rect.center().y()-7,2.5,14),1.25,1.25)
        left=rect.left()+10
        if not child:icon(module).paint(painter,QtCore.QRect(left,rect.center().y()-11,22,22));left+=31
        else:left+=46 if index.data(QtCore.Qt.UserRole+4)==2 else 30
        text=navigation_text(index.data())
        font=option.font;font.setBold(selected);painter.setFont(font);painter.setPen(QtGui.QColor(colors['selectedText' if selected else 'text']))
        painter.drawText(QtCore.QRect(left,rect.top(),rect.right()-left-(17 if group else 8),rect.height()),QtCore.Qt.AlignVCenter|QtCore.Qt.TextWordWrap,text)
        if group:
            painter.setPen(QtGui.QPen(QtGui.QColor(colors['secondary']),1.3));x=rect.right()-11;y=rect.center().y()
            if str(index.data()).startswith('▾'):painter.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(x-3,y-2),QtCore.QPointF(x,y+1),QtCore.QPointF(x+3,y-2)]))
            else:painter.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(x-2,y-3),QtCore.QPointF(x+1,y),QtCore.QPointF(x-2,y+3)]))
        painter.restore()

class LiquidNavList(_KeyboardCue,QtWidgets.QListWidget):
    """Crisp gliding selection pill; idle frames keep the static selected fill."""
    morphFinished = QtCore.pyqtSignal()
    def __init__(self,parent=None):
        super().__init__(parent)
        self._motion=None;self._active=False;self._t=0.;self._start=QtCore.QRectF();self._end=QtCore.QRectF()
        self.currentItemChanged.connect(self._morph)
        self.verticalScrollBar().valueChanged.connect(self._stop_morph)
        self.horizontalScrollBar().valueChanged.connect(self._stop_morph)
    def animating_selection(self):
        return self._active
    def _ensure_motion(self):
        if self._motion is not None:return
        self._motion=QtCore.QTimeLine(115,self);self._motion.setUpdateInterval(16)
        self._motion.setEasingCurve(QtCore.QEasingCurve.OutCubic)
        self._motion.valueChanged.connect(self._frame);self._motion.finished.connect(self._stop_morph)
    def _morph(self,current,previous):
        if (not self.isVisible() or previous is None or current is None
                or previous is current or effects_policy.reduced_motion()):
            self._stop_morph();return
        start=self.visualItemRect(previous).adjusted(2,2,-2,-2)
        end=self.visualItemRect(current).adjusted(2,2,-2,-2)
        if not start.isValid() or not end.isValid():
            self._stop_morph();return
        self._ensure_motion();self._motion.stop()
        self._start,self._end=QtCore.QRectF(start),QtCore.QRectF(end)
        self._t=0.;self._active=True
        scale=effects_policy.motion_scale()
        self._motion.setDuration(max(1,round(115*max(scale,.01))))
        blocker=QtCore.QSignalBlocker(self._motion);self._motion.setCurrentTime(0);del blocker
        self._motion.start();self.viewport().update()
    def _frame(self,value):
        if effects_policy.reduced_motion():
            self._stop_morph();return
        self._t=float(value);self.viewport().update()
    def _stop_morph(self,*unused):
        if self._motion:self._motion.stop()
        was=self._active;self._active=False;self._t=0.
        if was:
            self.viewport().update()
            self.morphFinished.emit()
    def hideEvent(self,event):
        self._stop_morph();super().hideEvent(event)
    def paintEvent(self,event):
        if self._active:self._paint_pill()
        super().paintEvent(event)
    def _paint_pill(self):
        t=self._t;clamped=max(0.,min(1.,t));start,end=self._start,self._end
        rect=QtCore.QRectF(start.x()+(end.x()-start.x())*t,start.y()+(end.y()-start.y())*t,
                           start.width()+(end.width()-start.width())*t,start.height()+(end.height()-start.height())*t)
        if 0.<clamped<1.:
            k=math.sin(math.pi*clamped);rect.adjust(1.0*k,-1.5*k,-1.0*k,1.5*k)
        colors=widget_colors(self)
        p=QtGui.QPainter(self.viewport());p.setRenderHint(QtGui.QPainter.Antialiasing)
        p.setPen(QtCore.Qt.NoPen);p.setBrush(QtGui.QColor(colors['selected']));p.drawRoundedRect(rect,10,10)
        highlight=QtGui.QLinearGradient(rect.topLeft(),QtCore.QPointF(rect.left(),rect.top()+rect.height()*.55))
        highlight.setColorAt(0.,QtGui.QColor(255,255,255,95));highlight.setColorAt(1.,QtGui.QColor(255,255,255,0))
        p.setPen(QtGui.QPen(QtGui.QBrush(highlight),1.15));p.setBrush(QtCore.Qt.NoBrush)
        p.drawRoundedRect(rect.adjusted(.6,.6,-.6,-.6),9.2,9.2);p.end()

class Switch(_KeyboardCue,QtWidgets.QCheckBox):
    def __init__(self,text='',parent=None):
        super().__init__(text,parent);self.setAccessibleName(text);self.setCursor(QtCore.Qt.PointingHandCursor);self.setFixedSize(48,32)
        self._pos=1. if self.isChecked() else 0.;self._motion=None;self._start_pos=self._pos;self._target_pos=self._pos
        self.toggled.connect(self._on_toggled)
    def sizeHint(self):return QtCore.QSize(48,32)
    def hitButton(self,position):return self.rect().contains(position)
    def setChecked(self,checked):
        super().setChecked(checked)
        if self.signalsBlocked():
            if self._motion:self._motion.stop()
            self._pos=1. if self.isChecked() else 0.;self.update()
    def setCheckState(self,state):
        super().setCheckState(state)
        if self.signalsBlocked():
            if self._motion:self._motion.stop()
            self._pos=1. if self.isChecked() else 0.;self.update()
    def _ensure_motion(self):
        if self._motion is not None:return
        self._motion=QtCore.QTimeLine(165,self);self._motion.setUpdateInterval(16)
        curve=QtCore.QEasingCurve(QtCore.QEasingCurve.OutBack);curve.setOvershoot(.85)
        self._motion.setEasingCurve(curve)
        self._motion.valueChanged.connect(self._frame);self._motion.finished.connect(self._snap_rest)
    def _on_toggled(self,checked):
        target=1. if checked else 0.
        if self.isVisible() and not effects_policy.reduced_motion():self._animate_to(target)
        else:
            if self._motion:self._motion.stop()
            self._pos=target;self.update()
    def _animate_to(self,target):
        self._ensure_motion();self._motion.stop()
        if abs(target-self._pos)<.001:
            self._pos=target;self.update();return
        self._start_pos,self._target_pos=self._pos,target
        scale=effects_policy.motion_scale()
        self._motion.setDuration(max(1,round(165*max(scale,.01))))
        blocker=QtCore.QSignalBlocker(self._motion);self._motion.setCurrentTime(0);del blocker
        self._motion.start()
    def _frame(self,value):
        self._pos=self._start_pos+(self._target_pos-self._start_pos)*float(value);self.update()
    def _snap_rest(self):
        self._pos=1. if self.isChecked() else 0.;self.update()
    def hideEvent(self,event):
        if self._motion:self._motion.stop()
        self._pos=1. if self.isChecked() else 0.;super().hideEvent(event)
    def paintEvent(self,event):
        if not (self._motion and self._motion.state()==QtCore.QTimeLine.Running):
            self._pos=1. if self.isChecked() else 0.
        p=QtGui.QPainter(self);p.setRenderHint(QtGui.QPainter.Antialiasing)
        colors=widget_colors(self);t=max(0.,min(1.,self._pos))
        off=QtGui.QColor(colors['switchOff']);on=QtGui.QColor(colors['accent'])
        fill=QtGui.QColor(round(off.red()+(on.red()-off.red())*t),round(off.green()+(on.green()-off.green())*t),round(off.blue()+(on.blue()-off.blue())*t))
        rect=QtCore.QRectF(5,(self.height()-22)/2,38,22);p.setPen(QtCore.Qt.NoPen);p.setOpacity(1 if self.isEnabled() else .45)
        p.setBrush(fill);p.drawRoundedRect(rect,11,11)
        inner_left=rect.left()+2;inner_right=rect.right()-2
        width=min(18.+4.5*math.sin(math.pi*t),inner_right-inner_left)
        center=rect.left()+11+16*self._pos
        left=center-width/2
        if left<inner_left:left=inner_left
        if left+width>inner_right:left=inner_right-width
        thumb=QtCore.QRectF(left,rect.top()+2,width,18)
        p.setBrush(QtGui.QColor(colors['switchThumb']));p.drawEllipse(thumb)
        highlight=QtGui.QLinearGradient(thumb.topLeft(),QtCore.QPointF(thumb.left(),thumb.top()+thumb.height()*.6))
        highlight.setColorAt(0.,QtGui.QColor(255,255,255,110));highlight.setColorAt(1.,QtGui.QColor(255,255,255,0))
        p.setBrush(QtGui.QBrush(highlight));p.drawEllipse(thumb.adjusted(1.2,1.1,-1.2,-4.5))
        if self.hasFocus() and self._keyboard_focus:
            p.setPen(QtCore.Qt.NoPen);p.setBrush(QtGui.QColor(colors['selectedText']))
            p.drawRoundedRect(QtCore.QRectF(rect.center().x()-7,rect.bottom()+2,14,2),1,1)

class MaterialPreview(QtWidgets.QAbstractButton):
    def __init__(self,label,variant,parent=None):
        super().__init__(parent);self.setText(label);self.variant=variant;self.setCheckable(True);self.setCursor(QtCore.Qt.PointingHandCursor);self.setMinimumSize(105,184);self.setSizePolicy(QtWidgets.QSizePolicy.Expanding,QtWidgets.QSizePolicy.Fixed)
    def sizeHint(self):return QtCore.QSize(210,190)
    def paintEvent(self,event):
        p=QtGui.QPainter(self);p.setRenderHints(QtGui.QPainter.Antialiasing|QtGui.QPainter.TextAntialiasing)
        rect=QtCore.QRectF(self.rect()).adjusted(1,1,-1,-1);p.setPen(QtGui.QPen(QtGui.QColor('#3896ff' if self.isChecked() else '#e9ebf0'),2 if self.isChecked() else 1));p.setBrush(QtGui.QColor('#f2f3f6'));p.drawRoundedRect(rect,19,19)
        area=rect.adjusted(12,12,-12,-67);preview_scene(p,area,self.variant)
        font=p.font();font.setPixelSize(14);font.setBold(True);p.setFont(font);p.setPen(QtGui.QColor('#252a34'));p.drawText(QtCore.QRectF(14,rect.bottom()-54,rect.width()-28,23),QtCore.Qt.AlignVCenter,self.text())
        font.setPixelSize(11);font.setBold(False);p.setFont(font);p.setPen(QtGui.QColor('#7e8692'));desc={'liquid':'轻透折射 · 自然光感','soft':'柔和反光 · 舒适阅读','frosted':'细腻磨砂 · 稳定对比'}.get(self.variant,'你的桌面 · 统一外观');p.drawText(QtCore.QRectF(14,rect.bottom()-30,rect.width()-28,18),QtCore.Qt.AlignVCenter,p.fontMetrics().elidedText(desc,QtCore.Qt.ElideRight,int(rect.width()-28)))
        if self.isChecked():p.setBrush(QtGui.QColor('#3596ff'));p.setPen(QtCore.Qt.NoPen);p.drawEllipse(QtCore.QPointF(rect.right()-20,rect.bottom()-44),7,7);p.setPen(QtGui.QPen(QtCore.Qt.white,1.5));p.drawLine(QtCore.QPointF(rect.right()-23,rect.bottom()-44),QtCore.QPointF(rect.right()-21,rect.bottom()-42));p.drawLine(QtCore.QPointF(rect.right()-21,rect.bottom()-42),QtCore.QPointF(rect.right()-17,rect.bottom()-47))

def preview_scene(p,area,variant='liquid'):
    p.save();path=QtGui.QPainterPath();path.addRoundedRect(area,10,10);p.setClipPath(path)
    gradient=QtGui.QLinearGradient(area.topLeft(),area.bottomRight());palette={'liquid':('#a4c8e6','#b39bce'),'soft':('#b7dbd0','#b7c9e5'),'frosted':('#c6d5df','#a0b5d0')};a,b=palette.get(variant,palette['liquid']);gradient.setColorAt(0,QtGui.QColor(a));gradient.setColorAt(1,QtGui.QColor(b));p.fillRect(area,gradient)
    w=area.width();h=area.height();window=QtCore.QRectF(area.left()+w*.10,area.top()+h*.17,w*.74,h*.57)
    p.setPen(QtGui.QPen(QtGui.QColor(255,255,255,125),1));p.setBrush(QtGui.QColor(255,255,255,100 if variant=='liquid' else 170 if variant=='soft' else 210));p.drawRoundedRect(window,7,7)
    for i,color in enumerate(('#ff8c92','#f1cd82','#89c9b6')):p.setPen(QtCore.Qt.NoPen);p.setBrush(QtGui.QColor(color));p.drawEllipse(QtCore.QPointF(window.left()+8+i*7,window.top()+8),2.2,2.2)
    p.setBrush(QtGui.QColor(92,112,145,70));p.drawRoundedRect(QtCore.QRectF(window.left()+8,window.top()+19,window.width()*.24,window.height()-26),4,4)
    for i in range(3):p.drawRoundedRect(QtCore.QRectF(window.left()+window.width()*.37,window.top()+21+i*7,window.width()*(.44-i*.07),3),1.5,1.5)
    dock=QtCore.QRectF(area.left()+w*.19,area.top()+h*.77,w*.65,h*.17);p.setBrush(QtGui.QColor(255,255,255,130));p.setPen(QtGui.QPen(QtGui.QColor(255,255,255,180),.8));p.drawRoundedRect(dock,7,7)
    side=min(h*.11,w*.075)
    for i,color in enumerate(('#5cafff','#ffb668','#88c1a0','#9d8acb','#69bfd1')):p.setPen(QtCore.Qt.NoPen);p.setBrush(QtGui.QColor(color));p.drawRoundedRect(QtCore.QRectF(dock.left()+6+i*(dock.width()-12)/5,dock.center().y()-side/2,side,side),3,3)
    p.restore()

class DesktopPreview(QtWidgets.QWidget):
    def __init__(self,title='你的桌面，井然有序',subtitle='Kylin-LQUI',parent=None):super().__init__(parent);self.title=title;self.subtitle=subtitle;self.setMinimumHeight(146);self.setMaximumHeight(146)
    def paintEvent(self,event):
        p=QtGui.QPainter(self);p.setRenderHint(QtGui.QPainter.Antialiasing);rect=QtCore.QRectF(self.rect()).adjusted(1,1,-1,-1);p.setPen(QtGui.QPen(QtGui.QColor('#dce2ed'),1));p.setBrush(QtGui.QColor('#f8faff'));p.drawRoundedRect(rect,20,20)
        area=QtCore.QRectF(rect.right()-rect.width()*.42,13,rect.width()*.39,120);preview_scene(p,area)
        p.setPen(QtGui.QColor('#2b405d'));font=p.font();font.setPixelSize(19);font.setBold(True);p.setFont(font);p.drawText(QtCore.QRectF(22,36,rect.width()*.53,33),QtCore.Qt.AlignVCenter,p.fontMetrics().elidedText(self.title,QtCore.Qt.ElideRight,int(rect.width()*.52)))
        font.setPixelSize(12);font.setBold(False);p.setFont(font);p.setPen(QtGui.QColor('#7b8da5'));p.drawText(QtCore.QRectF(22,76,rect.width()*.53,28),QtCore.Qt.AlignVCenter,self.subtitle)

class DragHeader(QtWidgets.QWidget):
    def mousePressEvent(self,event):
        if event.button()==QtCore.Qt.LeftButton:self.offset=event.globalPos()-self.window().frameGeometry().topLeft();event.accept()
    def mouseMoveEvent(self,event):
        if event.buttons()&QtCore.Qt.LeftButton and hasattr(self,'offset') and not self.window().isMaximized():self.window().move(event.globalPos()-self.offset)
    def mouseDoubleClickEvent(self,event):
        if event.button()==QtCore.Qt.LeftButton:self.window().showNormal() if self.window().isMaximized() else self.window().showMaximized()

class ImagePreview(QtWidgets.QWidget):
    def __init__(self,data='',parent=None):
        super().__init__(parent);self.setMinimumWidth(0);self.setFixedHeight(150);self.setSizePolicy(QtWidgets.QSizePolicy.Ignored,QtWidgets.QSizePolicy.Fixed);self.set_data(data)
    def set_data(self,data):
        self.image=QtGui.QPixmap();self.image.loadFromData(QtCore.QByteArray.fromBase64(str(data).encode()));self.update()
    def paintEvent(self,event):
        if self.image.isNull():return
        p=QtGui.QPainter(self);p.setRenderHint(QtGui.QPainter.SmoothPixmapTransform);size=self.image.size().scaled(self.size(),QtCore.Qt.KeepAspectRatio);p.drawPixmap(QtCore.QRect(QtCore.QPoint(0,(self.height()-size.height())//2),size),self.image)

def navigation_text(value):
    return re.sub(r'^[▸▾◈▰▦✦文◇▣]\s+', '', str(value or '').strip())

class FlowLayout(QtWidgets.QLayout):
    def __init__(self,parent=None):super().__init__(parent);self.items=[];self.setContentsMargins(0,0,0,0);self.setSpacing(8)
    def addItem(self,item):self.items.append(item)
    def count(self):return len(self.items)
    def itemAt(self,index):return self.items[index] if 0<=index<len(self.items) else None
    def takeAt(self,index):return self.items.pop(index) if 0<=index<len(self.items) else None
    def expandingDirections(self):return QtCore.Qt.Orientations(0)
    def hasHeightForWidth(self):return True
    def heightForWidth(self,width):return self.arrange(QtCore.QRect(0,0,width,0),False)
    def sizeHint(self):return self.minimumSize()
    def minimumSize(self):
        size=QtCore.QSize()
        for item in self.items:
            if not item.widget().isHidden():size=size.expandedTo(item.minimumSize())
        left,top,right,bottom=self.getContentsMargins()
        return size+QtCore.QSize(left+right,top+bottom)
    def setGeometry(self,rect):super().setGeometry(rect);self.arrange(rect,True)
    def arrange(self,rect,place):
        left,top,right,bottom=self.getContentsMargins();outer_y=rect.y()
        rect=rect.adjusted(left,top,-right,-bottom)
        x=rect.x();y=rect.y();height=0
        for item in self.items:
            if item.widget().isHidden():continue
            size=item.sizeHint()
            if size.width()>rect.width():
                size.setWidth(max(1,rect.width()))
                if item.hasHeightForWidth():size.setHeight(item.heightForWidth(size.width()))
            next_x=x+size.width()
            if next_x>rect.right()+1 and x>rect.x():x=rect.x();y+=height+self.spacing();height=0
            if place:item.setGeometry(QtCore.QRect(QtCore.QPoint(x,y),size))
            x+=size.width()+self.spacing();height=max(height,size.height())
        return y+height-outer_y+bottom


class WindowHeader(DragHeader):
    """One client-side header, with standard Qt/system window-control glyphs."""
    def __init__(self,window,search):
        super().__init__(window);self.setObjectName('integratedWindowHeader');self.setFixedHeight(48)
        row=QtWidgets.QHBoxLayout(self);row.setContentsMargins(12,0,8,0);row.setSpacing(4)
        logo=QtWidgets.QLabel();logo.setPixmap(window.windowIcon().pixmap(22,22));row.addWidget(logo)
        brand=QtWidgets.QLabel('Kylin-LQUI 设置');brand.setObjectName('integratedBrand');row.addWidget(brand)
        home = QtWidgets.QToolButton()
        home.setProperty('windowControl', True)
        home.setFixedSize(34, 32)
        home.setToolTip('总览')
        home.clicked.connect(lambda: window.open_page('overview'))
        row.addWidget(home)
        self.controls = {'home': home}

        row.addStretch()
        search.setMaximumWidth(360)
        search.setMinimumWidth(120)
        row.addWidget(search, 2)
        row.addStretch()
        self.theme_button = QtWidgets.QToolButton()
        self.theme_button.setObjectName('themeToggle')
        # Mouse activation should leave an in-progress field edit focused.
        self.theme_button.setFocusPolicy(QtCore.Qt.TabFocus)
        self.theme_button.setCursor(QtCore.Qt.PointingHandCursor)
        row.addWidget(self.theme_button)

        def toggle_maximized():
            if window.isMaximized():
                window.showNormal()
            else:
                window.showMaximized()

        for name, label, callback in [('minimize', '最小化', window.showMinimized),
                                      ('maximize', '最大化 / 还原', toggle_maximized),
                                      ('close', '关闭', window.close)]:
            button = QtWidgets.QToolButton()
            button.setObjectName('window_' + name)
            button.setProperty('windowControl', True)
            button.setIconSize(QtCore.QSize(17, 17))
            button.setFixedSize(32, 32)
            button.setToolTip(label)
            button.clicked.connect(callback)
            row.addWidget(button)
            self.controls[name] = button
        window.installEventFilter(self)
    def update_theme(self, theme, ink):
        self.symbol_color = ink
        for name, button in self.controls.items():
            symbol = 'restore' if name == 'maximize' and self.window().isMaximized() else name
            button.setIcon(window_symbol(symbol, ink))
        target = '浅色简约' if theme == 'dark' else '深色液态'
        action = '切换到' + target
        self.theme_button.setText(target)
        self.theme_button.setAccessibleName(action)
        self.theme_button.setToolTip(action)
        self.theme_button.setProperty('helpText', action)

    def eventFilter(self,obj,event):
        if event.type()==QtCore.QEvent.WindowStateChange:
            symbol = 'restore' if self.window().isMaximized() else 'maximize'
            self.controls['maximize'].setIcon(window_symbol(symbol, self.symbol_color))
        return super().eventFilter(obj,event)


def window_symbol(name, color='#30343b'):
    pixmap=QtGui.QPixmap(36,36);pixmap.fill(QtCore.Qt.transparent);p=QtGui.QPainter(pixmap);p.setRenderHint(QtGui.QPainter.Antialiasing);p.scale(2,2);p.setPen(QtGui.QPen(QtGui.QColor(color),1.1,QtCore.Qt.SolidLine,QtCore.Qt.RoundCap,QtCore.Qt.RoundJoin));p.setBrush(QtCore.Qt.NoBrush)
    if name=='close':p.drawLine(4,4,14,14);p.drawLine(14,4,4,14)
    elif name=='minimize':p.drawLine(4,10,14,10)
    elif name=='maximize':p.drawRoundedRect(QtCore.QRectF(3.5,3.5,11,11),1,1)
    elif name=='restore':p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(6,4),QtCore.QPointF(6,2),QtCore.QPointF(16,2),QtCore.QPointF(16,12),QtCore.QPointF(14,12)]));p.drawRect(QtCore.QRectF(3,5,10,10))
    else:p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(2,8),QtCore.QPointF(9,2),QtCore.QPointF(16,8)]));p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(4,7),QtCore.QPointF(4,15),QtCore.QPointF(7,15),QtCore.QPointF(7,11),QtCore.QPointF(11,11),QtCore.QPointF(11,15),QtCore.QPointF(14,15),QtCore.QPointF(14,7)]))
    p.end();pixmap.setDevicePixelRatio(2);return QtGui.QIcon(pixmap)
