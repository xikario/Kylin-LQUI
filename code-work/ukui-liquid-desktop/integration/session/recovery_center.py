#!/usr/bin/python3
"""On-demand UKUI repair window. No dependency on Shell, panel or settings IPC."""
import json
from pathlib import Path
import sys
from PyQt5 import QtCore as C, QtWidgets as W, QtDBus as D, QtGui as G

APP_ID='kylin-lqui-recovery'
SERVICE='org.ukui.LquiRecovery'
HELPER=Path(__file__).resolve().with_name('recovery.py')


class RecoverySurface(W.QDialog):
    """The emergency UI must work even if the settings package is unavailable."""
    def __init__(self, parent=None):
        super().__init__(parent, C.Qt.Dialog | C.Qt.FramelessWindowHint)
        self.setAttribute(C.Qt.WA_TranslucentBackground)
        self.drag_origin = None

    def paintEvent(self, event):
        painter = G.QPainter(self)
        painter.setRenderHint(G.QPainter.Antialiasing)
        painter.setBrush(G.QColor('#f4f5f8'))
        painter.setPen(G.QColor('#d1d8e1'))
        painter.drawRoundedRect(C.QRectF(self.rect()).adjusted(.5, .5, -.5, -.5), 18, 18)
        painter.end()

    def mousePressEvent(self, event):
        if event.button() == C.Qt.LeftButton and event.y() < 58:
            self.drag_origin = event.globalPos() - self.pos()
        else:
            super().mousePressEvent(event)

    def mouseMoveEvent(self, event):
        if self.drag_origin is not None and event.buttons() & C.Qt.LeftButton:
            self.move(event.globalPos() - self.drag_origin)

    def mouseReleaseEvent(self, event):
        self.drag_origin = None


