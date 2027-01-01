"""Native compact settings rows. This module never reads/writes module settings."""
import base64
import html
from PyQt5 import QtCore, QtGui, QtWidgets
from design import FlowLayout
from ui_tokens import PREVIEW_BYTES, PREVIEW_PIXELS, widget_colors, RADII


class ComboOptionDelegate(QtWidgets.QStyledItemDelegate):
    """The stored choice keeps its check while the pointer explores the list."""
    def __init__(self, combo):
        super().__init__(combo)
        self.combo = combo

    def sizeHint(self, option, index):
        hint = super().sizeHint(option, index)
        return QtCore.QSize(hint.width()+36, max(32, option.fontMetrics.height()+12))

    def paint(self, painter, option, index):
        painter.save()
        painter.setRenderHint(QtGui.QPainter.Antialiasing)
        rtl = option.direction == QtCore.Qt.RightToLeft
        colors = widget_colors(self.combo)
        area = option.rect.adjusted(3, 1, -3, -1)
        chosen = index.row() == self.combo.currentIndex()
        enabled = bool(index.flags() & QtCore.Qt.ItemIsEnabled)
        highlighted = bool(option.state & (QtWidgets.QStyle.State_Selected | QtWidgets.QStyle.State_MouseOver))
        if enabled and (chosen or highlighted):
            painter.setPen(QtCore.Qt.NoPen)
            painter.setBrush(QtGui.QColor(colors['selected'] if chosen else colors['hover']))
            painter.drawRoundedRect(area, max(4, RADII['control'] - 3), max(4, RADII['control'] - 3))
        ink = QtGui.QColor(colors['disabledText'] if not enabled else colors['selectedText'] if chosen else colors['text'])
        if chosen:
            x = area.right()-16 if rtl else area.left()+16
            y = area.center().y()
            check = QtGui.QPainterPath(QtCore.QPointF(x-4, y))
            check.lineTo(x-1, y+3)
            check.lineTo(x+5, y-4)
            painter.setPen(QtGui.QPen(ink, 1.7, QtCore.Qt.SolidLine, QtCore.Qt.RoundCap, QtCore.Qt.RoundJoin))
            painter.setBrush(QtCore.Qt.NoBrush)
            painter.drawPath(check)
        text_area = area.adjusted(10 if rtl else 31, 0, -31 if rtl else -10, 0)
        decoration = index.data(QtCore.Qt.DecorationRole)
        if isinstance(decoration, (QtGui.QIcon,QtGui.QColor,QtGui.QPixmap)):
            side=min(16,area.height()-4)
            icon_rect=QtCore.QRect(text_area.right()-side+1 if rtl else text_area.left(),0,side,side)
            icon_rect.moveCenter(QtCore.QPoint(icon_rect.center().x(),area.center().y()))
            if isinstance(decoration,QtGui.QColor):
                painter.setPen(QtCore.Qt.NoPen);painter.setBrush(decoration);painter.drawEllipse(icon_rect.adjusted(2,2,-2,-2))
            else:
                QtGui.QIcon(decoration).paint(painter,icon_rect,QtCore.Qt.AlignCenter,QtGui.QIcon.Normal if enabled else QtGui.QIcon.Disabled)
            text_area.adjust(0 if rtl else side+6,0,-side-6 if rtl else 0,0)
        painter.setFont(option.font)
        painter.setPen(ink)
        text = option.fontMetrics.elidedText(str(index.data() or ''), QtCore.Qt.ElideRight, max(0,text_area.width()))
        painter.drawText(text_area, QtCore.Qt.AlignVCenter | (QtCore.Qt.AlignRight if rtl else QtCore.Qt.AlignLeft), text)
        painter.restore()


