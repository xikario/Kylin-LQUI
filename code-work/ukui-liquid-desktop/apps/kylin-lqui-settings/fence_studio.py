"""Fences appearance: local scenery, real material and one native choice control.

Nothing here opens the user's desktop or writes settings. Only a deliberate
activation of the existing combo is forwarded by SettingsWindow.
"""
from pathlib import Path
from PyQt5 import QtCore as C, QtGui as G, QtWidgets as W
import effects_policy
from native_glass import NativeGlass
from popup_style import shape
from ui_components import DownwardCombo, SettingRow
from ui_tokens import widget_colors

Qt = C.Qt
SCENES = (('雪山', 'v10/v10-1-warty-final-ubuntukylin.jpg', '#76add3', '#214466'),
          ('海岸', 'borders.jpg', '#61c3c8', '#13556a'),
          ('旷野', 'plains.jpg', '#e5bba7', '#7d5166'))
FENCE_RADIUS = 28  # FenceMaterial::Radius
FILES = (('设计稿', 'folder'), ('壁纸素材', 'folder-pictures'),
         ('项目方案', 'application-wps-office.pptx'), ('进度表', 'application-wps-office.xlsx'),
         ('归档', 'folder'), ('交付清单', 'application-pdf'))


def text_font(base, size, weight=G.QFont.Normal):
    font = G.QFont(base)
    font.setPixelSize(size)
    font.setWeight(weight)
    return font


def sample_fallback(index):
    image = G.QImage(640, 320, G.QImage.Format_RGB32)
    p = G.QPainter(image)
    gradient = G.QLinearGradient(0, 0, 420, 320)
    for position, color in enumerate(SCENES[index][2:]):
        gradient.setColorAt(position, G.QColor(color))
    p.fillRect(image.rect(), gradient)
    p.setRenderHint(G.QPainter.Antialiasing)
    for row in range(4):
        y = 138 + 42*row
        wave = G.QPainterPath(C.QPointF(0, y))
        wave.cubicTo(220, y-160+40*row, 390, y+88, 640, y-68)
        wave.lineTo(640, 320)
        wave.lineTo(0, 320)
        p.fillPath(wave, G.QColor(12, 29, 60, 48))
    p.end()
    return image


class _Signals(C.QObject):
    loaded = C.pyqtSignal(int, G.QImage)


class _Load(C.QRunnable):
    def __init__(self, signals):
        super().__init__()
        self.signals = signals

    def run(self):
        # Use only the distribution's example images. JPEG scaling happens
        # before decoding; unavailable resources have an original drawn fallback.
        for index, (_, name, _, _) in enumerate(SCENES):
            reader = G.QImageReader(str(Path('/usr/share/backgrounds') / name))
            size = reader.size()
            if not size.isValid() or size.width()*size.height() > 80000000:
                continue
            size.scale(1620, 1080, Qt.KeepAspectRatio)
            reader.setScaledSize(size)
            image = reader.read()
            if not image.isNull():
                if index == 0:
                    image = image.copy(0, int(image.height()*.17), int(image.width()*.785), int(image.height()*.58))
                try:
                    self.signals.loaded.emit(index, image)
                except RuntimeError:
                    return  # QApplication closed during the JPEG decode.


class _Gallery(C.QObject):
    changed = C.pyqtSignal(int)

    def __init__(self, parent):
        super().__init__(parent)
        self.images = [sample_fallback(i) for i in range(len(SCENES))]
        self.thumbs = [cover(image, C.QSize(90,60)) for image in self.images]
        signals = _Signals()
        signals.loaded.connect(self.accept, Qt.QueuedConnection)
        self.signals = signals
        C.QThreadPool.globalInstance().start(_Load(signals))

    @C.pyqtSlot(int, G.QImage)
    def accept(self, index, image):
        self.images[index] = image
        self.thumbs[index] = cover(image, C.QSize(90,60))
        self.changed.emit(index)


