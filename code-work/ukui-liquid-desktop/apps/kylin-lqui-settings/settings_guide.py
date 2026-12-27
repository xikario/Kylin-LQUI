"""Offline navigation metadata. Never persist or index user values or credentials."""
from typing import NamedTuple


class Target(NamedTuple):
    page: str
    caption: str
    field: str = ''
    tab: str = ''
    aliases: str = ''


PAGES = {
    'overview': '桌面概览', 'integration': '帮助与常见问题',
    'fences:appearance': '液态外观', 'fences:icons': '图标与文字', 'fences:layout': '分区与布局',
    'fences:wallpaper': '壁纸与配色', 'fences:widgets': '桌面小组件', 'fences:session': '桌面与恢复',
    'fences:monitor': '系统监视', 'fences:clock': '时钟与倒计时', 'fences:music': '音乐播放器',
    'fences:topbar': '顶部资源条', 'fences:calendar': '日历与待办', 'fences:activity': '活动统计',
    'fences:sync': '文件同步', 'fences:help': '桌面使用指南', 'panel:layout': '任务栏布局与托盘',
    'panel:material': '任务栏材质', 'panel:effects': '窗口与动画', 'launcher:general': '开始菜单',
    'input:general': '输入法', 'ai:general': 'AI 小站', 'space:general': 'AI 空间',
    'peony:general': '文件管理', 'peony:terminal': '文件夹终端', 'peony:plugins': '文件管理器扩展',
}