class DownwardCombo(QtWidgets.QComboBox):
    """Keep the popup below the control, including on high-DPI secondary screens."""
    def __init__(self):
        super().__init__()
        self.setStyleSheet('QComboBox {combobox-popup: 0;}')
        view=QtWidgets.QListView()
        view.setAutoScroll(False)
        view.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded)
        view.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        view.setObjectName('settingsComboList')
        view.setMouseTracking(True)
        view.setUniformItemSizes(True)
        self.setView(view)
        popup=view.window()
        popup.setWindowFlag(QtCore.Qt.NoDropShadowWindowHint, True)
        # UKUI's style also publishes its own KWindowShadow tiles on this frame.
        # Use Qt's built-in frame style here; the list keeps our delegate and colours.
        # QWidget.setStyle does not take ownership. A popup can still receive
        # focus events after its Python combo wrapper has been released.
        app = QtWidgets.QApplication.instance()
        if not hasattr(app, '_settings_popup_style'):
            app._settings_popup_style = QtWidgets.QStyleFactory.create('Fusion')
            if app._settings_popup_style is not None:
                app._settings_popup_style.setParent(app)
        if app._settings_popup_style is not None:
            popup.setStyle(app._settings_popup_style)
        self.setItemDelegate(ComboOptionDelegate(self))
        self.setMaxVisibleItems(9)

    def showPopup(self):
        if not self.count():
            return
        anchor=self.mapToGlobal(QtCore.QPoint(0,self.height()))
        screen=QtWidgets.QApplication.screenAt(self.mapToGlobal(self.rect().center()))
        if screen is None:
            return
        area=screen.availableGeometry()
        row=max(24,self.view().sizeHintForRow(0))
        room=area.bottom()+1-anchor.y()
        if room<row+4:
            parent=self.parentWidget()
            while parent and not isinstance(parent,QtWidgets.QScrollArea):
                parent=parent.parentWidget()
            if parent:
                bar=parent.verticalScrollBar()
                bar.setValue(bar.value()+row+4-room)
                anchor=self.mapToGlobal(QtCore.QPoint(0,self.height()))
                room=area.bottom()+1-anchor.y()
        # A field in the last scroll row may have no further scroll range.
        # The list still has to be accessible at the bottom of the screen.
        super().showPopup()
        self._position_open_list()
        if self.currentIndex()>=0:
            self.view().scrollTo(self.model().index(self.currentIndex(),self.modelColumn(),self.rootModelIndex()),
                                 QtWidgets.QAbstractItemView.EnsureVisible)

    def _position_open_list(self):
        view=self.view()
        if not view.isVisible():
            return
        popup=view.window()
        screen=QtWidgets.QApplication.screenAt(self.mapToGlobal(self.rect().center()))
        if screen is None or popup is self.window():
            return
        area=screen.availableGeometry()
        anchor=self.mapToGlobal(QtCore.QPoint(0,self.height()))
        room=area.bottom()+1-anchor.y()
        above = self.mapToGlobal(QtCore.QPoint(0, 0)).y() - area.top()
        flip = room < max(24, view.sizeHintForRow(0)) + 4 and above > room
        if flip:
            room = above
        if room <= 0:
            self.hidePopup()
            return
        width=min(self.width(),area.width())
        chrome=max(4,popup.height()-view.viewport().height())
        height=min(room,max(24,view.sizeHintForRow(0))*min(self.count(),self.maxVisibleItems())+chrome)
        popup.setMinimumSize(0,0)
        top = area.top() + above - height if flip else anchor.y()
        popup.setGeometry(max(area.left(),min(anchor.x(),area.right()-width+1)),top,width,height)

    def moveEvent(self,event):
        super().moveEvent(event)
        self._position_open_list()

    def resizeEvent(self,event):
        super().resizeEvent(event)
        self._position_open_list()


class WrappingLabel(QtWidgets.QLabel):
    def minimumSizeHint(self):
        size=super().minimumSizeHint();size.setWidth(0);return size


def label(text='', secondary=False):
    result = WrappingLabel(str(text));result.setTextFormat(QtCore.Qt.PlainText)
    result.setWordWrap(True);result.setMinimumWidth(0)
    result.setProperty('secondary', secondary)
    result.setSizePolicy(QtWidgets.QSizePolicy.Preferred, QtWidgets.QSizePolicy.Preferred)
    return result


class StatusLabel(QtWidgets.QLabel):
    def setText(self, text):
        super().setText(text);self.setVisible(bool(text))


class RadioChoice(QtWidgets.QWidget):
    """Exclusive native radios; emits only user activations, never refreshes."""
    activated=QtCore.pyqtSignal(int)
    def __init__(self,options,allowed=()):
        super().__init__();self.options=list(options);self.buttons=[];self.group=QtWidgets.QButtonGroup(self)
        box=QtWidgets.QHBoxLayout(self);box.setContentsMargins(0,0,0,0);box.setSpacing(16)
        for index,text in enumerate(options):
            cell=QtWidgets.QWidget();line=QtWidgets.QHBoxLayout(cell);line.setContentsMargins(12,8,12,8)
            button=QtWidgets.QRadioButton(text);button.setAccessibleName('默认问答模式：'+text);button.setMinimumHeight(30)
            button.setEnabled(index>=len(allowed) or allowed[index]);self.group.addButton(button,index);self.buttons.append(button)
            line.addWidget(button);line.addStretch();box.addWidget(cell,1)
        self.group.buttonClicked[int].connect(self.activated)
        self.setFocusProxy(self.buttons[0] if self.buttons else None)
    def count(self):return len(self.options)
    def isEditable(self):return False
    def findText(self,text):return self.options.index(text) if text in self.options else -1
    def currentIndex(self):return self.group.checkedId()
    def setCurrentIndex(self,index):
        self.group.setExclusive(False)
        for i,button in enumerate(self.buttons):button.setChecked(i==index)
        self.group.setExclusive(True)


