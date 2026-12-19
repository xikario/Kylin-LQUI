"""Asynchronous module access. Every setting is still validated by its owner."""
import json
from pathlib import Path
from PyQt5 import QtCore, QtDBus
import sip

from appconfig import ROOT
MODULES = {
    'fences': ('桌面与小组件', 'org.ukui.fences', '◈'),
    'panel': ('任务栏与 Dock', 'org.ukui.AiStationPanel', '▰'),
    'launcher': ('开始菜单', 'org.ukui.kaishicaidan.v2', '▦'),
    'ai': ('AI 小站', 'org.ukui.LiquidCli', '✦'),
    'input': ('输入法', 'org.kde.impanel', '文'),
    'space': ('AI 空间', 'io.github.xikario.AiSpace', '◇'),
    'peony': ('文件管理与扩展', '', '▣'),
}

class _StatusRead(QtCore.QRunnable):
    def __init__(self, result):
        super().__init__()
        self.result = result

    def run(self):
        try:
            from status import collect
            data = collect()
        except Exception:
            data = {'ok': False, 'error': '读取模块状态失败，请点击刷新重试。'}
        try:
            self.result.emit(data)
        except RuntimeError:
            pass  # Settings closed during the read.


class Backend(QtCore.QObject):
    statusReady = QtCore.pyqtSignal(object)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.pending = set()
        self.status_callbacks = []
        self.statusReady.connect(self._finish_status, QtCore.Qt.QueuedConnection)

    def _finish_status(self, result):
        callbacks, self.status_callbacks = self.status_callbacks, []
        for callback in callbacks:
            callback(result)

    def call(self, module, method, args, callback):
        if module == 'peony':
            self.process(['/usr/bin/python3', str(Path(__file__).with_name('peony_adapter.py')), method] + args, callback)
            return
        message = QtDBus.QDBusMessage.createMethodCall(MODULES[module][1], '/org/kylin/Lqui/Settings', 'org.kylin.Lqui.SettingsModule', method)
        message.setArguments(args)
        message.setAutoStartService(False)
        watcher = QtDBus.QDBusPendingCallWatcher(QtDBus.QDBusConnection.sessionBus().asyncCall(message, 4000), self)
        self.pending.add(watcher)
        completed=[False]
        watchdog=QtCore.QTimer(watcher);watchdog.setSingleShot(True)
        def deliver(result):
            if completed[0]:return
            completed[0]=True;watchdog.stop();self.pending.discard(watcher);watcher.deleteLater();callback(result)
        def done():
            if completed[0]:return
            reply=QtDBus.QDBusPendingReply(watcher).reply()
            if reply.type()==QtDBus.QDBusMessage.ErrorMessage:
                name = reply.errorName().rsplit('.', 1)[-1]
                offline = name in ('ServiceUnknown','NameHasNoOwner')
                reason = ('offline' if offline else 'timeout' if name in ('NoReply','Timeout','TimedOut')
                          else 'permission' if name in ('AccessDenied','AuthFailed') else 'communication')
                text = {'offline':'模块尚未启动。', 'timeout':'响应超时，请刷新重试。',
                        'permission':'当前会话没有访问权限，请检查登录状态。',
                        'communication':'无法连接设置服务，请刷新重试。'}[reason]
                deliver({'ok':False,'offline':offline,'reason':reason,'error':text});return
            try:result=json.loads(reply.arguments()[0])
            except (IndexError,ValueError,TypeError):result={'ok':False,'error':'设置内容无法读取，请重试。'}
            deliver(result)
        watcher.finished.connect(done)
        watchdog.timeout.connect(lambda:deliver({'ok':False,'reason':'timeout','error':'读取超时，请点击刷新重试。'}));watchdog.start(5000)
        if watcher.isFinished():QtCore.QTimer.singleShot(0,done)

    def process(self, argv, callback):
        if argv == ['/usr/bin/python3', str(Path(__file__).with_name('status.py'))]:
            self.status_callbacks.append(callback)
            if len(self.status_callbacks) == 1:
                QtCore.QThreadPool.globalInstance().start(_StatusRead(self.statusReady))
            return
        process = QtCore.QProcess(self)
        self.pending.add(process)
        finished = [False]
        timer = QtCore.QTimer(process)
        timer.setSingleShot(True)
        def done(*unused):
            if finished[0] or sip.isdeleted(process): return
            finished[0] = True
            timer.stop()
            data = bytes(process.readAllStandardOutput())
            self.pending.discard(process)
            process.deleteLater()
            try:
                result = json.loads(data)
            except (ValueError, TypeError):
                result = {'ok': False, 'error': '读取失败，请检查组件是否安装完整。'}
            callback(result)
        process.finished.connect(done)
        process.errorOccurred.connect(lambda error: done() if error == QtCore.QProcess.FailedToStart else None)
        timer.timeout.connect(process.kill)
        process.start(argv[0], argv[1:])
        timer.start(180000 if "Activate" in argv else 10000)