# Pairs use stable form names when available. Older, unnamed fields use the
# displayed caption. Tab titles (not ordinal positions) survive reordering.
GROUPS = {
    'overview': [('全局特效', 'effects', '液态特效 性能 档位 卡顿 均衡 轻量 省电 GPU 投屏 鼠标追光 玻璃明暗 浅色 深色 跟随壁纸'),
                 ('模块诊断', 'diagnostics', '进程 内存 PID PSS 登录启动 开机启动 自启动 运行状态')],
    'panel:layout': [
        ('任务栏居中','liquidPanelCentered','底部居中 全宽'), ('任务栏长度','liquidPanelCenteredLength','基础长度 宽度'),
        ('自动延长','liquidDockAutoExpand','应用增多'), ('延长上限','liquidDockMaximumLength','最大长度'),
        ('底板圆角','liquidPanelRadius','任务栏圆角'), ('系统控制区','liquidSystemControlsEnabled','网络 音量 电源 紧凑'),
        ('温度与峰值','liquidDockTemperature','TEMP PEAK'), ('上下行网速','liquidDockBandwidth','带宽 实时网速'),
        ('Claude 用量','liquidDockClaudeQuota','5H 7D 额度 配额 5小时 7天'),
        ('通知历史','liquidNotificationHistory','保留通知'), ('统一图标','liquidUniformAppIcons','应用图标'),
        ('图标主题','liquidIconTheme','全桌面图标'), ('自适应排列','liquidDockAdaptive','图标间距'),
        ('点击反馈','liquidDockClickFeedback','点击图标轻反馈'), ('悬停放大','liquidDockHoverMagnification','图标变大 悬停时放大图标 鼠标放大'),
        ('悬停气泡','liquidDockHoverBubble','浮动气泡 应用名 气泡 悬停提示 Mac'),
        ('托盘列数','liquidTrayMaxColumns','隐藏图标'), ('减弱动画','liquidPanelReducedMotion','Dock 动画'),
        ('恢复任务栏默认值','liquidPanelResetDefaults','重置任务栏 恢复布局')],
    'panel:material': [('材质预设','liquidMaterialPreset_liquid','清透液态 磨砂玻璃 柔和玻璃'),
        ('背景清晰度','liquidPanelClarity','模糊'), ('透光边缘','liquidPanelStrength','折射'),
        ('边缘反光','liquidPanelHighlight','高光'), ('背景压暗','liquidPanelShade','深浅'),
        ('壁纸色彩','liquidPanelChroma','饱和度'), ('透出后方窗口','liquidPanelSeeThrough','透视开关'),
        ('窗口透视','liquidPanelTransparency','透明度'), ('鼠标追光','liquidPanelPointerHighlight','指针高光'),
        ('跟随壁纸','liquidPanelFollowWallpaper','背景'), ('恢复材质','liquidPanelResetMaterial','推荐值')],
    'panel:effects': [('最小化动画','liquidWindowMagicLamp','魔壶效果'), ('动画时长','liquidWindowMagicDuration','动画速度'),
                      ('最大化动画','liquidWindowMaximize','还原动画'), ('图形兼容性','liquidWindowBackendInfo','OpenGL 合成后端')],
    'fences:appearance': [('分区液态玻璃','fenceLiquidGlass','Fences 玻璃'),('分区通透度','glassScrim','透明度 磨砂 玻璃通透档位'),('减少动态效果','reduceMotion','动画')],
    'fences:layout': [('编辑分区','layoutEditButton','移动分区 调整分区'), ('图标大小','图标大小','图标变大 网格'), ('备份布局','导出布局…','导出布局'),('导入布局','导入布局…','恢复布局')],
    'fences:icons': [('图标外观','iconVisualStyle','图标样式'),('玻璃强度','iconGlassStrength','图标透明度'),('桌面字体','desktopFontFamily','文字'),('桌面字号','desktopFontSize','字体大小'),('文字颜色','desktopFontColor','字体颜色')],
    'fences:wallpaper': [('壁纸类型','wallpaperKind','静态 动态 桌面背景'),('视频壁纸','videoWallpaperPath','动态壁纸'),('主题配色','themePreset','颜色')],
    'fences:session': [('恢复桌面和任务栏','','桌面没了 任务栏没了 开始菜单打不开 恢复原版 原生桌面 原生任务栏 修复 重启任务栏 Ctrl Alt Shift P')],
    'fences:widgets': [('组件登录启动','','开机启动 自启动 随 Fences 启动 当前显示')],
    'fences:clock': [('时钟样式','clockFaceStyle','表盘'),('天气','clockWeather','天气预报'),('城市','clockCity','天气城市'),('天气详情','clockWeatherDetails','湿度'),('预报站号','clockForecastStation','气象站')],
    'fences:topbar': [('启用顶部资源条','resourceBarEnabled','顶栏'),('文字颜色','barTextColor','顶栏颜色'),('显示屏幕','resourceBarScreen','显示器')],
    'fences:monitor': [('透明度','monitorOpacity','不透明度'),('采样间隔','monitorSampleInterval','刷新频率')],
    'fences:music': [('播放器','musicClients','歌词 音乐'),('播放器服务','musicClientService','MPRIS')],
    'fences:activity': [('活动记录','activityRecordingEnabled','使用时间'),('资源采样','activityMetricsEnabled','性能'),('日志保留','activityLogRetention','历史')],
    'fences:calendar': [('折叠待办列表','折叠待办列表','农历 日程')],
    'launcher:general': [('开始图标','launcherStartIcon','麒麟小球'),('字体','launcherFont','菜单字体'),('字号','launcherFontSize','菜单字号'),('剪贴板历史','clipboardPersistence','加密保存 剪贴记录'),('身份验证','clipboardVerifyIdentity','密码')],
    'ai:general': [('助手入口','settingCornerEntry','AI小球 AI助手 任务栏AI助手'),('助手形象','settingPetCharacter','AI宠物 宠物形象'),('空闲动画','settingTaskbarPetIdleMotion','宠物动画'),
                   ('模型服务','settingBackend','AI后台'),('普通思考模型','settingModel','切换模型 默认模型'),('思考强度','settingEffort','推理'),('快问快答模型','settingQuickModel','快速回答'),
                   ('窗口宽度','settingWidth','窗口大小'),('窗口高度','settingHeight',''),('文字大小','settingFont','字号'),('截图翻译','settingTranslationLanguage','翻译语言'),
                   ('工作目录','settingDirectory','路径'),('启动命令','settingCommand','CLI命令'),('执行权限','settingPermissions','审批'),('登录时常驻','settingResident','开机启动 自启动'),('后台休眠','settingIdleStop','释放内存')],
    'peony:general': [('右键扩展','global:enable-peony-right-menu','Peony 菜单'),('显示文件扩展名','global:show-file-extension','后缀名'),('显示隐藏文件','global:show-hidden-file','隐藏文件'),('打开终端','global:show-open-terminal','右键终端')],
    'peony:terminal': [('嵌入终端','cli:enabled','Peony终端 文件夹终端'),('终端宽度','cli:widthPercent',''),('终端字号','cli:fontSize',''),('跟随 AI 小站','open-station','终端模型')],
}
# Remaining built-in rows; no values, filenames, server data or secret labels.
MORE = {
    'panel:layout': 'liquidPanelResetLayout:仅恢复布局 liquidPanelResetInteraction:恢复交互与托盘 liquidPanelResetPage:恢复布局与交互',
    'panel:material': 'liquidMaterialPreset_soft:柔和玻璃 liquidMaterialPreset_frosted:磨砂玻璃 liquidPanelRefreshMaterial:刷新材质',
    'panel:effects': 'liquidWindowBackendTrial:试用OpenGL动画 liquidWindowBackendRestore:恢复切换前的后端 liquidWindowMagicReset:恢复默认时长',
    'fences:monitor': 'monitorTitle:小组件标题 monitorFont:监视器字体 monitorFontSize:字体大小 monitorSortBy:进程排序 monitorCompact:紧凑视图 monitorFramework:显示框架进程 monitorCardGlow:增强卡片光感 monitorVisualResetDefaults:恢复小组件视觉默认值',
    'fences:appearance': 'refreshMaterialButton:刷新壁纸与液态材质 fencesAppearanceResetDefaults:恢复液态外观默认值',
    'fences:icons': 'openUnifiedIconTheme:全桌面图标主题 fenceIconPlates:分区图标液态底座 desktopFontBold:粗体 desktopFontItalic:斜体 desktopFontResetDefaults:恢复桌面字体默认值',
    'fences:layout': 'wallpaperMagnet:壁纸磁性画线 desktopGridResetDefaults:恢复桌面网格与图标尺寸默认值',
    'fences:clock': 'clockDateMode:日期显示',
    'fences:activity': 'activityMetricsInterval:采样间隔 activitySamplingResetDefaults:恢复采样默认值 activityHistoryDetails:查看活动记录',
    'fences:help': 'desktopVisibilityButton:切换到系统桌面 quitFencesButton:退出Fences',
    'fences:topbar': 'resourceBarAlign:屏幕顶部位置 resourceBarScale:显示比例 resourceBarMaterial:顶栏材质 barFontFamily:显示字体 barHideMaximized:最大化或全屏时隐藏 barMetric1:CPU barMetric4:GPU barMetric2:内存 barMetric16:温度 barMetric8:上下行网速',
    'fences:music': 'musicDetectedClients:正在运行的播放器 musicAddDetected:添加已运行的客户端 musicAddCustom:手动添加播放器 musicRemoveClient:移除播放器 musicClientName:播放器名称 musicClientProgram:播放器启动程序 musicIdentifyProgram:从运行进程识别',
    'fences:wallpaper': 'wallpaperChooseImage:更换图片 wallpaperClearImage:使用系统壁纸 videoWallpaperStart:选择视频 wallpaperImageMode:壁纸显示方式 wallpaperThemeButton:从壁纸取色 themeApplyExternal:选择主题文件 openSystemWallpaper:系统壁纸设置',
    'launcher:general': 'launcherReset:恢复默认图标和字体',
    'ai:general': 'settingDefaultReplyMode:默认问答模式 refreshModels:刷新模型 settingNormalFast:普通思考Fast settingQuickEffort:快问思考强度 settingQuickFast:快问快答Fast settingDelay:失焦后收起 settingContextLimit:压缩提示 restoreAppearanceDefaults:恢复小站外观与日常设置 clearConversation:清空聊天记录',
}
for page, rows in MORE.items():
    for pair in rows.split():
        name, title = pair.split(':')
        GROUPS.setdefault(page, []).append((title,name,''))