class ModeChoiceRow(QtWidgets.QWidget):
    def __init__(self,title,control):
        super().__init__();self.control=control
        box=QtWidgets.QVBoxLayout(self);box.setContentsMargins(0,8,0,0);box.setSpacing(6)
        self.title=label(title);self.title.setContentsMargins(12,0,12,0);self.title.setProperty('section',True)
        self.help=label('',True);self.help.setContentsMargins(12,0,12,0)
        box.addWidget(self.title);box.addWidget(self.help);box.addWidget(control)
    def set_help(self,text):self.help.setText(text);self.help.setVisible(bool(text))


_TAB_ABBREVIATIONS = {
    '索引范围': '索引',
    '文件格式': '格式',
    '更新策略': '更新',
    '云端 OCR': '云OCR',
    '外部数据源': '数据源',
}


def compact_tab_label(text):
    cleaned = str(text or '').strip()
    if cleaned in _TAB_ABBREVIATIONS:
        return _TAB_ABBREVIATIONS[cleaned]
    if cleaned.isascii():
        return cleaned if len(cleaned) <= 6 else cleaned[:5] + '…'
    if len(cleaned) > 4:
        return cleaned[:3] + '…'
    return cleaned


class TabNavBar(QtWidgets.QWidget):
    """Horizontal button navigation bar for page category tabs."""
    activated = QtCore.pyqtSignal(int)

    def __init__(self, options, allowed=()):
        super().__init__()
        self.setObjectName('tabNavBar')
        self.setMinimumWidth(0)
        self.options = [str(t) for t in options]
        self._compact_options = [compact_tab_label(t) for t in self.options]
        self._compact = False
        self.buttons = []
        self.group = QtWidgets.QButtonGroup(self)
        self.flow = FlowLayout(self)
        self.flow.setContentsMargins(0, 2, 0, 2)
        self.flow.setSpacing(6)
        for index, text in enumerate(self.options):
            btn = QtWidgets.QPushButton(text, self)
            btn.setCheckable(True)
            btn.setCursor(QtCore.Qt.PointingHandCursor)
            btn.setProperty('tabNav', True)
            btn.setToolTip(text)
            btn.setAccessibleName(text)
            btn.setEnabled(index >= len(allowed) or bool(allowed[index]))
            btn.setSizePolicy(QtWidgets.QSizePolicy.Fixed, QtWidgets.QSizePolicy.Fixed)
            self.group.addButton(btn, index)
            self.flow.addWidget(btn)
            self.buttons.append(btn)
        self.group.buttonClicked[int].connect(self.activated)
        self.setFocusProxy(self.buttons[0] if self.buttons else None)

    def count(self):
        return len(self.options)

    def isEditable(self):
        return False

    def findText(self, text):
        if text in self.options:
            return self.options.index(text)
        if text in self._compact_options:
            return self._compact_options.index(text)
        return -1

    def currentIndex(self):
        return self.group.checkedId()

    def setCurrentIndex(self, index):
        self.group.setExclusive(False)
        for i, button in enumerate(self.buttons):
            button.setChecked(i == index)
        self.group.setExclusive(True)

    def reflow(self, available):
        fm = self.fontMetrics()
        pad = max(22, round(24))
        spacing = self.flow.spacing()
        full_width = sum(fm.horizontalAdvance(t) + pad for t in self.options) + spacing * max(0, len(self.options) - 1)
        use_compact = (available > 0 and full_width > available) or (available <= 0 and len(self.options) >= 7)
        if use_compact != self._compact:
            self._compact = use_compact
            labels = self._compact_options if use_compact else self.options
            for btn, text in zip(self.buttons, labels):
                btn.setText(text)
            self.flow.invalidate()
            self.updateGeometry()

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if self.width() > 0:
            self.reflow(self.width())