class StationPlacement(QtCore.QObject):
    """Coalesce slider requests; the running drawer computes its own desktop rectangle."""
    def __init__(self, parent=None):
        super().__init__(parent)
        self.clock = QtCore.QElapsedTimer()
        self.clock.start()
        self.epoch = 0
        self.busy = False
        self.cancel()

    def cancel(self):
        self.epoch += 1
        self.wanted = None
        self.orbs = []
        self.panel_checked = -2000
        self.last_key = None
        self.bounds = None

    def request(self, size, screen, done):
        self.wanted = (size.width(), size.height(), screen, done)
        self._dispatch()

    def _read(self, service, path, method, args, reply):
        message = QtDBus.QDBusMessage.createMethodCall(service, path, service, method)
        message.setAutoStartService(False)
        message.setArguments(args)
        watcher = QtDBus.QDBusPendingCallWatcher(
            QtDBus.QDBusConnection.sessionBus().asyncCall(message, 1000), self)
        generation = self.epoch
        self.busy = True

        handled = False
        def complete():
            nonlocal handled
            if handled or sip.isdeleted(watcher):
                return
            handled = True
            result = QtDBus.QDBusPendingReply(watcher).reply()
            watcher.deleteLater()
            self.busy = False
            if generation == self.epoch:
                try:
                    data = json.loads(result.arguments()[0]) if result.type() != QtDBus.QDBusMessage.ErrorMessage else {}
                except (IndexError, TypeError, ValueError):
                    data = {}
                reply(data if isinstance(data, dict) else {})
            self._dispatch()

        watcher.finished.connect(complete)
        if watcher.isFinished():
            QtCore.QTimer.singleShot(0, complete)

    @staticmethod
    def _rect(data):
        if isinstance(data, dict) and all(type(data.get(k)) is int for k in ('x','y','width','height')):
            return QtCore.QRect(data['x'], data['y'], data['width'], data['height'])
        return QtCore.QRect()

    def _dispatch(self):
        if self.busy or self.wanted is None:
            return
        if self.clock.elapsed() - self.panel_checked >= 1000:
            def got_panel(data):
                self.panel_checked = self.clock.elapsed()
                self.last_key = None
                self.orbs = [self._rect(o) for o in data.get('orbs', []) if isinstance(o, dict) and o.get('visible')]
            self._read('org.ukui.AiStationPanel','/AiStation','State',[],got_panel)
            return

        width, height, screen, done = self.wanted
        orbs = [orb for orb in self.orbs if orb.isValid()]
        anchor = next((orb for orb in orbs if screen.contains(orb.center())), orbs[0] if orbs else QtCore.QRect())
        key = (width, height, *anchor.getRect())
        if key == self.last_key:
            self.wanted = None
            done(self.bounds)
            return

        def got_bounds(data):
            self.last_key = key
            self.bounds = self._rect(data)
            if self.wanted and self.wanted[:3] == (width, height, screen):
                callback = self.wanted[3]
                self.wanted = None
                callback(self.bounds)
        self._read('org.ukui.LiquidCli','/Cli','PreviewGeometry',list(key),got_bounds)