TABS = {
    'input:general': [('外观与界面','preset','输入法皮肤 候选窗预设 候选词 拼音 Rime 中州韵'),('字体','Fonts/Size','输入法字号 字体大小'),('尺寸与间距','Geometry/WindowWidth','候选窗宽度 行高 圆角'),('玻璃效果','Effects/Refraction','输入法透明度 折射'),('颜色','Colors/AutoContrast','输入法颜色 对比度')],
    'space:general': [('索引范围','索引目录','搜索目录 排除目录 隐藏目录'),('文件格式','','白名单 后缀名'),('更新策略','更新方式','定时更新 增量索引'),('外观','','AI空间主题 浅色 深色'),('知识库','知识库位置','建库向导 分段 片段长度'),('云端 OCR','cloudOcrEnabled','文字识别 扫描 PDF OCR模型'),('Skill','Skill 路径','本地技能'),('数据源','数据源配置文件','JSON 外部数据源')],
}
EXTRA = [Target('space:general','登录后启动 AI 空间','登录后启动 AI 空间','更新策略','开机启动 自启动'),
         Target('input:general','候选词数量','Interface/PageSize','外观与界面','每页候选数'),
         Target('input:general','显示候选词拼音','Interface/ShowCandidatePinyin','外观与界面','拼音'),
         Target('input:general','候选窗圆角','Geometry/CornerRadius','尺寸与间距','圆角半径')]

