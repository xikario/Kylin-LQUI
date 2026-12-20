"""Global liquid-effects card for the settings overview page.

One place to turn the shared effects down for every Kylin-LQUI module
(taskbar, desktop, start menu, control center). The input method keeps its
own page on purpose.
"""
from PyQt5 import QtCore, QtWidgets
import effects_policy
from design import Switch
from ui_components import SettingsGroup, SettingRow, RadioChoice, StatusLabel, label

LEVEL_OPTIONS = (('完整', 'full'), ('均衡', 'balanced'), ('轻量', 'lite'), ('关闭', 'off'))
LEVEL_HELP = {
    'full': '完整：全部液态效果，包括 GPU 折射、鼠标追光、悬停放大和完整动画。',
    'balanced': '均衡：保留 GPU 玻璃质感，停用鼠标追光等逐帧装饰，动画缩短到 70%。适合性能一般的电脑。',
    'lite': '轻量：玻璃改用 CPU 绘制，不再截屏取背景，关闭动画。适合显卡较弱、投屏或卡顿时。',
    'off': '关闭：不绘制液态玻璃，使用纯色底板，关闭动画。最省资源。',
}
# Stored values keep their meaning ('on' = reduce motion); only the labels
# say what the user gets, so the choice cannot be read backwards.
MOTION_OPTIONS = (('跟随系统', 'system'), ('完整', 'off'), ('关闭', 'on'))
TONE_OPTIONS = (('自动（智能自适应）', 'auto'), ('浅色清透', 'light'), ('深色通透', 'dark'))
TONE_HELP = {
    'auto': '自动：桌面分区、小组件与任务栏统一跟随壁纸明暗；控制中心、输入法、开始菜单等浮层随身后窗口内容自动适配。',
    'light': '浅色清透：桌面、分区、小组件、开始菜单、控制中心、任务栏、AI 小站与输入法统一使用冰白清透玻璃。',
    'dark': '深色通透：全桌面所有液态组件统一使用深邃通透玻璃。',
}


