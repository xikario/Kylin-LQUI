"""Cached backdrop cards: one capture per opening, no animated blur or timer."""
from PyQt5 import QtCore,QtGui,QtWidgets
import effects_policy,popup_style

def surface_ink(widget=None,light='#142230',dark='#e6edf7'):
    """Ink for glyphs on dual-tone glass; reads the window `lightSurface` property."""
    if widget is not None:
        window=widget.window() if hasattr(widget,'window') else None
        if bool(widget.property('lightSurface')) or (window is not None and bool(window.property('lightSurface'))):
            return light
    return dark

def glyph(name,color=None,size=22,widget=None):
    """Line icon drawn as a vector at whatever device size Qt asks for.

    `size` is kept for callers; it no longer fixes a bitmap. A fixed 2x bitmap
    was resampled on 125%/150% screens and looked soft and stepped.
    """
    if color is None:color=surface_ink(widget)
    return QtGui.QIcon(_GlyphEngine(name,color))

def _draw_glyph(p,name,color):
    # Draws in a 24x24 design box; the caller sets the transform.
    p.setPen(QtGui.QPen(QtGui.QColor(color),1.7,QtCore.Qt.SolidLine,QtCore.Qt.RoundCap,QtCore.Qt.RoundJoin));p.setBrush(QtCore.Qt.NoBrush)
    if name=='wifi':
        for radius in (10,6.8,3.6):p.drawArc(QtCore.QRectF(12-radius,20-radius,radius*2,radius*2),45*16,90*16)
        p.setBrush(QtGui.QColor(color));p.drawEllipse(QtCore.QPointF(12,19),.8,.8)
    elif name=='lock':
        p.drawRoundedRect(QtCore.QRectF(5,10,14,11),2.5,2.5)
        p.drawArc(QtCore.QRectF(8,3,8,9),0,180*16)
        p.drawLine(8,7,8,10);p.drawLine(16,7,16,10);p.drawLine(12,14,12,17)
    elif name in ('eye','eye-off'):
        path=QtGui.QPainterPath(QtCore.QPointF(2,12))
        path.cubicTo(7,3,17,3,22,12);path.cubicTo(17,21,7,21,2,12)
        p.drawPath(path);p.drawEllipse(QtCore.QPointF(12,12),3,3)
        if name=='eye-off':p.drawLine(4,4,20,20)
    elif name=='bluetooth':
        p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(11,2),QtCore.QPointF(18,7),QtCore.QPointF(6,17)]));p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(6,7),QtCore.QPointF(18,17),QtCore.QPointF(11,22),QtCore.QPointF(11,2)]))
    elif name in ('sound','muted'):
        p.drawPolygon(QtGui.QPolygonF([QtCore.QPointF(3,9),QtCore.QPointF(7,9),QtCore.QPointF(12,5),QtCore.QPointF(12,19),QtCore.QPointF(7,15),QtCore.QPointF(3,15)]))
        if name=='muted':p.drawLine(16,9,21,15);p.drawLine(21,9,16,15)
        else:p.drawArc(QtCore.QRectF(9,6,11,12),-60*16,120*16);p.drawArc(QtCore.QRectF(7,3,17,18),-55*16,110*16)
    elif name in ('microphone','microphone-muted'):
        p.drawRoundedRect(QtCore.QRectF(9,2,6,12),3,3);p.drawArc(QtCore.QRectF(6,7,12,12),180*16,180*16);p.drawLine(12,19,12,22);p.drawLine(8,22,16,22)
        if name=='microphone-muted':p.drawLine(4,3,20,21)
    elif name=='sun':
        p.drawEllipse(QtCore.QRectF(8,8,8,8))
        for i in range(8):p.save();p.translate(12,12);p.rotate(45*i);p.drawLine(0,-8,0,-10);p.restore()
    elif name=='power':p.drawArc(QtCore.QRectF(4,4,16,16),130*16,280*16);p.drawLine(12,2,12,11)
    elif name=='display':p.drawRoundedRect(QtCore.QRectF(3,4,18,13),2,2);p.drawLine(12,17,12,21);p.drawLine(7,21,17,21)
    elif name=='bell':
        path=QtGui.QPainterPath();path.moveTo(5,17);path.lineTo(6,14);path.lineTo(6,10);path.cubicTo(6,3,18,3,18,10);path.lineTo(18,14);path.lineTo(20,17);path.closeSubpath();p.drawPath(path);p.drawArc(QtCore.QRectF(9,17,6,5),180*16,180*16)
    elif name=='music':p.drawLine(10,5,10,18);p.drawLine(10,5,20,3);p.drawLine(20,3,20,16);p.drawEllipse(QtCore.QRectF(4,16,6,4));p.drawEllipse(QtCore.QRectF(14,14,6,4))
    elif name=='battery':p.drawRoundedRect(QtCore.QRectF(2,7,18,10),2,2);p.drawLine(22,10,22,14);p.setBrush(QtGui.QColor(color));p.drawRect(QtCore.QRectF(5,10,10,4))
    elif name=='calendar':p.drawRoundedRect(QtCore.QRectF(3,5,18,17),2,2);p.drawLine(3,10,21,10);p.drawLine(8,2,8,7);p.drawLine(16,2,16,7)
    elif name in ('next','previous'):
        if name=='previous':p.translate(24,0);p.scale(-1,1)
        p.setBrush(QtGui.QColor(color));p.drawPolygon(QtGui.QPolygonF([QtCore.QPointF(6,5),QtCore.QPointF(16,12),QtCore.QPointF(6,19)]));p.drawLine(18,5,18,19)
    elif name=='pause':p.drawLine(9,6,9,18);p.drawLine(15,6,15,18)
    elif name=='play':p.setBrush(QtGui.QColor(color));p.drawPolygon(QtGui.QPolygonF([QtCore.QPointF(8,5),QtCore.QPointF(18,12),QtCore.QPointF(8,19)]))
    elif name=='back':p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(15,6),QtCore.QPointF(9,12),QtCore.QPointF(15,18)]))
    elif name=='chevron':p.drawPolyline(QtGui.QPolygonF([QtCore.QPointF(9,6),QtCore.QPointF(15,12),QtCore.QPointF(9,18)]))
    elif name=='close':p.drawLine(6,6,18,18);p.drawLine(18,6,6,18)