# Every built-in input tab can be searched even if Fcitx is not running.
for section, tab, controls in (
    ('Interface','外观与界面','Layout:排版方向 ShowPreedit:顶部输入栏 ShowAuxiliary:辅助提示 ShowLabels:候选序号 ShowPagingButtons:翻页按钮 ScrollToPage:滚轮翻页'),
    ('Fonts','字体','ChineseFamily:中文字体 LatinFamily:英文和拼音字体 HeaderSize:顶部输入栏字号 PinyinSize:候选拼音字号 CandidateSize:候选文字字号 Bold:粗体 Italic:斜体 LetterSpacing:字间距'),
    ('Geometry','尺寸与间距','WindowHeight:候选窗高度 MinWindowWidth:最小宽度 MaxWindowWidth:最大宽度 RowHeight:候选整体行高 PinyinGap:拼音与汉字间距 HeaderHeight:顶部输入栏高度 WindowPadding:上下留白 HorizontalPadding:顶部输入栏左右留白 ItemSidePadding:候选栏留白 ItemHorizontalPadding:候选项内边距 CandidateGap:候选间距 HeaderGap:输入栏与候选栏间距 ShadowSize:阴影大小'),
    ('Effects','玻璃效果','Shade:底色深度 Highlight:边缘高光 Chroma:色彩浓度'),
    ('Colors','颜色','Text:候选文字颜色 Header:拼音文字颜色 Accent:序号与光标 SelectedText:选中文字 Selection:选中框 Border:边框高光 Tint:玻璃染色'),
):
    for pair in controls.split():
        key, caption = pair.split(':')
        EXTRA.append(Target('input:general',caption,section+'/'+key,tab))
for key, caption in [('BaseUrl','接口地址'),('Model','OCR 模型'),('Mode','识别范围'),('Scope','目录白名单'),
                     ('MaxPages','单次最大页数'),('MaxTokens','单次 Token 上限'),('MinKiB','跳过小图阈值'),
                     ('Workers','并发路数'),('DisableThinking','关闭深度思考'),('ImportStation','导入 AI 小站模型配置')]:
    EXTRA.append(Target('space:general', caption, 'cloudOcr'+key, '云端 OCR'))
for tab, captions in [('更新策略',('定时更新间隔','保存设置后立即更新一次索引')),('索引范围',('排除目录','隐藏目录')),
                      ('知识库',('片段长度','上下文重叠','保存后打开建库向导')),('数据源',('编辑 JSON…',)),('Skill',('导出 Skill',))]:
    EXTRA.extend(Target('space:general',caption,caption,tab) for caption in captions)


def compact(text):
    return ''.join(text.casefold().split())