class GlobalEffectsCard(SettingsGroup):
    def __init__(self):
        super().__init__('液态特效（全局）')
        self.setObjectName('globalEffectsCard')

        self.level = RadioChoice([text for text, _ in LEVEL_OPTIONS])
        for button, (text, _) in zip(self.level.buttons, LEVEL_OPTIONS):
            button.setAccessibleName('效果档位：' + text)
        self.level.activated.connect(self.save_level)
        level_row = SettingRow('效果档位', self.level, LEVEL_HELP['full'])
        self.level_help = level_row.help
        self.add_row(level_row)

        self.tone = RadioChoice([text for text, _ in TONE_OPTIONS])
        for button, (text, _) in zip(self.tone.buttons, TONE_OPTIONS):
            button.setAccessibleName('玻璃明暗：' + text)
        self.tone.activated.connect(self.save_tone)
        tone_row = SettingRow('玻璃明暗', self.tone, TONE_HELP['auto'])
        self.tone_help = tone_row.help
        self.add_row(tone_row)

        self.motion = RadioChoice([text for text, _ in MOTION_OPTIONS])
        for button, (text, _) in zip(self.motion.buttons, MOTION_OPTIONS):
            button.setAccessibleName('动画：' + text)
        self.motion.activated.connect(self.save_motion)
        self.motion_row = SettingRow('动画', self.motion,
            '跟随系统：UKUI「减少动画」或各模块自己的开关任一开启时不播放动画。完整或关闭则统一覆盖所有模块。')
        self.add_row(self.motion_row)

        self.gpu = Switch('GPU 渲染液态玻璃')
        self.gpu.clicked.connect(lambda checked: self.save(effects_policy.set_gpu_allowed, checked))
        self.gpu_row = SettingRow('GPU 渲染', self.gpu, boolean=True)
        self.add_row(self.gpu_row)

        self.pointer = Switch('鼠标追光')
        self.pointer.clicked.connect(lambda checked: self.save(effects_policy.set_pointer_light, checked))
        self.pointer_row = SettingRow('鼠标追光', self.pointer, boolean=True)
        self.add_row(self.pointer_row)

        self.casting_switch = Switch('投屏时自动轻量')
        self.casting_switch.clicked.connect(lambda checked: self.save(effects_policy.set_casting_lite, checked))
        self.add_row(SettingRow('投屏时自动轻量', self.casting_switch,
            '使用 DP / HDMI 外接大屏或启动传屏助手时，临时关闭截屏取景和动画。结束后恢复原档位。', boolean=True))

        # Session status: automatic degradation or casting cap, with a way back.
        self.health_row = QtWidgets.QWidget(); line = QtWidgets.QHBoxLayout(self.health_row)
        line.setContentsMargins(12, 4, 12, 4); line.setSpacing(12)
        self.health_text = label('', True); line.addWidget(self.health_text, 1)
        self.restore = QtWidgets.QPushButton('恢复'); self.restore.setAccessibleName('恢复液态特效')
        self.restore.setToolTip('清除本次登录的故障记录，回到你选择的档位；再次出现故障会重新自动降级。')
        self.restore.clicked.connect(lambda: self.save(lambda _: effects_policy.clear_health(), None))
        line.addWidget(self.restore)
        self.box.addWidget(self.health_row)

        note = label('切换档位或明暗会同步全桌面所有液态组件（桌面分区、小组件、资源监视、开始菜单、控制中心、任务栏、AI 小站与输入法）。', True)
        note.setContentsMargins(12, 0, 12, 0)
        self.box.addWidget(note)
        self.status = StatusLabel(); self.status.setProperty('secondary', True); self.status.setContentsMargins(12, 0, 12, 0)
        self.box.addWidget(self.status)
        self.refresh_rows()
        self.refresh()

    def refresh(self):
        """Show the stored policy without writing it (another process may own it)."""
        chosen = effects_policy.user_level()
        level = effects_policy.level()          # effective, after automatic caps
        index = [value for _, value in LEVEL_OPTIONS].index(chosen)
        if self.level.currentIndex() != index:
            self.level.setCurrentIndex(index)
        self.level_help.setText(LEVEL_HELP[chosen])
        tone_value = effects_policy.tone()
        tone_index = [value for _, value in TONE_OPTIONS].index(tone_value)
        if self.tone.currentIndex() != tone_index:
            self.tone.setCurrentIndex(tone_index)
        self.tone_help.setText(TONE_HELP[tone_value])
        motion = [value for _, value in MOTION_OPTIONS].index(effects_policy.motion())
        if self.motion.currentIndex() != motion:
            self.motion.setCurrentIndex(motion)
        # Display effective values, never persist a temporary tier cap.
        for control, value in ((self.gpu, effects_policy.gpu_allowed()), (self.pointer, effects_policy.pointer_light()),
                               (self.casting_switch, effects_policy.casting_lite())):
            if control.isChecked() != value:
                blocker = QtCore.QSignalBlocker(control); control.setChecked(value); del blocker
        self.motion.setEnabled(level in ('full', 'balanced'))
        self.gpu.setEnabled(level in ('full', 'balanced'))
        self.gpu_row.set_help('关闭后使用 CPU 绘制，折射效果减弱。' if self.gpu.isEnabled() else '当前档位不使用 GPU，已保留你的偏好。')
        self.motion_row.set_help('跟随系统时，UKUI 或模块开启“减少动画”就会停用动画。' if self.motion.isEnabled() else '当前档位暂停动画，已保留你的选择。')
        self.pointer.setEnabled(level == 'full')
        self.pointer_row.set_help('允许任务栏、桌面分区和开始菜单按各自设置显示追光。' if level == 'full'
                                  else '当前档位暂停追光，已保留你的偏好。切换到“完整”后可用。')
        tripped = effects_policy.tripped()
        casting = effects_policy.casting() and effects_policy.casting_lite()
        if tripped:
            self.health_text.setText('已自动降到轻量：%s。本次登录内保持，重新登录或点「恢复」后回到你选的档位。'
                                     % (effects_policy.trip_reason() or '渲染故障'))
        elif casting:
            self.health_text.setText('正在投屏（%s）：临时使用轻量，投屏结束后自动恢复。' % (effects_policy.casting_app() or '投屏程序'))
        capped = (tripped or casting) and level != chosen
        self.health_row.setHidden(not capped)
        self.restore.setVisible(tripped)

    def save_level(self, index):
        self.save(effects_policy.set_level, LEVEL_OPTIONS[index][1])

    def save_tone(self, index):
        self.save(effects_policy.set_tone, TONE_OPTIONS[index][1])

    def save_motion(self, index):
        self.save(effects_policy.set_motion, MOTION_OPTIONS[index][1])

    def save(self, setter, value):
        ok = setter(value)
        self.status.setText('' if ok else '保存失败：请检查 ~/.config/kylin-lqui 的写入权限。')
        self.refresh()