class _GlyphEngine(QtGui.QIconEngine):
    def __init__(self,name,color):
        super().__init__();self.name=name;self.color=color
    def clone(self):
        return _GlyphEngine(self.name,self.color)
    def paint(self,painter,rect,mode,state):
        painter.save();painter.setRenderHint(QtGui.QPainter.Antialiasing)
        if mode==QtGui.QIcon.Disabled:painter.setOpacity(.45)
        painter.translate(rect.topLeft());painter.scale(rect.width()/24,rect.height()/24)
        _draw_glyph(painter,self.name,self.color);painter.restore()
    def pixmap(self,size,mode,state):
        pix=QtGui.QPixmap(size);pix.fill(QtCore.Qt.transparent)
        painter=QtGui.QPainter(pix);self.paint(painter,QtCore.QRect(QtCore.QPoint(0,0),size),mode,state);painter.end()
        return pix

class AudioDeviceButton(QtWidgets.QPushButton):
    """A whole-row device choice with wrapping names and confirmed selection."""
    def __init__(self,ident,kind):
        super().__init__();self.device_id=ident;self.kind=kind;self.setProperty('audioDevice',True);self.setMinimumHeight(48)
        policy=QtWidgets.QSizePolicy(QtWidgets.QSizePolicy.Expanding,QtWidgets.QSizePolicy.Minimum);policy.setHeightForWidth(True);self.setSizePolicy(policy)
        row=QtWidgets.QHBoxLayout(self);row.setContentsMargins(10,6,10,6);row.setSpacing(8)
        text=QtWidgets.QVBoxLayout();text.setSpacing(3);row.addLayout(text,1)
        self.name_label=QtWidgets.QLabel();self.name_label.setWordWrap(True);self.name_label.setTextFormat(QtCore.Qt.PlainText);self.name_label.setAttribute(QtCore.Qt.WA_TransparentForMouseEvents);text.addWidget(self.name_label)
        self.detail_label=QtWidgets.QLabel();self.detail_label.setWordWrap(True);self.detail_label.setTextFormat(QtCore.Qt.PlainText);self.detail_label.setProperty('muted',True);self.detail_label.setAttribute(QtCore.Qt.WA_TransparentForMouseEvents);text.addWidget(self.detail_label);self.detail_label.hide()
        self.current_label=QtWidgets.QLabel();self.current_label.setFixedWidth(30);self.current_label.setAlignment(QtCore.Qt.AlignCenter);self.current_label.setAttribute(QtCore.Qt.WA_TransparentForMouseEvents);row.addWidget(self.current_label)
        self.apply_surface_ink()
    def apply_surface_ink(self):
        ink=surface_ink(self)
        if ink=='#142230':
            self.name_label.setStyleSheet('color:#142230;background:transparent;')
            self.detail_label.setStyleSheet('color:#3c5064;background:transparent;')
            self.current_label.setStyleSheet('color:#0f766e;background:transparent;')
        else:
            self.name_label.setStyleSheet('');self.detail_label.setStyleSheet('');self.current_label.setStyleSheet('')
    def set_device(self,name,current,detail='',description=''):
        import re
        self.name_label.setText(re.sub(r' \(echo cancelled with .+\)$','（回声消除）',name));self.detail_label.setText(detail);self.detail_label.setVisible(bool(detail));self.setToolTip('\n'.join(filter(None,(description or name,detail))))
        self.current_label.setText('当前' if current else '');self.setAccessibleName(name+('，'+detail if detail else '')+('，当前设备' if current else '，选择设备'))
        self.apply_surface_ink()
        self.setMinimumHeight(self.heightForWidth(self.width()));self.updateGeometry()
        if self.property('current')!=current:
            self.setProperty('current',current);self.style().unpolish(self);self.style().polish(self);self.update()
    def heightForWidth(self,width):
        if not hasattr(self,'name_label'):return 48
        available=max(1,width-58);height=self.name_label.heightForWidth(available)+12
        if self.detail_label.text():height+=self.detail_label.heightForWidth(available)+3
        return max(48,height)
    def minimumSizeHint(self):return QtCore.QSize(120,48)
    def sizeHint(self):return QtCore.QSize(220,self.heightForWidth(self.width()))
    def resizeEvent(self,event):
        super().resizeEvent(event);self.setMinimumHeight(self.heightForWidth(event.size().width()))