class Recovery(RecoverySurface):

    def __init__(self):
        super().__init__()
        self.setWindowTitle('桌面与恢复 · Kylin-LQUI')
        self.setWindowIcon(G.QIcon(str(HELPER.with_name(APP_ID+'.svg'))))
        self.setMinimumWidth(462)
        self.resize(532,395)
        self.setStyleSheet('''QDialog{background:transparent} QLabel{color:#233041;font-size:14px}
            QLabel#title{font-weight:bold;font-size:21px} QLabel#info{font-size:13px;color:#486076}
            QFrame#card{background:#fff;border:1px solid #dfe5ec;border-radius:16px}
            QPushButton{color:#195aa0;background:#eef5ff;border:1px solid transparent;border-radius:10px;padding:7px 12px;font-size:13px}
            QPushButton:hover{background:#deecfe} QPushButton:focus{border-color:#1767b4}
            QPushButton#repair{color:white;font-weight:bold;background:#166acc} QPushButton#repair:hover{background:#1256ae}
            QPushButton#closeWindow{background:transparent;color:#435266;font-size:19px;padding:0;}
            QPushButton#closeWindow:hover{background:#e0e6ee;}
            QPlainTextEdit{background:white;color:#233041;border:1px solid #d6dee8;border-radius:10px;padding:8px;}
            QCheckBox{color:#42556a;spacing:7px;} QCheckBox::indicator{width:14px;height:14px;border-radius:5px;border:1px solid #96a8ba;background:white;}
            QCheckBox::indicator:checked{background:#166acc;border:3px solid #cde1fa;}
            QPushButton:disabled,QPushButton#repair:disabled{color:#8293a7;background:#e6eaf0}''')
        self.process=None
        self.menu_running = False
        self.buttons={}
        self.rows={}
        layout=W.QVBoxLayout(self);layout.setContentsMargins(20,18,20,18);layout.setSpacing(12)
        header=W.QHBoxLayout();layout.addLayout(header)
        title=W.QLabel('桌面与恢复');title.setObjectName('title');header.addWidget(title);header.addStretch()
        keys=W.QLabel('Ctrl + Alt + Shift + P');keys.setObjectName('info');header.addWidget(keys)
        close = W.QPushButton('×')
        close.setObjectName('closeWindow')
        close.setAccessibleName('关闭恢复中心')
        close.setFixedSize(30, 30)
        close.setAutoDefault(False)
        close.clicked.connect(self.reject)
        header.addWidget(close)
        self.info=W.QLabel('正在检查当前会话…');self.info.setWordWrap(True);self.info.setObjectName('info')
        self.info.setTextFormat(C.Qt.PlainText);layout.addWidget(self.info)
        card=W.QFrame();card.setObjectName('card');grid=W.QGridLayout(card);grid.setContentsMargins(15,13,15,13)
        grid.setVerticalSpacing(15);grid.setColumnStretch(0,1);layout.addWidget(card)
        for i,(label,buttons) in enumerate([('桌面文件',[('fences','启动 Fences'),('native','恢复原生桌面')]),
                                           ('任务栏',[('panel','液态任务栏'),('original','原生任务栏')]),
                                           ('开始菜单',[('menu','重新启动')])]):
            name=W.QLabel('<b>'+label+'</b>');grid.addWidget(name,2*i,0)
            self.rows[i]=W.QLabel('检测中');self.rows[i].setObjectName('info');grid.addWidget(self.rows[i],2*i+1,0)
            for j,(action,text) in enumerate(buttons):grid.addWidget(self.button(action,text),2*i,1+j,2,1)
        self.advanced=W.QCheckBox('开发者选项');layout.addWidget(self.advanced)
        trial=self.button('trial','临时接管 60 秒 · 仅限双桌面调试');layout.addWidget(trial);trial.hide()
        self.advanced.toggled.connect(trial.setVisible)
        footer=W.QHBoxLayout();layout.addLayout(footer)
        footer.addWidget(self.button('logs','诊断信息'));footer.addWidget(self.button('status','重新检测'));footer.addStretch()
        primary=self.button('rescue','恢复缺失组件');primary.setObjectName('repair');footer.addWidget(primary)
        self.timer=C.QTimer(self);self.timer.setInterval(5000);self.timer.timeout.connect(lambda:self.request('status'))
        self.timer.start();self.request('status')

    @C.pyqtSlot()
    def present(self):
        self.showNormal();self.raise_();self.activateWindow()
        self.request('status')

    def button(self,action,text):
        button=W.QPushButton(text);button.setAutoDefault(False)
        button.clicked.connect(lambda:self.request(action));self.buttons[action]=button
        return button

    def reject(self):
        if self.process and self.action not in ('status','logs'):return
        super().reject()

    def prompt(self, title, message, action='', logs=False):
        self.timer.stop()
        view = RecoverySurface(self)
        view.setWindowTitle(title)
        layout = W.QVBoxLayout(view)
        layout.setContentsMargins(22, 18, 22, 20)
        layout.setSpacing(16)
        heading = W.QLabel(title)
        heading.setObjectName('title')
        layout.addWidget(heading)
        if logs:
            view.resize(700, 440)
            text = W.QPlainTextEdit()
            text.setReadOnly(True)
            text.setPlainText(message)
        else:
            view.setFixedWidth(410)
            text = W.QLabel(message)
            text.setTextFormat(C.Qt.PlainText)
            text.setWordWrap(True)
        layout.addWidget(text, 1)
        buttons = W.QHBoxLayout()
        buttons.addStretch()
        cancel = W.QPushButton('取消' if action else '关闭')
        cancel.clicked.connect(view.reject)
        cancel.setDefault(True)
        cancel.setFocus()
        buttons.addWidget(cancel)
        if action:
            apply = W.QPushButton(action)
            apply.setObjectName('repair')
            apply.clicked.connect(view.accept)
            buttons.addWidget(apply)
        layout.addLayout(buttons)
        try:
            return view.exec_() == W.QDialog.Accepted
        finally:
            view.deleteLater()
            self.timer.start()

    def request(self,action):
        if self.process or W.QApplication.activeModalWidget() not in (None, self):return
        if action not in ('status','logs','rescue'):
            title, detail, caption = {
                'menu': ('重新启动开始菜单？', '开始菜单会短暂关闭，已打开的应用不受影响。', '重新启动')
                        if self.menu_running else ('启动开始菜单？', '启动后可从任务栏打开开始菜单。', '启动'),
                'native': ('恢复原生桌面？', '请先完成 Fences 中的文件操作，并关闭相关对话框。', '恢复原生桌面'),
                'fences': ('切换到 Fences？', 'Fences 将接管桌面，原生桌面图标会暂时隐藏。', '切换到 Fences'),
                'panel': ('切换到液态任务栏？', '任务栏会短暂消失。切换仅对本次登录生效。', '切换任务栏'),
                'original': ('切换到原生任务栏？', '任务栏会短暂消失。切换仅对本次登录生效。', '切换任务栏'),
                'trial': ('让 Fences 临时接管桌面？', '仅用于双桌面调试，试运行时间为 60 秒。', '开始试运行'),
            }[action]
            if not self.prompt(title, detail, caption):
                return
        if self.process:return
        self.action=action
        if action!='status':self.timer.stop()
        if action!='status':self.info.setText('正在处理，请稍候…')
        self.process=C.QProcess(self)
        self.process.finished.connect(self.finished)
        self.process.errorOccurred.connect(lambda e:self.finished() if e==C.QProcess.FailedToStart else None)
        timer=C.QTimer(self.process);timer.setSingleShot(True);timer.timeout.connect(self.process.kill);timer.start(90000 if action!='status' else 8000)
        self.process.start(sys.executable,['-B',str(HELPER),action])

    def finished(self,*args):
        process=self.process
        if not process:return
        self.process=None
        process.deleteLater()
        self.timer.start()
        try:data=json.loads(bytes(process.readAllStandardOutput()))
        except ValueError:data={}
        if not data.get('ok'):
            self.info.setText(data.get('error','无法确认组件状态，请重新检测'))
            if self.action!='status':self.prompt('操作未完成',self.info.text())
            return
        if 'logs' in data:
            self.prompt('当前会话 · 诊断信息', data['logs'], logs=True)
            self.request('status')
            return
        f,n,p,m=bool(data['fences']),data['native'],data['visibleTaskbarHosts']==1,data['menu']
        self.rows[0].setText('双桌面 · 调试中' if f and n else 'Fences 已显示' if f else '原生 Peony 已显示' if n else '未检测到桌面')
        self.rows[1].setText({'liquid-panel':'液态任务栏已显示','native-panel':'原生任务栏已显示','independent':'独立 Dock 已显示'}.get(data['taskbar'],'状态异常') if p else '未检测到唯一任务栏')
        self.rows[2].setText('已连接' if m else '未连接')
        self.menu_running = bool(m)
        self.buttons['menu'].setText('重新启动' if m else '启动菜单')
        self.buttons['native'].setEnabled(not n or f);self.buttons['fences'].setEnabled(not f or n)
        self.buttons['panel'].setEnabled(not p or data['taskbar']!='liquid-panel')
        self.buttons['original'].setEnabled(not p or data['taskbar']!='native-panel')
        self.buttons['trial'].setEnabled(f and n and not data['trial'])
        self.buttons['rescue'].setEnabled(not ((f or n) and p and m))
        if data.get('taskbarHosts', 0) > 1:
            self.buttons['panel'].setEnabled(False)
            self.buttons['original'].setEnabled(False)
            self.buttons['rescue'].setEnabled(not ((f or n) and m))
            self.info.setText('检测到多个任务栏，已暂停任务栏切换。请查看诊断信息。')
        else:
            self.info.setText('可恢复缺失的组件。桌面缺失时优先显示原生桌面。' if self.buttons['rescue'].isEnabled() else '组件均可用。切换仅对本次登录生效。')


class Activation(D.QDBusAbstractAdaptor):
    C.Q_CLASSINFO('D-Bus Interface',SERVICE)

    @C.pyqtSlot()
    def present(self):
        self.parent().present()


if __name__=='__main__':
    W.QApplication.setAttribute(C.Qt.AA_EnableHighDpiScaling)
    app=W.QApplication([APP_ID, *sys.argv[1:]])
    app.setApplicationName(APP_ID)
    app.setDesktopFileName(APP_ID)
    bus=D.QDBusConnection.sessionBus()
    if bus.isConnected() and not bus.registerService(SERVICE):
        bus.call(D.QDBusMessage.createMethodCall(SERVICE,'/Recovery',SERVICE,'present'),D.QDBus.NoBlock)
        sys.exit(0)
    window=Recovery();activation=Activation(window);bus.registerObject('/Recovery',window,D.QDBusConnection.ExportAdaptors)
    window.show();sys.exit(app.exec_())
