"""Owned, keyboard-safe prompts for settings and the quick controls."""
from PyQt5 import QtCore as C, QtGui as G, QtWidgets as W

import popup_style
from ui_tokens import theme_colors


class Sheet(W.QDialog):
    def __init__(self, parent, title, *, glass=False, width=408):
        super().__init__(parent, C.Qt.Dialog | C.Qt.FramelessWindowHint | C.Qt.NoDropShadowWindowHint)
        self.setObjectName('settingsPrompt')
        self.setWindowTitle(title)
        self.setAttribute(C.Qt.WA_TranslucentBackground)
        self.glass = glass
        theme = 'dark' if glass else parent.property('settingsTheme')
        self.setProperty('settingsTheme', theme)
        self.colors = theme_colors(theme)
        self.setStyleSheet('''
            QDialog#settingsPrompt {background:transparent;}
            QLabel#promptTitle {font-size: %dpx; font-weight:600; color:%s;}
            QLabel#promptBody {color:%s;}
            QPushButton {padding: 6px 14px; border-radius: 10px;}
            QPushButton:focus {border: 2px solid %s; padding: 4px 12px; border-radius:10px;}
            QPushButton#confirm {background:%s;color:%s;font-weight:600;}
            QPushButton#confirm:hover {background:%s;}
            QPushButton#confirm[risky="true"] {background:#ba393b;color:white;}
            QPushButton#confirm[risky="true"]:hover {background:#a32e32;}
            QPushButton#confirm:disabled {background:%s;color:%s;}
        ''' % (round(17 * getattr(parent, 'ui_scale', 1)), self.colors['text'],
               '#ccd6df' if glass else self.colors['secondary'], self.colors['accent'],
               popup_style.ACCENT if glass else self.colors['primary'],
               '#0d322b' if glass else self.colors['primaryText'],
               '#b3f1df' if glass else self.colors['primaryHover'],
               self.colors['disabledSurface'], self.colors['disabledText']))
        screen = W.QApplication.screenAt(parent.frameGeometry().center()) or W.QApplication.primaryScreen()
        self.setFixedWidth(min(screen.availableGeometry().width() - 16, width))
        self.body = W.QVBoxLayout(self)
        self.body.setContentsMargins(36, 32, 36, 34)
        self.body.setSpacing(12)
        self.add_text(title, 'promptTitle')

    def add_text(self, text, name):
        label = W.QLabel(text)
        label.setObjectName(name)
        label.setTextFormat(C.Qt.PlainText)
        label.setWordWrap(True)
        self.body.addWidget(label)
        return label

    def add_buttons(self, action, cancel='取消', risky=False):
        line = W.QHBoxLayout()
        line.setSpacing(10)
        self.cancel = W.QPushButton(cancel)
        self.confirm = W.QPushButton(action)
        self.cancel.setObjectName('cancel')
        self.confirm.setObjectName('confirm')
        self.confirm.setProperty('risky', risky)
        self.confirm.clicked.connect(self.accept)
        self.cancel.clicked.connect(self.reject)
        for button in (self.cancel, self.confirm):
            button.setMinimumHeight(36)
            button.setAutoDefault(True)
            button.setCursor(C.Qt.PointingHandCursor)
            line.addWidget(button, 1)
        self.body.addSpacing(6)
        self.body.addLayout(line)
        self.cancel.setDefault(True)
        self.cancel.setFocus()

    def paintEvent(self, event):
        paint_surface(self, self.glass, self.colors)


def paint_surface(widget, glass=True, colors=None):
    painter = G.QPainter(widget)
    painter.setRenderHint(G.QPainter.Antialiasing)
    rect = C.QRectF(widget.rect()).adjusted(14, 14, -14, -14)
    for spread in range(1, 12):
        shadow = rect.translated(0, 3).adjusted(-spread, -spread, spread, spread)
        painter.fillPath(popup_style.shape(shadow, 22 + spread), G.QColor(0, 0, 0, 22 - spread * 2))
    if glass:
        fill = G.QLinearGradient(rect.topLeft(), rect.bottomRight())
        fill.setColorAt(0, G.QColor('#313f44'))
        fill.setColorAt(.55, G.QColor('#262e36'))
        fill.setColorAt(1, G.QColor('#20262e'))
        painter.fillPath(popup_style.shape(rect, 22), fill)
        popup_style.paint_edge(painter, rect, 22)
    else:
        painter.setPen(G.QPen(G.QColor(colors['border']), 1))
        painter.setBrush(G.QColor(colors['surface']))
        painter.drawPath(popup_style.shape(rect, 22))
    painter.end()


