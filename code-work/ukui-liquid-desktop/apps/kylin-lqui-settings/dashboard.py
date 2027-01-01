"""Read-only desktop overview. Process diagnostics are opt-in, not the home page."""
from PyQt5 import QtCore as C, QtWidgets as W
from ui_components import ActionButton, ActionRow, DisclosureRow, SettingsGroup, label
from effects_card import GlobalEffectsCard

NAMES = {'settings':'桌面设置', 'control-center':'控制中心', 'panel':'液态任务栏',
         'ai-station':'AI 小站', 'ai-space':'AI 空间', 'input-ui':'输入法候选窗',
         'fences':'桌面与分区', 'native-desktop':'原生桌面', 'launcher':'开始菜单',
         'resource-bar':'顶部资源条', 'liquid-dock':'独立 Dock', 'peony-manager':'文件管理扩展'}


def describe(item, running):
    key = item['id']
    if key == 'settings': return '正在使用'
    if key == 'control-center' and running: return '后台待命'
    if key == 'ai-space' and running:return '服务已就绪'
    if running: return '运行中'
    if key == 'native-desktop': return '备用桌面'
    if key in ('ai-space','peony-manager'): return '按需打开'
    if key in ('resource-bar','liquid-dock'): return '未启用' if item.get('startupState') != '已启用' else '未检测到进程'
    return '未检测到进程'


def overview(window, result):
    components = result.get('components', [])
    if not components:
        window.message.setText(result.get('error') or '无法读取桌面状态，请点右上角“刷新”。')
        return
    window.message.setText('')
    ids = [item['id'] for item in components]
    if window.signature != str(ids):
        widget = W.QWidget()
        layout = W.QVBoxLayout(widget); layout.setContentsMargins(0,0,0,12); layout.setSpacing(17)
        summary = window.card(layout)
        header = W.QHBoxLayout()
        window.summary_title = label(); window.summary_title.setProperty('section', True)
        header.addWidget(window.summary_title, 1)
        window.repair_link = ActionButton('查看与恢复')
        window.repair_link.clicked.connect(lambda: window.open_page('fences:session'))
        header.addWidget(window.repair_link); summary.addLayout(header)
        window.summary_detail = label('', True); summary.addWidget(window.summary_detail)
        shortcuts = ActionRow(); shortcuts.flow.setContentsMargins(0,4,0,2)
        for text, key in [('任务栏布局','panel:layout'),('壁纸与配色','fences:wallpaper'),
                          ('桌面小组件','fences:widgets'),('输入法','input:general'),('AI 小站','ai:general')]:
            button = ActionButton(text)
            button.clicked.connect(lambda checked=False, k=key: window.open_page(k))
            shortcuts.add_action(button)
        summary.addWidget(shortcuts)
        mid_grid = W.QGridLayout(); mid_grid.setContentsMargins(0,0,0,0); mid_grid.setHorizontalSpacing(16); mid_grid.setVerticalSpacing(17)
        window.effects_card = GlobalEffectsCard()
        group = SettingsGroup('模块与启动')
        layout.addLayout(mid_grid)
        window.overview_rows = {}
        details = W.QWidget(); lines = W.QVBoxLayout(details); lines.setContentsMargins(0,0,0,0)
        for item in components:
            key = item['id']; row = W.QWidget(); h = W.QHBoxLayout(row); h.setContentsMargins(12,10,12,10)
            name = label(NAMES.get(key, item['name'])); h.addWidget(name, 2)
            startup = label('', True); h.addWidget(startup, 3)
            state = label(); state.setAlignment(C.Qt.AlignRight | C.Qt.AlignVCenter); h.addWidget(state, 2)
            if key not in ('settings','native-desktop','liquid-dock','input-engine','compositor','peony-manager'):
                group.add_row(row)
            else:
                row.setParent(widget); row.hide()
            diag = label('', True); lines.addWidget(diag)
            window.overview_rows[key] = (state, startup, diag)
        group.refresh_rows()
        last_mode = [None]
        def reflow_overview(available):
            wide = available >= 920
            if last_mode[0] == wide:
                return
            last_mode[0] = wide
            while mid_grid.count():
                mid_grid.takeAt(0)
            if wide:
                mid_grid.addWidget(window.effects_card, 0, 0, C.Qt.AlignTop)
                mid_grid.addWidget(group, 0, 1, C.Qt.AlignTop)
                mid_grid.setColumnStretch(0, 1)
                mid_grid.setColumnStretch(1, 1)
            else:
                mid_grid.addWidget(window.effects_card, 0, 0)
                mid_grid.addWidget(group, 1, 0)
                mid_grid.setColumnStretch(0, 1)
                mid_grid.setColumnStretch(1, 0)
        widget._page_reflow = reflow_overview
        widget._overview_grid = mid_grid
        widget._overview_modules_group = group
        window.diagnostics = DisclosureRow('诊断详情 · 进程与内存', details)
        window.card(layout).addWidget(window.diagnostics)
        layout.addStretch(); window.set_content(widget); window.signature = str(ids)
    running = {item['id'] for item in components if item.get('processes')}
    warnings = []
    for keys, name in [(('panel','liquid-dock'),'任务栏'), (('fences','native-desktop'),'桌面'), (('launcher',),'开始菜单')]:
        if set(keys).intersection(ids) and not running.intersection(keys): warnings.append(name)
    if {'panel','liquid-dock'} <= running: warnings.append('多个任务栏进程')
    assessed = all(x in ids for x in ('panel','launcher','fences'))
    window.summary_title.setText('需要检查：' + '、'.join(warnings) if warnings else '桌面组件已就绪' if assessed else '常用设置')
    window.repair_link.setVisible(bool(warnings))
    window.summary_detail.setText('请到“桌面与恢复”重新检测，确认后再恢复缺失组件。' if warnings else
        '常用设置可从这里打开。遇到桌面或任务栏异常，按 Ctrl + Alt + Shift + P。')
    for item in components:
        key = item['id']; state, startup, diag = window.overview_rows[key]
        processes = item.get('processes', []); text = describe(item, bool(processes))
        if key == 'native-desktop' and 'fences' in running and not processes: text = '备用 · 当前由 Fences 接管'
        if key == 'liquid-dock' and 'panel' in running and not processes: text = '已使用任务栏，无需另开'
        state.setText(text)
        if state.property('running') != bool(processes):
            state.setProperty('running',bool(processes)); state.style().unpolish(state); state.style().polish(state)
        mode = item.get('startupState', '')
        startup.setText('登录时启动' if mode == '已启用' else '不随登录启动' if mode == '已关闭' else
                        '由桌面小组件管理' if key == 'resource-bar' else '按需打开' if key == 'ai-space' else mode)
        memory = item.get('pssKiB'); data = [NAMES.get(key,item['name']), text]
        if mode and key != 'native-desktop': data.append('登录启动：' + mode)
        if processes: data.append('PID ' + ', '.join(str(p['pid']) for p in processes))
        if memory is not None: data.append('PSS %.1f MiB' % (memory / 1024))
        features = [f['name'] + '：' + ('显示' if f['enabled'] else '隐藏') + ('，随桌面启动' if f['autoStart'] else '，手动打开') for f in item.get('features', [])]
        diag.setText('\n'.join(['  ·  '.join(data)] + features))
    window.effects_card.refresh()
    window.description.hide()