class PageTransition(QtWidgets.QWidget):
    """Two bounded page snapshots; no layout or optics work during motion."""
    def __init__(self,owner):
        super().__init__(owner);self.setAttribute(QtCore.Qt.WA_TranslucentBackground)
        self.before=QtGui.QPixmap();self.after=QtGui.QPixmap();self.progress=0.;self.direction=1;self.hide()
    def set_frames(self,before,after,direction):
        self.before=before;self.after=after;self.progress=0.;self.direction=direction
        self.setGeometry(self.parentWidget().rect());self.show();self.raise_();self.update()
    def set_progress(self,value):self.progress=float(value);self.update()
    def clear(self):self.hide();self.before=QtGui.QPixmap();self.after=QtGui.QPixmap()
    def paintEvent(self,event):
        p=QtGui.QPainter(self);p.setCompositionMode(QtGui.QPainter.CompositionMode_Source);p.fillRect(self.rect(),QtCore.Qt.transparent)
        p.setCompositionMode(QtGui.QPainter.CompositionMode_SourceOver);p.setOpacity(1-self.progress)
        p.drawPixmap(round(-self.direction*14*self.progress),0,self.before)
        # Weighted premultiplied images keep overlapping glass opaque instead
        # of exposing sharp live text through two half-transparent surfaces.
        p.setCompositionMode(QtGui.QPainter.CompositionMode_Plus);p.setOpacity(self.progress)
        p.drawPixmap(round(self.direction*14*(1-self.progress)),0,self.after)