def confirm(parent, title, detail, action, *, cancel='取消', risky=False, glass=False):
    sheet = Sheet(parent, title, glass=glass, width=366 if glass else 438)
    sheet.add_text(detail, 'promptBody')
    sheet.add_buttons(action, cancel, risky)
    try:
        return sheet.exec_() == W.QDialog.Accepted
    finally:
        sheet.deleteLater()


class ColorSheet(Sheet):
    """Exact RGB selection with immediate local preview, committed once on OK."""
    def __init__(self, parent, initial):
        super().__init__(parent, '顶栏文字颜色', width=420)
        self.preview = W.QLabel('  CPU  24%      内存  8.0 GB')
        self.preview.setAlignment(C.Qt.AlignCenter)
        self.preview.setMinimumHeight(56)
        self.body.addWidget(self.preview)
        swatches = W.QHBoxLayout()
        for caption, value in [('白色','#ffffff'), ('银灰','#cbd5e1'), ('石墨','#253143'),
                               ('黑色','#111111'), ('天蓝','#8acaff'), ('薄荷','#95ebd2'),
                               ('暖黄','#ffda8a'), ('珊瑚','#ff9b95')]:
            chip = W.QToolButton()
            chip.setFixedSize(30, 30)
            chip.setAccessibleName(caption)
            chip.setToolTip(caption)
            chip.setStyleSheet('QToolButton{background:%s;border:1px solid #929cab;border-radius:15px;}'
                               'QToolButton:hover,QToolButton:focus{border:2px solid #357cf0;}' % value)
            chip.clicked.connect(lambda unused=False, v=value: self.show_color(G.QColor(v)))
            swatches.addWidget(chip)
        self.body.addLayout(swatches)
        self.channels = []
        for caption in ('红', '绿', '蓝'):
            row = W.QHBoxLayout()
            row.addWidget(W.QLabel(caption))
            slider = W.QSlider(C.Qt.Horizontal)
            slider.setRange(0, 255)
            slider.setAccessibleName(caption)
            readout = W.QLabel()
            readout.setFixedWidth(34)
            readout.setAlignment(C.Qt.AlignRight | C.Qt.AlignVCenter)
            row.addWidget(slider, 1)
            row.addWidget(readout)
            self.body.addLayout(row)
            self.channels.append((slider, readout))
            slider.valueChanged.connect(self.from_sliders)
        self.hex = W.QLineEdit()
        self.hex.setAccessibleName('十六进制颜色')
        self.hex.setPlaceholderText('#RRGGBB')
        self.hex.setValidator(G.QRegularExpressionValidator(C.QRegularExpression('#[0-9a-fA-F]{6}'), self.hex))
        self.hex.textEdited.connect(self.from_text)
        self.body.addWidget(self.hex)
        self.add_buttons('使用此颜色')
        self.show_color(initial if initial.isValid() else G.QColor('#ffffff'))
        self.confirm.setDefault(True)
        self.hex.setFocus()
        self.hex.selectAll()

    def from_text(self, text):
        self.confirm.setEnabled(self.hex.hasAcceptableInput())
        if self.confirm.isEnabled():
            self.show_color(G.QColor(text), False)

    def from_sliders(self):
        self.show_color(G.QColor(*(slider.value() for slider, _ in self.channels)))

    def show_color(self, color, update_text=True):
        self.color = color
        for (slider, label), value in zip(self.channels, color.getRgb()[:3]):
            with C.QSignalBlocker(slider):
                slider.setValue(value)
            label.setText(str(value))
        if update_text:
            self.hex.setText(color.name())
        self.confirm.setEnabled(True)
        bg = '#202934' if color.lightness() > 128 else '#e1e9f1'
        self.preview.setStyleSheet('background:%s;color:%s;border-radius:12px;font-weight:600;' % (bg, color.name()))
