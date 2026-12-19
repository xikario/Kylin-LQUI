"""Wi-Fi credential sheet for the dark quick-settings surface."""
import html
from pathlib import Path
from PyQt5 import QtCore as C, QtGui as G, QtWidgets as W

import popup_style
from prompt_sheet import paint_surface
from glass_widgets import glyph
from system_backend import SystemBackend, valid_wifi_password


STYLE = '''
QDialog#networkPrompt {background: transparent;}
QLabel#networkName {font-size: 17px; font-weight: 600; color: #f7fafc;}
QLabel#networkInfo {font-size: 12px; color: #bac7d2;}
QLabel#networkMark {background: rgba(128,226,203,32); border-radius: 20px;}
QLineEdit#networkPassword {background: rgba(6,12,18,145); color: #f4f9fc;
    border: 1px solid #64717e; border-radius: 11px; padding: 0 5px; font-size: 14px;
    selection-background-color: #356f69; selection-color: white;}
QLineEdit#networkPassword:focus {border-color: #8bdbc6;}
QLineEdit#networkPassword QToolButton {background: transparent; padding: 0; border: none;}
QLabel#passwordError {color: #ffb7aa; font-size: 12px;}
QCheckBox#rememberNetwork {color: #e0e8ee; spacing: 7px; background: transparent;}
QCheckBox#rememberNetwork::indicator {width: 14px; height: 14px; border-radius: 5px;
    border: 1px solid #8e9daa; background: rgba(0,0,0,30);}
QCheckBox#rememberNetwork::indicator:checked {background: #257967; border-color: #77d6bd;
    image: url("%s");}
QCheckBox#rememberNetwork::indicator:focus {border-color: white;}
QPushButton {border: 1px solid rgba(255,255,255,16); border-radius: 11px;
    background: rgba(220,234,248,22); color: #eff4f9; font-size: 13px; padding: 0;}
QPushButton:hover {background: rgba(220,234,248,38);}
QPushButton:pressed {background: rgba(220,234,248,13);}
QPushButton#joinNetwork {background: #99e5cf; color: #0d322b; font-weight: 600;}
QPushButton#joinNetwork:hover {background: #b3f1df;}
QPushButton#joinNetwork:pressed {background: #7fceb8;}
QPushButton#joinNetwork:disabled {background: #365650; color: #b7d5cc;}
QPushButton:focus {border-color: #f2fffc; border-radius: 11px;}
''' % Path(__file__).with_name('check.svg').as_posix()


class WifiDialog(W.QDialog):
    def __init__(self, parent, network):
        super().__init__(parent, C.Qt.Dialog | C.Qt.FramelessWindowHint | C.Qt.NoDropShadowWindowHint)
        self.setObjectName('networkPrompt')
        self.setWindowTitle('连接 Wi-Fi')
        self.setAttribute(C.Qt.WA_TranslucentBackground)
        self.setStyleSheet(STYLE)
        self.setFixedWidth(min(334, parent.width()))
        body = W.QVBoxLayout(self)
        body.setContentsMargins(34, 33, 34, 33)
        body.setSpacing(0)
        header = W.QHBoxLayout()
        header.setSpacing(12)
        mark = W.QLabel()
        mark.setObjectName('networkMark')
        mark.setFixedSize(40, 40)
        mark.setAlignment(C.Qt.AlignCenter)
        mark.setPixmap(glyph('wifi', popup_style.ACCENT).pixmap(30, 30))
        header.addWidget(mark)
        words = W.QVBoxLayout()
        words.setSpacing(0)
        name = W.QLabel(self)
        name.setObjectName('networkName')
        name.setTextFormat(C.Qt.PlainText)
        name.setSizePolicy(W.QSizePolicy.Ignored, W.QSizePolicy.Preferred)
        name.ensurePolished()
        ssid = network['ssid']
        name.setText(name.fontMetrics().elidedText(ssid.replace('\n', ' '), C.Qt.ElideMiddle,
                                                    self.width() - 126))
        name.setAccessibleName(ssid)
        if name.text() != ssid:
            name.setToolTip('<qt>' + html.escape(ssid) + '</qt>')
        words.addWidget(name)
        band = network.get('band') or SystemBackend.wifi_band(network.get('frequency', 0))
        info = W.QLabel('  ·  '.join(['加密网络', band, '信号 %d%%' % network['strength']]))
        info.setTextFormat(C.Qt.PlainText)
        info.setObjectName('networkInfo')
        words.addWidget(info)
        header.addLayout(words, 1)
        body.addLayout(header)
        body.addSpacing(18)

        self.password = W.QLineEdit()
        self.password.setObjectName('networkPassword')
        self.password.setFixedHeight(42)
        self.password.setEchoMode(W.QLineEdit.Password)
        self.password.setPlaceholderText('输入 Wi-Fi 密码')
        self.password.setAccessibleName('Wi-Fi 密码')
        palette = self.password.palette()
        palette.setColor(G.QPalette.PlaceholderText, G.QColor('#adbcc9'))
        self.password.setPalette(palette)
        lock = self.password.addAction(glyph('lock', '#c5d3df'), W.QLineEdit.LeadingPosition)
        lock.setEnabled(False)
        self.reveal = self.password.addAction(glyph('eye'), W.QLineEdit.TrailingPosition)
        self.reveal.setText('显示密码')
        self.reveal.setCheckable(True)
        self.reveal.toggled.connect(self.toggle_password)
        body.addWidget(self.password)
        self.error = W.QLabel()
        self.error.setObjectName('passwordError')
        self.error.hide()
        body.addSpacing(10)
        self.remember = W.QCheckBox('记住这个网络')
        self.remember.setObjectName('rememberNetwork')
        self.remember.setChecked(True)
        options = W.QHBoxLayout()
        options.addWidget(self.remember)
        options.addStretch()
        options.addWidget(self.error)
        body.addLayout(options)
        body.addSpacing(20)
        buttons = W.QHBoxLayout()
        buttons.setSpacing(10)
        self.cancel = W.QPushButton('取消')
        self.join = W.QPushButton('连接')
        self.join.setObjectName('joinNetwork')
        for button in (self.cancel, self.join):
            button.setAutoDefault(False)
            button.setFixedHeight(36)
            buttons.addWidget(button, 1)
        body.addLayout(buttons)
        self.join.setDefault(True)
        self.join.setEnabled(False)
        self.cancel.clicked.connect(self.reject)
        self.join.clicked.connect(self.accept)
        self.password.textChanged.connect(self.edited)
        self.password.setFocus()
        self.adjustSize()

    def edited(self, text):
        self.join.setEnabled(bool(text))
        self.error.hide()

    def toggle_password(self, visible):
        self.password.setEchoMode(W.QLineEdit.Normal if visible else W.QLineEdit.Password)
        self.reveal.setIcon(glyph('eye-off' if visible else 'eye'))
        self.reveal.setText('隐藏密码' if visible else '显示密码')
        self.password.setFocus()

    def accept(self):
        if not valid_wifi_password(self.password.text()):
            size = len(self.password.text())
            self.error.setText('密码至少 8 位' if size < 8 else
                               '64 位须为十六进制' if size == 64 else '密码过长')
            self.error.show()
            self.password.setFocus()
            return
        super().accept()

    def paintEvent(self, event):
        paint_surface(self)