class ActionButton(QtWidgets.QPushButton):
    """Native button semantics with bounded, wrapping captions and Enter."""
    def __init__(self,text=''):
        super().__init__(text);policy=self.sizePolicy();policy.setHeightForWidth(True);self.setSizePolicy(policy)
    def heightForWidth(self,width):
        bounds=self.fontMetrics().boundingRect(QtCore.QRect(0,0,max(1,width-20),100000),QtCore.Qt.TextWordWrap|QtCore.Qt.TextWrapAnywhere,self.text())
        return max(32,bounds.height()+10)
    def sizeHint(self):
        size=super().sizeHint()
        # Quiet actions have smaller QSS padding than our text painter. Reserve
        # its 10 DIP insets too, so a short caption never orphans one glyph.
        width=max(size.width(),self.fontMetrics().horizontalAdvance(self.text())+24)
        if self.property('swatch'):width+=24
        size.setWidth(min(280,width));size.setHeight(self.heightForWidth(size.width()));return size
    def minimumSizeHint(self):return QtCore.QSize(min(80,self.sizeHint().width()),max(32,self.fontMetrics().height()+10))
    def keyPressEvent(self,event):
        if event.key() in (QtCore.Qt.Key_Return,QtCore.Qt.Key_Enter):
            if not event.isAutoRepeat():self.click()
            event.accept()
        else:super().keyPressEvent(event)
    def paintEvent(self,event):
        option=QtWidgets.QStyleOptionButton();self.initStyleOption(option);text=option.text;option.text=''
        painter = QtGui.QPainter(self)
        self.style().drawControl(QtWidgets.QStyle.CE_PushButton, option, painter, self)
        colors = widget_colors(self)
        if not self.isEnabled():
            role = 'disabledText'
        elif self.property('primary'):
            role = 'primaryText'
        elif self.property('destructive'):
            role = 'error'
        elif self.isChecked() or self.property('quietAction'):
            role = 'selectedText'
        else:
            role = 'text'
        painter.setPen(QtGui.QColor(colors[role]))
        painter.setFont(self.font())
        inset = 10
        if self.property('swatch'):
            painter.setRenderHint(QtGui.QPainter.Antialiasing)
            painter.setPen(QtGui.QColor(colors['comboBorder']))
            painter.setBrush(QtGui.QColor(self.property('swatch')))
            painter.drawEllipse(QtCore.QPointF(19, self.height()/2), 7, 7)
            painter.setPen(QtGui.QColor(colors[role]))
            inset = 32
        painter.drawText(self.rect().adjusted(inset, 4, -10, -4),
                         QtCore.Qt.AlignCenter | QtCore.Qt.TextWordWrap | QtCore.Qt.TextWrapAnywhere, text)


class HelpBubble(QtWidgets.QLabel):
    def __init__(self, owner=None):
        super().__init__(owner)
        self.setAttribute(QtCore.Qt.WA_TranslucentBackground);self.setAttribute(QtCore.Qt.WA_TransparentForMouseEvents)
        self.setTextFormat(QtCore.Qt.PlainText);self.setWordWrap(True);self.setMargin(8);self.setMaximumWidth(360)
        self.setAttribute(QtCore.Qt.WA_WindowPropagation)
    def resizeEvent(self,event):
        path=QtGui.QPainterPath();path.addRoundedRect(QtCore.QRectF(self.rect()),6,6);self.setMask(QtGui.QRegion(path.toFillPolygon().toPolygon()));super().resizeEvent(event)
    def paintEvent(self,event):
        painter=QtGui.QPainter(self);painter.setRenderHint(QtGui.QPainter.Antialiasing);painter.setCompositionMode(QtGui.QPainter.CompositionMode_Source);painter.fillRect(self.rect(),QtCore.Qt.transparent)
        colors = widget_colors(self.parentWidget())
        painter.setCompositionMode(QtGui.QPainter.CompositionMode_SourceOver);painter.setBrush(QtGui.QColor(colors['surface']));painter.setPen(QtGui.QColor(colors['border']));painter.drawRoundedRect(QtCore.QRectF(self.rect()).adjusted(.5,.5,-.5,-.5),6,6);painter.end();super().paintEvent(event)


class SettingSlider(QtWidgets.QSlider):
    committed=QtCore.pyqtSignal()
    def __init__(self):
        super().__init__(QtCore.Qt.Horizontal);self.pointer=False;self.setMinimumHeight(32)
        self.actionTriggered.connect(lambda action:self.committed.emit() if not self.pointer and not self.isSliderDown() else None)
        self.sliderReleased.connect(lambda:self.committed.emit() if not self.pointer else None)
    def mousePressEvent(self,event):
        if event.button()==QtCore.Qt.LeftButton and self.isEnabled():self.pointer=True
        super().mousePressEvent(event)
    def mouseReleaseEvent(self,event):
        commit=self.pointer and event.button()==QtCore.Qt.LeftButton and self.isEnabled()
        super().mouseReleaseEvent(event)
        if event.button()==QtCore.Qt.LeftButton:self.pointer=False
        if commit:self.committed.emit()
    def cancel_pointer(self):
        blocker=QtCore.QSignalBlocker(self);self.setSliderDown(False);self.pointer=False;del blocker
    def hideEvent(self,event):self.cancel_pointer();super().hideEvent(event)
    def changeEvent(self,event):
        if event.type()==QtCore.QEvent.EnabledChange and not self.isEnabled():self.cancel_pointer()
        super().changeEvent(event)