def search(query, catalog, cache):
    term = compact(query)
    if not term:
        return []
    entries = [Target(page, title) for page, title in PAGES.items()]
    for page, group in GROUPS.items():
        entries.extend(Target(page, title, name, '', words) for title, name, words in group)
    for page, tabs in TABS.items():
        entries.extend(Target(page, title, name, title, words) for title, name, words in tabs)
    entries.extend(EXTRA)
    for module, pages in catalog.items():
        for page in pages:
            key = module + ':' + page['id']
            if key not in PAGES:
                entries.append(Target(key, page.get('title', key)))
                if key.startswith('fences:fence:'):
                    entries.append(Target(key, page.get('title', '') + ' · 透明度', 'fenceOpacity'))
    for page, fields in cache.items():
        if page in TABS:
            continue
        for field in fields:
            if field.get('secret') or field['kind'] in ('note','heading','preview','tabs'):
                continue
            if field.get('name') and field.get('label'):
                entries.append(Target(page, field['label'], field['name']))
    ranked = {}
    for item in entries:
        title = compact(item.caption)
        words = [compact(word) for word in item.aliases.split()]
        if term == title: score = 0
        elif term in words: score = 1
        elif term in title: score = 2
        elif term in compact(item.aliases) or (item.field and term in compact(PAGES.get(item.page, '') + item.caption) and term not in compact(PAGES.get(item.page,''))): score = 3
        else: continue
        key = (item.page, item.field or item.caption, item.tab)
        if key not in ranked or score < ranked[key][0]:
            ranked[key] = (score, item)
    return [item for _, item in sorted(ranked.values(), key=lambda pair: pair[0])]


def panel_guidance(result, policy):
    """Display effective state; never modify or overwrite the module preferences."""
    fields = [dict(f) for f in result.get('fields', [])]
    values = {f.get('name'): f.get('value') for f in fields}
    level = policy.level()
    tier = {'balanced':'均衡','off':'关闭','lite':'轻量'}.get(level)
    reasons = []
    for field in fields:
        name = field.get('name','')
        if name == 'liquidPanelResetMaterial':
            field['label'] = '恢复当前材质推荐值…'
        if name == 'liquidPanelCenteredLength':
            field['help'] = '占屏幕宽度的比例。拖动时预览数值，松开后调整任务栏。' if values.get('liquidPanelCentered') else '先开启任务栏居中，才能调整长度。'
        if name == 'liquidDockMaximumLength' and not values.get('liquidDockAutoExpand'):
            field['help'] = '开启“应用增多时自动延长”后，可限制任务栏的最大长度。'
        if name.startswith('liquidPanelReset'):
            detail = field.get('help') or '将恢复当前材质的颜色、透视和光感参数，保留任务栏长度和固定应用。'
            if name == 'liquidPanelResetDefaults':
                detail = '任务栏将恢复全宽，重置圆角、材质、图标交互、动画和托盘列数。固定应用、系统控制区和图标主题不会改变。'
            field['confirm'] = detail
            continue
        pointer = name == 'liquidPanelPointerHighlight'
        interaction = name in ('liquidDockHoverMagnification','liquidDockClickFeedback')
        if not (pointer or interaction):
            continue
        reason = ''
        if tier:
            reason = '当前为“%s”档，切换到“完整”后可用。' % tier
        elif pointer and not policy.pointer_switch():
            reason = '请先在全局特效中开启“鼠标追光”。'
        elif interaction and not values.get('liquidDockAdaptive', True):
            reason = '请先开启本页的“应用图标自适应排列”。'
        elif interaction and policy.reduced_motion(values.get('liquidPanelReducedMotion', False)):
            reason = ('请先关闭本页的“减弱菜单与任务栏动画”。' if policy.motion() == 'system' and
                      values.get('liquidPanelReducedMotion') else '当前已关闭动画，可在全局特效中调整。')
        if reason:
            saved = field.get('value')
            field['_preference'] = saved
            field.update(enabled=False, value=0 if pointer else False)
            pref = str(saved) + '%' if pointer else ('开启' if saved else '关闭')
            field['help'] = '暂未生效 · 已保留：%s。%s' % (pref, reason)
            if reason not in reasons: reasons.append(reason)
    return dict(result, fields=fields), reasons