def gallery():
    app = W.QApplication.instance()
    if not hasattr(app, '_fenceGallery'):
        app._fenceGallery = _Gallery(app)
    return app._fenceGallery


def cover(image, size):
    scaled = image.scaled(size, Qt.KeepAspectRatioByExpanding, Qt.SmoothTransformation)
    return scaled.copy((scaled.width()-size.width())//2,
                       round((scaled.height()-size.height())*.31), size.width(), size.height())


class SceneButton(W.QAbstractButton):
    def __init__(self, index, parent):
        super().__init__(parent)
        self.index = index
        self.setCheckable(True)
        self.setAccessibleName('试看'+SCENES[index][0]+'壁纸，不修改桌面')
        self.setCursor(Qt.PointingHandCursor)
        self.setFixedSize(46, 34)

    def paintEvent(self, event):
        p = G.QPainter(self)
        p.setRenderHints(G.QPainter.Antialiasing | G.QPainter.SmoothPixmapTransform)
        r = C.QRectF(self.rect()).adjusted(5, 5, -5, -5)
        p.save()
        p.setClipPath(shape(r, 6))
        p.drawImage(r, gallery().thumbs[self.index])
        p.restore()
        width = 2 if self.isChecked() or self.hasFocus() else 1
        p.setPen(G.QPen(G.QColor(255, 255, 255, 255 if width==2 or self.underMouse() else 130), width))
        p.drawPath(shape(r.adjusted(-2, -2, 2, 2) if width==2 else r, 7))
        if self.hasFocus():
            p.setPen(G.QPen(G.QColor('#144eac'), 1.5, Qt.DotLine))
            p.drawPath(shape(r, 6))