class GroupSurface(QtWidgets.QFrame):
    def paintEvent(self, event):
        super().paintEvent(event)
        group = self.parentWidget()
        painter = QtGui.QPainter(self);painter.setPen(QtGui.QColor(widget_colors(self)['divider']))
        positions = sorted({row.y() for row in group.rows if not row.isHidden()})
        for y in positions[1:]:painter.drawLine(12, y, self.width()-12, y)
        if group.columns == 2:painter.drawLine(self.width()//2, 8, self.width()//2, self.height()-8)


class SettingsGroup(QtWidgets.QWidget):
    def __init__(self, title='', columns=1):
        super().__init__();self.rows=[];self.columns=1;self.requested_columns=columns;self._layout_signature=None
        self.box=QtWidgets.QVBoxLayout(self);self.box.setContentsMargins(0,0,0,0);self.box.setSpacing(8)
        self.title=label(title);self.title.setProperty('section',True);self.title.setVisible(bool(title));self.box.addWidget(self.title)
        self.surface=GroupSurface(self);self.surface.setProperty('card',True);self.grid=QtWidgets.QGridLayout(self.surface)
        self.grid.setContentsMargins(0,0,0,0);self.grid.setSpacing(0);self.box.addWidget(self.surface)
    def add_row(self, row):
        self.rows.append(row);self.grid.addWidget(row,len(self.rows)-1,0)
    def refresh_rows(self, allow_columns=False, available=None):
        visible=[r for r in self.rows if not r.isHidden()]
        # Default 1040px window stays single-column. Wider canvases may use
        # two columns only when captions still fit at the actual font size.
        width=(available if available is not None and available>0 and (self.width()<200 or not self.isVisible())
               else min(self.width(),available) if available is not None else self.width())
        columns=2 if allow_columns and self.requested_columns==2 and width>=(615 if self.property("compactColumns") else 820) else 1
        if columns==2:
            col_available=width//2-90
            if any(getattr(r,'title',None) and r.title.fontMetrics().horizontalAdvance(r.title.text())>col_available*1.6 for r in visible):columns=1
        signature=(columns,tuple(visible))
        if signature==self._layout_signature:return
        self._layout_signature=signature;self.columns=columns
        while self.grid.count():self.grid.takeAt(0)
        for i,row in enumerate(visible):self.grid.addWidget(row,i//columns,i%columns)
        self.grid.setColumnStretch(0,1);self.grid.setColumnStretch(1,1 if columns==2 else 0)
        self.surface.update();self.updateGeometry()
    def set_unframed(self, value=True):
        self.surface.setProperty('card',not value);self.surface.style().unpolish(self.surface);self.surface.style().polish(self.surface)


class SettingRow(QtWidgets.QWidget):
    def __init__(self, title, control, help_text='', boolean=False):
        super().__init__();self.setProperty('settingRow',True);self.control=control;self.boolean=boolean
        self.setMinimumWidth(0);self.setMinimumHeight(56 if help_text else 40)
        box=QtWidgets.QVBoxLayout(self);box.setContentsMargins(12,8,12,8);box.setSpacing(4)
        self.line=QtWidgets.QBoxLayout(QtWidgets.QBoxLayout.LeftToRight);self.line.setSpacing(12);box.addLayout(self.line)
        self.title=label(title);self.words=self.title;self.help=label(help_text,True);self.help.setVisible(bool(help_text))
        self.line.addWidget(self.words,1 if boolean else 0);self.line.addWidget(control,0 if boolean else 1)
        box.addWidget(self.help)
        if boolean:self.title.installEventFilter(self)
    def eventFilter(self, obj, event):
        if obj is self.title and event.type()==QtCore.QEvent.MouseButtonRelease and event.button()==QtCore.Qt.LeftButton:
            if self.control.isEnabled():self.control.click()
            return True
        return super().eventFilter(obj,event)
    def reflow(self, available):
        stacked=available<560 and not self.boolean
        self.line.setDirection(QtWidgets.QBoxLayout.TopToBottom if stacked else QtWidgets.QBoxLayout.LeftToRight)
        self.words.setMinimumWidth(0);self.words.setMaximumWidth(16777215)
        if not stacked and not self.boolean:self.words.setFixedWidth(160)
        self.line.setStretch(0,1 if self.boolean else 0);self.line.setStretch(1,0 if self.boolean else 1)
    def set_help(self, text):
        self.help.setText(text);self.help.setVisible(bool(text));self.setMinimumHeight(56 if text else 40)


class ProfileColumns(QtWidgets.QWidget):
    """Equal profile cards with matching row heights, recalculated on layout changes."""
    def __init__(self):
        super().__init__();self.setObjectName('replyProfileColumns');self.setMinimumWidth(0)
        self.grid=QtWidgets.QGridLayout(self);self.grid.setContentsMargins(0,0,0,0);self.grid.setHorizontalSpacing(16)
        self.grid.setColumnStretch(0,1);self.grid.setColumnStretch(1,1)
        self.pairs={};self.groups=[];self.pending=False;self.sync_count=0
    def add_group(self,group,column):
        self.groups.append(group);self.grid.addWidget(group,0,column);group.installEventFilter(self);group.surface.installEventFilter(self);self.schedule()
    def add_profile_row(self,slot,column,row):
        self.pairs.setdefault(slot,{})[column]=row;row.installEventFilter(self);self.schedule()
    def eventFilter(self,obj,event):
        if event.type() in (QtCore.QEvent.LayoutRequest,QtCore.QEvent.FontChange):self.schedule()
        return False
    def resizeEvent(self,event):super().resizeEvent(event);self.schedule()
    def schedule(self):
        if self.pending:return
        self.pending=True;QtCore.QTimer.singleShot(0,self.sync_rows)
    def sync_rows(self):
        self.pending=False;self.sync_count+=1;width=max(1,(self.width()-16)//2-2);changed=False
        for pair in self.pairs.values():
            rows=[row for row in pair.values() if not row.isHidden()]
            if not rows:continue
            heights=[]
            for row in rows:
                layout=row.layout();height=layout.totalHeightForWidth(width) if layout.hasHeightForWidth() else layout.totalSizeHint().height()
                heights.append(max(layout.totalMinimumSize().height(),height))
            height=max(heights)
            for row in rows:
                if row.minimumHeight()!=height or row.maximumHeight()!=height:row.setFixedHeight(height);changed=True
        if changed:
            self.grid.invalidate();self.grid.activate()
            for group in self.groups:
                group.box.invalidate();group.box.activate();group.grid.invalidate();group.grid.activate()


class ActionRow(QtWidgets.QWidget):
    def __init__(self):
        super().__init__();self.flow=FlowLayout(self);self.flow.setContentsMargins(12,8,12,8)
    def add_action(self, button):self.flow.addWidget(button)


class DisclosureButton(QtWidgets.QToolButton):
    def __init__(self):
        super().__init__()
        self.setProperty('disclosure', True)

    def keyPressEvent(self, event):
        if event.key() in (QtCore.Qt.Key_Return,QtCore.Qt.Key_Enter):
            self.click();event.accept()
        else:super().keyPressEvent(event)


class DisclosureRow(QtWidgets.QWidget):
    changed=QtCore.pyqtSignal(bool)
    def __init__(self, title, content):
        super().__init__();self.caption=title;self.content=content;self.user_expanded=False;self._search_previous=None
        box=QtWidgets.QVBoxLayout(self);box.setContentsMargins(12,8,12,8);box.setSpacing(8)
        self.button=DisclosureButton();self.button.setCheckable(True);self.button.setToolButtonStyle(QtCore.Qt.ToolButtonTextBesideIcon)
        self.button.setText(title);box.addWidget(self.button)
        box.addWidget(content);self.button.toggled.connect(self.set_expanded);self.set_expanded(False)
    def set_expanded(self, expanded):
        blocker=QtCore.QSignalBlocker(self.button);self.button.setChecked(expanded);del blocker
        self.button.setArrowType(QtCore.Qt.DownArrow if expanded else QtCore.Qt.RightArrow)
        self.button.setAccessibleName(self.caption+('，已展开' if expanded else '，已折叠'))
        self.button.setAccessibleDescription('按 Enter 或空格展开、折叠补充说明')
        self.content.setVisible(expanded)
        if self._search_previous is None:self.user_expanded=expanded
        self.changed.emit(expanded);self.updateGeometry()
    def search_expansion(self, matched, searching):
        if searching and matched:
            if self._search_previous is None:self._search_previous=self.user_expanded
            self.set_expanded(True)
        elif not searching and self._search_previous is not None:
            before=self._search_previous;self._search_previous=None;self.set_expanded(before)


class GuideSteps(QtWidgets.QLabel):
    def __init__(self,text):
        super().__init__()
        self.setTextFormat(QtCore.Qt.RichText);self.setWordWrap(True);self.setMinimumWidth(0)
        self.setText(text)

    def setText(self,text):
        rows=[]
        for line in str(text).splitlines():
            lead,separator,body=line.partition('　')
            value=('<b>'+html.escape(lead)+'</b>&nbsp; '+html.escape(body)) if separator else html.escape(line)
            rows.append('<p style="margin:3px 0 7px 0">'+value+'</p>')
        super().setText(''.join(rows))


class GuideTopic(DisclosureRow):
    def __init__(self,title,summary,content):
        super().__init__(title,content)
        box=self.layout();box.removeWidget(self.button)
        head=QtWidgets.QHBoxLayout();head.setSpacing(12);head.addWidget(self.button)
        self.summary=label(summary,True);self.summary.setAlignment(QtCore.Qt.AlignRight|QtCore.Qt.AlignVCenter)
        head.addWidget(self.summary,1);box.insertLayout(0,head)
        self.button.setAccessibleDescription(summary+'。按 Enter 或空格展开。')
        self.button.setStyleSheet('font-weight:600;')

    def reflow(self,available):
        self.summary.setVisible(available>=480)


class PreviewCanvas(QtWidgets.QWidget):
    def __init__(self):
        super().__init__();self.image=QtGui.QImage();self.scale=0.0;self.setMinimumWidth(0);self.setFixedHeight(160)
    def set_scale(self,scale):
        """Image pixels per device pixel of a device-resolution preview
        (0 = unknown). Known: drawn 1:1 on device pixels (true on-screen size),
        only ever shrinking, in a box fitted to it; never enlarged."""
        self.scale=float(scale) if isinstance(scale,(int,float)) and 0<scale<=1 else 0.0
        if self.property("thumbnail"):self.setFixedHeight(150 if self.property("expanded") else 68)
        elif self.scale and not self.image.isNull():self.setFixedHeight(min(260,round(self.true_size().height())+16))
        else:self.setFixedHeight(160)
        self.update()
    def mouseReleaseEvent(self,event):
        if self.property("thumbnail") and event.button()==QtCore.Qt.LeftButton:
            self.setProperty("expanded",not self.property("expanded"))
            self.parentWidget().setFixedWidth(246 if self.property("expanded") else 120)
            self.set_scale(self.scale)
            row=self.parentWidget().parentWidget()
            if hasattr(row,"compact_height"):row.compact_height()
            return
        super().mouseReleaseEvent(event)

    def true_size(self):
        factor=self.scale*max(1.0,self.devicePixelRatioF())
        return QtCore.QSizeF(self.image.width()/factor,self.image.height()/factor)
    def paintEvent(self,event):
        painter=QtGui.QPainter(self);painter.setRenderHint(QtGui.QPainter.Antialiasing)
        colors = widget_colors(self)
        painter.setPen(QtGui.QColor(colors['border']));painter.setBrush(QtGui.QColor(colors['hover']));painter.drawRoundedRect(QtCore.QRectF(self.rect()).adjusted(.5,.5,-.5,-.5),6,6)
        if self.image.isNull():painter.setPen(QtGui.QColor(colors['secondary']));painter.drawText(self.rect(),QtCore.Qt.AlignCenter,'暂无预览')
        else:
            room=self.size()-QtCore.QSize(8,8)
            if self.scale:
                size=self.true_size().toSize()
                if size.width()>room.width() or size.height()>room.height():size.scale(room,QtCore.Qt.KeepAspectRatio)
            else:size=self.image.size();size.scale(room,QtCore.Qt.KeepAspectRatio)
            rect=QtCore.QRect(QtCore.QPoint((self.width()-size.width())//2,(self.height()-size.height())//2),size)
            painter.setRenderHint(QtGui.QPainter.SmoothPixmapTransform);painter.drawImage(rect,self.image)


class WallpaperPreview(QtWidgets.QWidget):
    def __init__(self,data='',status='',alt='',scale=None):
        super().__init__();self._data=None;self.decode_count=0;self._error=''
        box=QtWidgets.QVBoxLayout(self);box.setContentsMargins(0,0,0,0);box.setSpacing(4)
        self.canvas=PreviewCanvas();self.status=label('',True);box.addWidget(self.canvas);box.addWidget(self.status)
        self.setAccessibleName(alt or '壁纸预览');self.set_data(data,status,scale)
    def set_data(self,data,status='',scale=None):
        error=''
        if data!=self._data:
            self._data=data;self.canvas.image=QtGui.QImage()
            if data:
                try:
                    if not isinstance(data,str) or len(data)>((PREVIEW_BYTES+2)//3)*4:raise ValueError('预览超过大小限制')
                    raw=base64.b64decode(data,validate=True)
                    if len(raw)>PREVIEW_BYTES:raise ValueError('预览超过大小限制')
                    buffer=QtCore.QBuffer();buffer.setData(raw);buffer.open(QtCore.QIODevice.ReadOnly)
                    reader=QtGui.QImageReader(buffer);size=reader.size()
                    if bytes(reader.format()).lower()!=b'png' or not size.isValid() or size.width()*size.height()>PREVIEW_PIXELS or size.width()>1360 or size.height()>800:raise ValueError('预览格式或像素尺寸无效')
                    image=reader.read()
                    if image.isNull():raise ValueError('无法读取预览')
                    self.canvas.image=image;self.decode_count+=1
                except (ValueError,TypeError):error='预览不可用：图片损坏或超过限制。'
            self.canvas.update()
            self._error=error
        self.canvas.set_scale(scale)
        self.status.setText(self._error or status or ('真实静态预览' if not self.canvas.image.isNull() else '尚未提供预览'))
        self.status.setVisible(bool(self.status.text()) and (not self.canvas.property("thumbnail") or not self.canvas.image or self.canvas.image.isNull() or bool(self._error)))


class PathView(QtWidgets.QWidget):
    def __init__(self,value=''):
        super().__init__();row=QtWidgets.QHBoxLayout(self);row.setContentsMargins(0,0,0,0);row.setSpacing(4)
        self.path=QtWidgets.QLineEdit();self.path.setReadOnly(True);self.path.setMinimumWidth(0)
        self.full_path='';self.copy=DisclosureButton();self.copy.setText('复制路径');self.copy.setAccessibleName('复制完整路径');self.copy.clicked.connect(lambda:QtWidgets.QApplication.clipboard().setText(self.full_path))
        row.addWidget(self.path,1);row.addWidget(self.copy);self.set_value(value)
    def set_value(self,value):
        self.full_path=str(value);self.path.setToolTip(self.full_path);self.path.setProperty('helpText',self.full_path);self.path.setAccessibleName(self.full_path);self.copy.setEnabled(self.full_path.startswith('/'));self.elide()
    def elide(self):self.path.setText(self.path.fontMetrics().elidedText(self.full_path,QtCore.Qt.ElideMiddle,max(1,self.path.width()-20)))
    def resizeEvent(self,event):super().resizeEvent(event);QtCore.QTimer.singleShot(0,self.elide)


class WallpaperFileRow(QtWidgets.QWidget):
    def __init__(self,preview,files):
        super().__init__();self.preview=preview;self.files=files;self.line=QtWidgets.QBoxLayout(QtWidgets.QBoxLayout.LeftToRight,self)
        self.line.setContentsMargins(12,8,12,8);self.line.setSpacing(12);self.line.addWidget(preview);self.line.addWidget(files,1)
    def compact_height(self):
        if not self.preview.canvas.property("thumbnail"):return
        self.files.layout().invalidate()
        content_width=max(100,self.files.width())
        text_height=self.files.layout().heightForWidth(content_width)
        height=max(self.preview.canvas.height(),self.files.sizeHint().height(),text_height)
        if self.line.direction()==QtWidgets.QBoxLayout.TopToBottom:
            height=self.preview.canvas.height()+max(self.files.sizeHint().height(),text_height)+12
        self.setFixedHeight(height+16)

    def reflow(self,available):
        self.line.setDirection(QtWidgets.QBoxLayout.LeftToRight if available>=640 else QtWidgets.QBoxLayout.TopToBottom)
        if self.preview.canvas.property("thumbnail"):
            self.line.setDirection(QtWidgets.QBoxLayout.LeftToRight if available>=410 else QtWidgets.QBoxLayout.TopToBottom)
            self.preview.setFixedWidth(246 if self.preview.canvas.property("expanded") else 120)
            self.compact_height()
        else:self.preview.setFixedWidth(min(260,max(120,available-24)))


class PluginRow(QtWidgets.QWidget):
    def __init__(self,title,status,details,control=None,notice=''):
        super().__init__();self.caption=title;self.user_expanded=False;self._search_previous=None
        box=QtWidgets.QVBoxLayout(self);box.setContentsMargins(12,8,12,8);box.setSpacing(8)
        head=QtWidgets.QHBoxLayout();head.setSpacing(8);self.name=label(title);head.addWidget(self.name,1)
        self.button=DisclosureButton();self.button.setCheckable(True);self.button.setFixedSize(32,32)
        self.state=label(status,True);head.addWidget(self.state)
        head.addWidget(self.button)
        if control is not None:head.addWidget(control)
        box.addLayout(head);self.notice=label(notice,True);self.notice.setVisible(bool(notice));box.addWidget(self.notice)
        self.content=details;box.addWidget(details);self.button.toggled.connect(self.set_expanded);self.set_expanded(False);self.setMinimumHeight(52)
    def set_expanded(self,expanded):
        blocker=QtCore.QSignalBlocker(self.button);self.button.setChecked(expanded);del blocker
        self.button.setArrowType(QtCore.Qt.DownArrow if expanded else QtCore.Qt.RightArrow);self.content.setVisible(expanded)
        self.button.setAccessibleName(self.caption+('，已展开' if expanded else '，已折叠'))
        if self._search_previous is None:self.user_expanded=expanded
        self.updateGeometry()
    search_expansion=DisclosureRow.search_expansion