class GlassCard(QtWidgets.QFrame):
    def __init__(self,owner,radius=popup_style.RADIUS):super().__init__();self.owner=owner;self.radius=radius;self.accent=False;self.setAttribute(QtCore.Qt.WA_TranslucentBackground);self.setProperty('glass',True)
    def material_origin(self):
        origin=self.mapToGlobal(QtCore.QPoint())
        if hasattr(self.owner,'material_origin'):
            origin+=self.owner.material_origin-self.owner.mapToGlobal(QtCore.QPoint())
        return origin
    def background_key(self):
        if getattr(self.owner,'opening_pending',False):return None
        native=getattr(self.owner,'native_glass',None);origin=self.material_origin()
        if native:
            cached=getattr(native,'cached',lambda *args:None)(QtCore.QRect(origin,self.size()),self.devicePixelRatioF(),self.radius)
            return None if cached is None or cached.isNull() else ('native',cached.cacheKey())
        image=getattr(self.owner,'backdrop',QtGui.QImage());start=getattr(self.owner,'backdrop_origin',QtCore.QPoint())
        return ('fallback',image.cacheKey(),origin.x()-start.x(),origin.y()-start.y(),self.width(),self.height(),bool(getattr(self.owner,'_light_surface',False)))
    def paintEvent(self,event):
        if getattr(self.owner,'popup_background',None) is not None:return
        painter=QtGui.QPainter(self)
        try:GlassCard.paint_background(self,painter)
        finally:painter.end()
    def paint_background(self,p,cached_only=False):
        # The invisible warmup owns rendering until geometry has settled.
        # Incidental layout paints must not bake a second set of card sizes.
        if getattr(self.owner,'opening_pending',False):return False
        native=getattr(self.owner,'native_glass',None)
        origin=GlassCard.material_origin(self)
        if native:
            image=(getattr(native,'cached',lambda *args:None) if cached_only else native.render)(QtCore.QRect(origin,self.size()),self.devicePixelRatioF(),self.radius)
            if image is not None and not image.isNull():
                sync=getattr(self.owner,'sync_surface_tone',None)
                if callable(sync):sync()
                light=bool(getattr(self.owner,'_light_surface',False))
                p.setRenderHint(QtGui.QPainter.SmoothPixmapTransform);p.drawImage(self.rect(),image);popup_style.paint_edge(p,self.rect(),self.radius,light=light);return True
            if cached_only:return False
        popup_style.paint_fallback(p,self.rect(),self.radius,light=bool(getattr(self.owner,'_light_surface',False)))
        return True
    def set_active(self,value):
        if self.accent!=value:self.accent=value;self.update()