class MaterialPicker(DownwardCombo):
    """A single accessible native combo, with direct hit targets for its four options."""
    def __init__(self):
        super().__init__()
        self.samples = []
        self.light_samples = False
        self.hover = self.pressed = -1
        self.setMouseTracking(True)
        self.setCursor(Qt.PointingHandCursor)
        # A generic QComboBox min-height is reapplied by Qt on a theme change.
        # Own the full thumbnail row height, including the enlarged-font case.
        self.setStyleSheet('QComboBox {combobox-popup: 0; padding:0; border:0; min-height:82px;}')

    def sizeHint(self):
        return C.QSize(300, 60+max(23,self.fontMetrics().height()+3))

    def minimumSizeHint(self):
        return C.QSize(0, self.sizeHint().height())

    def cell(self, i):
        x = i*self.width()//4
        return C.QRect(x, 0, (i+1)*self.width()//4-x, self.height()).adjusted(3, 0, -3, 0)

    def hit(self, point):
        for i in range(4):
            if self.cell(i).contains(point) and self.model().flags(self.model().index(i, 0)) & Qt.ItemIsEnabled:
                return i
        return -1

    def mouseMoveEvent(self, event):
        hit = self.hit(event.pos())
        if self.hover != hit:
            self.hover = hit
            self.update()

    def leaveEvent(self, event):
        self.hover = -1
        self.update()
        super().leaveEvent(event)

    def mousePressEvent(self, event):
        self.pressed = self.hit(event.pos()) if event.button() == Qt.LeftButton else -1
        if self.pressed >= 0:
            self.setFocus(Qt.MouseFocusReason)
        self.update()

    def mouseReleaseEvent(self, event):
        index, self.pressed = self.pressed, -1
        self.update()
        if event.button() != Qt.LeftButton or index < 0 or index != self.hit(event.pos()) or index == self.currentIndex():
            return
        self.setCurrentIndex(index)
        self.activated[int].emit(index)

    def keyPressEvent(self, event):
        if event.key() in (Qt.Key_Left, Qt.Key_Right) and not event.modifiers():
            step = 1 if event.key() == Qt.Key_Right else -1
            index = self.currentIndex() + step
            while 0 <= index < self.count():
                if self.model().flags(self.model().index(index, 0)) & Qt.ItemIsEnabled:
                    self.setCurrentIndex(index)
                    self.activated[int].emit(index)
                    break
                index += step
            event.accept()
            return
        super().keyPressEvent(event)

    def wheelEvent(self, event):
        event.ignore()  # Scrolling the settings page must never apply a preset.

    def paintEvent(self, event):
        p = G.QPainter(self)
        p.setRenderHints(G.QPainter.Antialiasing | G.QPainter.SmoothPixmapTransform)
        colors = widget_colors(self)
        font = self.font()
        labelHeight = max(23, self.fontMetrics().height()+3)
        for i in range(4):
            p.save()
            area = self.cell(i)
            selected = i == self.currentIndex()
            r = C.QRectF(area.adjusted(4, 4, -4, -labelHeight-5))
            if not self.isEnabled() or not self.model().flags(self.model().index(i, 0)) & Qt.ItemIsEnabled:
                p.setOpacity(.45)
            clip = shape(r, 10)
            p.save()
            p.setClipPath(clip)
            if self.samples:
                p.drawImage(r, self.samples[i])
            else:
                p.fillRect(r, G.QColor('#d8e6f2') if self.light_samples else G.QColor('#38587a'))
            p.restore()
            p.setPen(G.QColor('#142230') if self.light_samples else Qt.white)
            p.setFont(text_font(self.font(), 21, G.QFont.Medium))
            p.drawText(r, Qt.AlignCenter, 'Aa')
            if selected or i == self.hover:
                p.setPen(G.QPen(G.QColor(colors['accent' if selected else 'secondary']), 2 if selected else 1))
                p.drawPath(shape(r.adjusted(-3,-3,3,3), 12))
            if selected:
                x, y = r.right()-13, r.bottom()-13
                p.setPen(G.QPen(Qt.white, 1))
                p.setBrush(G.QColor('#146bda'))
                p.drawEllipse(C.QPointF(x, y), 8, 8)
                p.setPen(G.QPen(Qt.white, 1.6, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
                p.drawPolyline(G.QPolygonF([C.QPointF(x-3.4,y), C.QPointF(x-1,y+2.5), C.QPointF(x+3.7,y-2.6)]))
            font.setWeight(G.QFont.DemiBold if selected else G.QFont.Normal)
            font.setUnderline(selected and self.hasFocus())
            p.setFont(font)
            p.setPen(G.QColor(colors['selectedText' if selected else 'secondary']))
            label = self.fontMetrics().elidedText(self.itemText(i), Qt.ElideRight, area.width())
            p.drawText(C.QRect(area.left(), area.bottom()-labelHeight+1, area.width(), labelHeight), Qt.AlignCenter, label)
            p.restore()


class MaterialRow(SettingRow):
    def reflow(self, available):
        super().reflow(0)
        self.line.setSpacing(6)
        self.control.updateGeometry()


class FenceScene(W.QWidget):
    """Single, bounded scene cache. Resizing never starts a continuous render loop."""
    def __init__(self, picker, switch, parent):
        super().__init__(parent)
        self.setObjectName('fenceScene')
        self.setAccessibleName('分区外观示例，切换背景不会修改壁纸')
        self.picker, self.switch = picker, switch
        self.setMinimumWidth(0)
        self.setSizePolicy(W.QSizePolicy.Ignored, W.QSizePolicy.Fixed)
        self.compact = False
        self.setFixedHeight(212)
        self.scenes = gallery()
        self.scenes.changed.connect(self.imageReady)
        self.screen_window = None
        self.group = W.QButtonGroup(self)
        for i in range(len(SCENES)):
            self.group.addButton(SceneButton(i, self), i)
        self.group.button(0).setChecked(True)
        self.group.buttonClicked[int].connect(self.changeScene)
        self.index = 0
        self.fold = W.QToolButton(self)
        self.fold.setCheckable(True)
        self.fold.setAccessibleName('折叠示例分区')
        self.fold.setCursor(Qt.PointingHandCursor)
        self.fold.setStyleSheet('QToolButton{background:transparent;border:0;padding:0} QToolButton:hover,QToolButton:focus{background:rgba(255,255,255,38);border-radius:8px}')
        self.fold.clicked.connect(self.resizePanel)
        self.expand = W.QPushButton('展开预览', self)
        self.expand.setCheckable(True)
        self.expand.setCursor(Qt.PointingHandCursor)
        self.expand.setStyleSheet('QPushButton{font-size:12px;background:rgba(11,27,48,102);border:1px solid rgba(255,255,255,80);color:white;padding:3px 12px;min-height:22px;border-radius:15px} QPushButton:hover,QPushButton:focus{background:rgba(11,27,48,171);border:1px solid white}')
        self.expand.clicked.connect(self.resizePanel)
        self.timer = C.QTimer(self)
        self.timer.setSingleShot(True)
        self.timer.timeout.connect(self.bake)
        self.bakes = 0
        self.frames = []
        self.baked_key = None
        self._light_glass = effects_policy.light_glass()
        self.picker.light_samples = self._light_glass
        self._policy_watcher = C.QFileSystemWatcher(self)
        self._policy_debounce = C.QTimer(self)
        self._policy_debounce.setSingleShot(True)
        self._policy_debounce.setInterval(60)
        self._policy_watcher.fileChanged.connect(lambda _p: self._policy_debounce.start())
        self._policy_watcher.directoryChanged.connect(lambda _p: self._policy_debounce.start())
        self._policy_debounce.timeout.connect(self._on_policy_changed)
        self._rewatch_policy()
        self.background = G.QImage()
        self.icons = [self.fileIcon(name) for _, name in FILES]
        self.picker.currentIndexChanged[int].connect(self.updatePreview)
        self.switch.toggled.connect(self.updatePreview)

    @staticmethod
    def fileIcon(name):
        kind = 'places' if name.startswith('folder') else 'mimetypes'
        fallback = Path('/usr/share/icons/ukui-icon-theme-default/128x128') / kind / (name+'.png')
        icon = G.QIcon(str(fallback)) if fallback.is_file() else G.QIcon.fromTheme(name)
        if icon.isNull():
            icon = W.QApplication.style().standardIcon(W.QStyle.SP_DirIcon if kind=='places' else W.QStyle.SP_FileIcon)
        return icon.pixmap(96, 96)

    def updatePreview(self, *_):
        self.update()

    def imageReady(self, index):
        self.group.button(index).update()
        if index == self.index:
            self.schedule()

    def changeScene(self, index):
        if self.index != index:
            self.index = index
            self.picker.samples = []
            self.schedule()

    def reflow(self):
        if self.compact != (self.window().height()<680 and not self.expand.isChecked()):
            self.resizePanel()

    def resizePanel(self):
        self.compact = self.window().height()<680 and not self.expand.isChecked()
        self.setFixedHeight(290 if self.expand.isChecked() else (126 if self.compact else 212))
        self.expand.setText('收起预览' if self.expand.isChecked() else '展开预览')
        self.fold.setAccessibleName('展开示例分区' if self.fold.isChecked() else '折叠示例分区')
        self.schedule()

    def panel(self):
        if self.compact:
            return C.QRect(12,10,min(323,max(1,self.width()-174)),38 if self.fold.isChecked() else 106)
        margin = 24 if self.width() >= 540 else 15
        w = min(356, max(1, self.width()-margin*2))
        return C.QRect(margin, 19, w, 38 if self.fold.isChecked() else (212 if self.expand.isChecked() else 134))

    def schedule(self):
        r = self.panel()
        self.fold.setGeometry(r.right()-35, r.top()+5, 28, 28)
        for i, button in enumerate(self.group.buttons()):
            if self.compact:
                button.move(self.width()-150+46*i, 38)
            else:
                button.move(90+46*i, self.height()-46)
        self.expand.setGeometry(self.width()-126 if self.compact else self.width()-110,
                                self.height()-45, 90, 31)
        if self.isVisible() and self.sceneKey() != self.baked_key:
            self.timer.start(75)
        self.update()

    def showEvent(self, event):
        super().showEvent(event)
        handle = self.window().windowHandle()
        if handle is not None and self.screen_window is not handle:
            self.screen_window = handle
            handle.screenChanged.connect(self.schedule)
        self.schedule()

    def hideEvent(self, event):
        self.timer.stop()
        super().hideEvent(event)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self.schedule()

    def _rewatch_policy(self):
        files = self._policy_watcher.files()
        if files:
            self._policy_watcher.removePaths(files)
        dirs = self._policy_watcher.directories()
        if dirs:
            self._policy_watcher.removePaths(dirs)
        watched_dirs = set()
        for target in (effects_policy.path(), effects_policy.health_path()):
            p = Path(target)
            if p.exists():
                self._policy_watcher.addPath(str(p))
            parent = p.parent
            while not parent.exists() and parent.parent != parent:
                parent = parent.parent
            if parent.exists() and str(parent) not in watched_dirs:
                watched_dirs.add(str(parent))
                self._policy_watcher.addPath(str(parent))

    def _on_policy_changed(self):
        self._rewatch_policy()
        light = effects_policy.light_glass()
        if light != self._light_glass:
            self._light_glass = light
            self.picker.light_samples = light
            self.picker.samples = []
            self.schedule()

    def sceneKey(self):
        return (self.scenes.images[self.index].cacheKey(),self.size(),self.panel(),self.devicePixelRatioF(),effects_policy.light_glass())

    def bake(self):
        if not self.isVisible() or self.width()<300 or self.baked_key == self.sceneKey():
            return
        self.baked_key = self.sceneKey()
        light = effects_policy.light_glass()
        self._light_glass = light
        self.picker.light_samples = light
        self.bakes += 1
        dpr = min(2., self.devicePixelRatioF())
        size = C.QSize(int(self.width()*dpr+.5),int(self.height()*dpr+.5))
        self.background = cover(self.scenes.images[self.index],size)
        self.background.setDevicePixelRatio(dpr)
        panel = self.panel()
        self.frames = []
        try:
            glass = NativeGlass(self.background,self.rect(),dual_tone=True,forced_light=light)
            try:
                frames = [glass.render(panel,dpr,FENCE_RADIUS,fence_preset=i) for i in range(4)]
                if all(not frame.isNull() for frame in frames):
                    self.frames = frames
            finally:
                glass.close()
        except (AttributeError, OSError, RuntimeError):
            pass  # Python-only installations still get a local optical approximation.
        self.setProperty('nativeMaterial',bool(self.frames))
        if not self.frames:
            raw = self.background.copy(C.QRect(panel.topLeft()*dpr,panel.size()*dpr))
            blurred = raw.scaled(max(1,raw.width()//12),max(1,raw.height()//12),Qt.IgnoreAspectRatio,Qt.SmoothTransformation)
            opacities = (210, 184, 154, 128) if light else (152, 122, 92, 70)
            tint = (242, 247, 252) if light else (5, 24, 42)
            for opacity in opacities:
                img = blurred.scaled(raw.size(),Qt.IgnoreAspectRatio,Qt.SmoothTransformation).convertToFormat(G.QImage.Format_RGB32)
                img.setDevicePixelRatio(dpr)
                p = G.QPainter(img)
                p.fillRect(C.QRect(C.QPoint(),panel.size()),G.QColor(tint[0],tint[1],tint[2],opacity))
                p.end()
                self.frames.append(img)
        # All four samples use the same crop and the editor's current wallpaper.
        if not self.fold.isChecked() or not self.picker.samples:
            self.picker.samples = [image.copy(image.width()//7,image.height()//5,
                                              image.width()*5//7,image.height()*3//5) for image in self.frames]
        self.picker.update()
        self.update()

    def paintEvent(self, event):
        p = G.QPainter(self)
        p.setRenderHints(G.QPainter.Antialiasing | G.QPainter.SmoothPixmapTransform)
        p.setClipPath(shape(self.rect(),18))
        p.drawImage(self.rect(),self.background if not self.background.isNull() else self.scenes.images[self.index])
        fade = G.QLinearGradient(0,self.height()-74,0,self.height())
        fade.setColorAt(0,Qt.transparent)
        fade.setColorAt(1,G.QColor(5,16,33,134))
        p.fillRect(self.rect(),fade)
        r = self.panel()
        light = bool(getattr(self, '_light_glass', effects_policy.light_glass()))
        p.save()
        i = self.picker.currentIndex()
        glass = self.switch.isChecked() and 0 <= i < len(self.frames)
        radius = FENCE_RADIUS if self.switch.isChecked() else 18
        # Native frames already contain the antialiased silhouette and inner rim.
        native = glass and self.property('nativeMaterial')
        if not native:
            p.setClipPath(shape(r,radius), Qt.IntersectClip)
        if glass:
            p.drawImage(r,self.frames[i])
        else:
            p.fillRect(r,G.QColor(240,246,252,224) if light else G.QColor(25,44,66,207))
        p.restore()
        if not native:
            p.setPen(G.QPen(G.QColor(20,34,48,36) if light else G.QColor(255,255,255,52),1))
            p.drawPath(shape(C.QRectF(r).adjusted(.5,.5,-.5,-.5),radius-.5))
        p.setFont(text_font(self.font(),14,G.QFont.DemiBold))
        p.setPen(Qt.NoPen)
        p.setBrush(G.QColor('#0f766e') if light else G.QColor('#84e8d7'))
        p.drawEllipse(C.QPointF(r.x()+21,r.y()+19),3.5,3.5)
        p.setPen(G.QColor('#142230') if light else Qt.white)
        p.drawText(r.adjusted(34,0,-30,38-r.height()), Qt.AlignVCenter | Qt.AlignLeft,'项目与素材')
        x = r.x()+34+p.fontMetrics().horizontalAdvance('项目与素材')+8
        p.setFont(text_font(self.font(),12))
        p.setPen(G.QColor(20,34,48,178) if light else G.QColor(255,255,255,202))
        p.drawText(C.QRect(x,r.y(),28,38),Qt.AlignVCenter | Qt.AlignLeft,'6' if self.expand.isChecked() else '4')
        p.setPen(G.QPen(G.QColor('#142230') if light else Qt.white,1.5,Qt.SolidLine,Qt.RoundCap,Qt.RoundJoin))
        x,y = r.right()-21,r.top()+19
        sign = -1 if self.fold.isChecked() else 1
        p.drawPolyline(G.QPolygonF([C.QPointF(x-4.5,y+2*sign),C.QPointF(x,y-2*sign),C.QPointF(x+4.5,y+2*sign)]))
        if not self.fold.isChecked():
            for k,(name,_) in enumerate(FILES[:6 if self.expand.isChecked() else 4]):
                cx = r.x()+12+round((k%4+.5)*(r.width()-24)/4)
                top = r.y()+(39 if self.compact else 49)+79*(k//4)
                side = 34 if self.compact else 44
                p.drawPixmap(C.QRect(cx-side//2,top,side,side), self.icons[k])
                label = C.QRect(cx-40,top+side+4,80,20)
                p.setPen(G.QColor(255,255,255,195) if light else G.QColor(2,12,27,160))
                p.drawText(label.translated(0,1),Qt.AlignCenter,name)
                p.setPen(G.QColor('#142230') if light else Qt.white)
                p.drawText(label,Qt.AlignCenter,name)
        p.setPen(Qt.white)
        if self.compact:
            p.drawText(C.QRect(self.width()-150,6,138,31),Qt.AlignCenter,'示例壁纸')
        else:
            p.drawText(C.QRect(22,self.height()-46,70,34),Qt.AlignLeft | Qt.AlignVCenter,'示例壁纸')