def diffuse_backdrop(full, size):
    """Return an opaque logical-pixel cache, independent of capture DPR.

    QPixmap.scaled keeps its DPR. Passing its physical rect to a scene that
    uses logical coordinates leaves most of a HiDPI capture transparent.
    Pad the blur and flatten it onto a solid base to cover screen edges too.
    """
    source=full.toImage() if isinstance(full,QtGui.QPixmap) else full.copy()
    source.setDevicePixelRatio(1)
    small=source.scaled(max(1,size.width()//4),max(1,size.height()//4),QtCore.Qt.IgnoreAspectRatio,QtCore.Qt.SmoothTransformation)
    pad=32
    canvas=QtGui.QImage(small.width()+pad*2,small.height()+pad*2,QtGui.QImage.Format_RGB32);canvas.fill(QtGui.QColor('#485364'))
    painter=QtGui.QPainter(canvas)
    # Extend edge pixels so the blur never introduces a dark/transparent rim.
    xs=[(0,pad,0,1),(pad,small.width(),0,small.width()),(pad+small.width(),pad,small.width()-1,1)]
    ys=[(0,pad,0,1),(pad,small.height(),0,small.height()),(pad+small.height(),pad,small.height()-1,1)]
    for x,w,sx,sw in xs:
        for y,h,sy,sh in ys:painter.drawImage(QtCore.QRect(x,y,w,h),small,QtCore.QRect(sx,sy,sw,sh))
    painter.end()
    scene=QtWidgets.QGraphicsScene();item=scene.addPixmap(QtGui.QPixmap.fromImage(canvas));blur=QtWidgets.QGraphicsBlurEffect();blur.setBlurRadius(12);blur.setBlurHints(QtWidgets.QGraphicsBlurEffect.QualityHint);item.setGraphicsEffect(blur)
    image=QtGui.QImage(small.size(),QtGui.QImage.Format_RGB32);image.fill(QtGui.QColor('#485364'))
    painter=QtGui.QPainter(image);scene.render(painter,QtCore.QRectF(image.rect()),QtCore.QRectF(pad,pad,small.width(),small.height()));painter.end()
    return image.scaled(size,QtCore.Qt.IgnoreAspectRatio,QtCore.Qt.SmoothTransformation)

def blurred_capture(owner,async_native=False):
    allow_glass=effects_policy.live_capture() and effects_policy.glass_material()
    forced=effects_policy.forced_tone()
    if hasattr(owner,'apply_surface_tone') and (not allow_glass or forced is not None):
        owner.apply_surface_tone(effects_policy.light_glass())
    if not allow_glass:return QtGui.QImage()
    screen=QtWidgets.QApplication.screenAt(owner.geometry().center()) or QtWidgets.QApplication.primaryScreen()
    area=screen.geometry();region=getattr(owner,'backdrop_region',owner.geometry()).intersected(area);offset=region.topLeft()-area.topLeft()
    full=screen.grabWindow(0,offset.x(),offset.y(),region.width(),region.height())
    if full.isNull():return QtGui.QImage()
    owner.backdrop_origin=region.topLeft()
    if async_native:
        # The opening waits invisibly for its glass frame. Do not build a
        # second CPU blur that would only be replaced during the animation.
        owner.prepare_material(full.toImage(),area,region)
        return QtGui.QImage()
    try:
        from native_glass import NativeGlass
        owner.native_glass=NativeGlass(full.toImage(),area,region,dual_tone=True,forced_light=forced)
    except (OSError,RuntimeError,AttributeError):owner.native_glass=None
    return QtGui.QImage() if owner.native_glass else diffuse_backdrop(full,region.size())


class CardChevron(QtWidgets.QAbstractButton):
    """A vector disclosure affordance with a larger, transparent hit target."""
    def __init__(self,title,parent=None):
        super().__init__(parent);self.setFixedSize(24,42);self.setCursor(QtCore.Qt.PointingHandCursor);self.setFocusPolicy(QtCore.Qt.StrongFocus);self.setMouseTracking(True);self.setToolTip(title);self.setAccessibleName(title)
    def enterEvent(self,event):self.update();super().enterEvent(event)
    def leaveEvent(self,event):self.update();super().leaveEvent(event)
    def paintEvent(self,event):
        p=QtGui.QPainter(self);p.setRenderHint(QtGui.QPainter.Antialiasing)
        light=surface_ink(self)=='#142230'
        if light:color=QtGui.QColor('#0f766e' if self.hasFocus() else '#142230' if self.underMouse() or self.isDown() else '#3c5064')
        else:color=QtGui.QColor('#b7dcfa' if self.hasFocus() else '#f1f6fc' if self.underMouse() or self.isDown() else '#bfccd9')
        p.setPen(QtGui.QPen(color,1.7,QtCore.Qt.SolidLine,QtCore.Qt.RoundCap,QtCore.Qt.RoundJoin));p.setBrush(QtCore.Qt.NoBrush)
        center=QtCore.QPointF(self.width()/2+(1 if self.isDown() else 0),self.height()/2)
        p.drawPolyline(QtGui.QPolygonF([center+QtCore.QPointF(-2.5,-4.5),center+QtCore.QPointF(2,0),center+QtCore.QPointF(-2.5,4.5)]))
    def keyPressEvent(self,event):
        if event.key() in (QtCore.Qt.Key_Return,QtCore.Qt.Key_Enter):
            if not event.isAutoRepeat():self.click()
            event.accept()
        else:super().keyPressEvent(event)

class GlassStatusLabel(QtWidgets.QLabel):
    """Operation errors need the same opaque reading surface as the cards."""
    def __init__(self,owner):
        super().__init__();self.owner=owner;self.radius=14;self.accent=False
        self.setAttribute(QtCore.Qt.WA_TranslucentBackground);self.setMargin(8)
    def paintEvent(self,event):
        GlassCard.paintEvent(self,event)
        super().paintEvent(event)


class TooltipBubble(QtWidgets.QLabel):
    def __init__(self):
        super().__init__(None,QtCore.Qt.ToolTip|QtCore.Qt.FramelessWindowHint)
        self.setAttribute(QtCore.Qt.WA_TranslucentBackground);self.setAutoFillBackground(False)
        self.setObjectName('lquiTooltip');self.setTextFormat(QtCore.Qt.PlainText);self.setWordWrap(True);self.setMaximumWidth(310);self.setMargin(8)
        self.setStyleSheet('QLabel#lquiTooltip{background:transparent;color:#283039;border:0;font-size:12px;}')
    def paintEvent(self,event):
        painter=QtGui.QPainter(self);painter.setRenderHint(QtGui.QPainter.Antialiasing)
        painter.setCompositionMode(QtGui.QPainter.CompositionMode_Source);painter.fillRect(self.rect(),QtCore.Qt.transparent)
        painter.setCompositionMode(QtGui.QPainter.CompositionMode_SourceOver);painter.setPen(QtCore.Qt.NoPen);painter.setBrush(QtGui.QColor('#f0f1f3'))
        painter.drawRoundedRect(QtCore.QRectF(self.rect()).adjusted(1,1,-1,-1),10,10);painter.end();super().paintEvent(event)
    def resizeEvent(self,event):
        # Also clip the native window on platforms whose tooltip surface is opaque.
        path=QtGui.QPainterPath();path.addRoundedRect(QtCore.QRectF(self.rect()),10,10)
        self.setMask(QtGui.QRegion(path.toFillPolygon().toPolygon()));super().resizeEvent(event)

class ReadableTooltips(QtCore.QObject):
    """Own tooltip surface, insulated from the trigger's local button stylesheet."""
    def __init__(self,owner):
        super().__init__(owner);self.owner=owner
        self.bubble=TooltipBubble()
        self.timer=QtCore.QTimer(self);self.timer.setSingleShot(True);self.timer.timeout.connect(self.bubble.hide)
        owner.destroyed.connect(self.bubble.deleteLater);QtWidgets.QApplication.instance().installEventFilter(self)
    def eventFilter(self,obj,event):
        if event.type() in (QtCore.QEvent.Leave,QtCore.QEvent.MouseButtonPress,QtCore.QEvent.Hide):
            if obj is self.owner or isinstance(obj,QtWidgets.QWidget) and self.owner.isAncestorOf(obj):self.bubble.hide()
        if event.type()==QtCore.QEvent.ToolTip and isinstance(obj,QtWidgets.QWidget) and self.owner.isAncestorOf(obj) and obj.toolTip():
            self.bubble.setText(obj.toolTip());self.bubble.adjustSize()
            screen=QtWidgets.QApplication.screenAt(event.globalPos()) or QtWidgets.QApplication.primaryScreen();area=screen.availableGeometry();pos=event.globalPos()+QtCore.QPoint(10,16)
            self.bubble.move(max(area.left(),min(pos.x(),area.right()-self.bubble.width())),max(area.top(),min(pos.y(),area.bottom()-self.bubble.height())))
            self.bubble.show();self.timer.start(5000);event.accept();return True
        return False
