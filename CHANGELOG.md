# 更新记录

统一仓库中的组件独立维护版本；历史桌面组件记录见 [桌面更新日志](code-work/ukui-liquid-desktop/CHANGELOG.md)，AI 空间记录见 [AI 空间更新日志](code-work/ai-space/CHANGELOG.md)。

## V2.2 · 2027-01-01 · Wi-Fi 加密锁图标、托盘防误触、Claude 配额倒计时与设置响应式布局

汇聚自 V2.1 以来的桌面体验更新、V11 适配与全量质检收口，并新增以下能力与改进：

- **控制中心加密 Wi-Fi 锁图标**：Wi-Fi 列表为所有非开放网络（`psk` / `sae` / `enterprise` / `unsupported`，含已连接与已保存网络）显示 16×16 矢量锁图标，开放网络不显示锁图标；浅色与深色液态玻璃切换时自动同步锁图标配色，Tooltip 补充安全类型说明，并新增 `test_wifi_lock_icon.py` 单元测试。
- **任务栏托盘防误触与 Claude 配额倒计时**：引入 `TrayDragThreshold.h` 加固托盘图标拖拽阈值避免点击误触拖拽；任务栏 AI 配额读数扩展剩余额度与重置倒计时展示（附 `tray_quota_test.cpp`）。
- **统一设置居中响应式布局**：优化 `kylin-lqui-settings` 主界面与总览页在不同窗口宽度下的居中与响应式排版（附 `test_responsive_layout.py`）。
- **同步合入 V2.1 之后的主分支更新**：包含 2026-12-27 全量质检 Round 1/2 与 Opus 复检收口、系统监控 `/proc` 读取修复与底栏气泡、开始按钮右键失焦关闭、Rime 候选排序规则与置顶词，以及 2026-12-22 的默认 `ukui-peony-blur-compat` 安装、AI 宠物缺失素材提示与 V11 笔记本适配。

## 主分支更新 · 2026-12-27 · 全量质检收口、监控读写修复与输入法候选排序

- **全量质检 Round 1 / Round 2 与 Opus 复检收口**：
  - **数据安全与崩溃防护**：修复 `FileClipboard::movePath` 跨盘移动时源目录删除中途失败误删目标副本的风险并补充 `cross_filesystem_move_test`；修复 `StartMenu::showAppContextMenu` 悬空引用、`DesktopIcon::finishInlineRename` `QPointer` 保护、`PanelController` DPR 变化重绘循环及 `StartMenu::hideMenu` 子菜单残留。
  - **安全与权限边界**：`calendar_snapshot.py` 校验 `work_todo.py` 及祖先目录属主与写权限（兼容 `umask 0002` 用户私有组与 sticky 父目录，拒绝全局可写/共享组可写）；`cloud_ocr_alibaba.py` 绑定环境变量密钥与 URL 同源并严格限定 `https://` 与本机回环 `http://`；`system_backend.py` 新建 Wi-Fi 配置限定 `connection.permissions` 为当前用户；`hide-kylin-assistant.cpp` 仅在 `ukui-panel` 进程内剥离 `LD_PRELOAD` 防子进程继承。
  - **可靠性与异步框架**：同步 `ukui-liquid-desktop` 与 `ai-space` 双仓 `BackgroundTask.h`，新增异常失败回调并打通调用方忙碌状态复位；`liquid-cli` 改用 `--run-argv` 并保留非法自定义命令、明确报错且支持 `~/` 与 `$HOME` 展开；`ukui-panel-liquid/scripts/install.py` ABI 清单补充 `libKF5WindowSystem.so.5`、`libkysdk-waylandhelper.so.*` 与 `libQt5DBus.so.5`；`check_workspace.py` 支持部分检出结构化报错；`peony-cli-panel/build.sh` 支持 multiarch 与 `pkg-config` 回退。
  - **渲染与光学优化**：`ShapeField.h` 改为 2D tile 空间桶剪枝（与暴力实现 0 像素偏差，提速约 5×～9.6×）；`LiquidOpticsRenderer.cpp` 校验全部 shader 补丁锚点、引入 4 槽有界 Kawase FBO LRU 缓存并保护纹理上限与亮度采样边界；修正 `snells-glass.glsl` 高 DPR 重复除以 `viewportScale`；`EffectsPolicy.h` 缩短 `tryLock` 至 `50 ms`；`ResourceHub` 延迟构造期同步 D-Bus。
- **实机问题修复与体验改进**：
  - **系统监控 `/proc` 读取修复与底栏气泡**：修复 `SystemMonitor.cpp` 在 Qt 5.12 上对 `/proc/diskstats`、`/proc/<pid>/status`、`/proc/<pid>/io` 使用 `atEnd()` 导致恒为 `0.0 MB/s` 的问题；扩展监控底栏悬停液态气泡，实时显示 1/5/15 分钟负载说明、Swap 已用/总量、物理盘精确读写速率与会话峰值。
  - **开始按钮右键失焦关闭**：`StartButton` 等待松开按键再弹出右键菜单，打开期间通过轻量跨进程监听在点击任务栏空白处、桌面或其他窗口或按 `Esc` 时立即关闭（附 `start_button_context_test.cpp`）。
  - **Rime 候选排序规则与置顶词**：`fcitx-liquid-panel` 设置（及统一设置中心）新增「候选排序」页，支持 `智能调频` / `高频稳定` / `固定词典顺序` 三档原生 `librime 1.5.3` 模式，并通过独立托管的 `liquid_pinned.txt` 支持自定义置顶词顺序（不覆盖用户 `custom_phrase.txt`）。
  - **测试卫生与覆盖补充**：`fence_glass_{cpu,gpu}` 与 `appdb_stall_oem.py` 改为输出到构建/临时目录；新增 `test_rtf_text.py`、`test_scanner_operations.py`、`test_check_workspace.py`、`command-settings-test.cpp`。

## 主分支更新 · 2026-12-22 · 默认模糊兼容安装、AI 宠物提示与 V11 兼容性修复

- **系统应用模糊兼容改为默认安装**：`code-work/ukui-liquid-desktop/integration/systemd/install.sh` 完整模式现默认调用 `integration/peony/install-user.py`，安装并启用 `ukui-peony-blur-compat.service` 及尊重 `is-enabled` 的 UKUI 登录桥，避免 KWin 开启魔壶动画（`magiclampEnabled=true`）时文件管理器、软件商店、系统设置、麒麟管家普通窗口最小化残留暗色模糊矩形。安装器新增 `ExecCondition` X11 检查与 `--enable-only`/无 `DISPLAY` 离线支持，同步更新全部安装说明与指南。
- **AI 宠物素材缺失提示**：AI 小站设置页在「AI 宠物」模式下检测不到对应 `avatar.png`（`~/.local/share/kylin-ai-pets/<角色>/avatar.png`）时，不再静默回退为默认 AI 小球，而是直接显示缺失提示；仓库不内置第三方角色立绘资源。
- **AI 小站 WorkBuddy Code ACP 接入**：支持通过官方 ACP 协议接入 WorkBuddy Code 后台，并完善相关配置与单元测试。
- **构建脚本补齐 Fences 全量安装目标**：`code-work/tools/build_core.sh` 的 `fences` 目标补齐 `liquid-popup-preview` 与 `liquid-topbar`，与 `cmake --install` 产物保持一致。
- **V11 笔记本实机修复合入**：
  - Fences 框选抓鼠标、多选整组拖动及悬空指针/抓鼠标泄漏保护，优化整组吸附预计算性能；
  - 任务栏自动探测 V10/V11 `UKUITaskButton::windowId()` 返回类型 ABI 差异；
  - 纠正 AI 宠物任务栏入口交互（单击切换桌宠显隐、双击打开角色聊天，不再将缺服务单击错误回退到聊天）；
  - 内置原生隐藏系统自带 AI 助手图标支持（`controls/hideOemAssistant`）；
  - `fcitx-liquid-panel.service` 改用 journal 输出避免空状态目录首次启动 `209/STDOUT` 报错，并附带 `integration/v11-laptop/` 可选机型部署参考资料。

## 主分支更新 · 2026-12-21 · 剪贴板可读性与任务栏温度/网速快捷开关（已同步至 v2.1）

- **开始菜单剪贴板历史**：修复浅色与自适应毛玻璃下硬编码浅色文字导致不可读的问题，列表文字、悬停/选中高亮与滚动条现与外层 `LiquidPopup` 菜单明暗表面实时同步。
- **任务栏温度与网速快捷开关**：在温度/网速监控区域右键与任务栏「外观与特效」菜单中新增独立显示/隐藏开关与一键隐藏入口；关闭后立即回收任务栏、胶囊与 Dock 布局宽度并停止对应采样，无需重启任务栏，并实时同步设置面板勾选状态。

## V2.1 · 2026-12-20 · 分层自适应玻璃与桌面交互稳定性修复

标签：`v2.1`。本次发布将开发工作区中的液态桌面、输入法候选前端和 AI 小站视觉调整同步到统一源码仓库：

- **分层自适应玻璃**：桌面材质按壁纸取色，弹窗材质按实际背景取色，统一明暗对比、边缘高光、圆角与低开销回退；输入法候选窗和 AI 小站抽屉同步使用同一套亮暗表面判定。
- **任务栏悬停与托盘**：新增 `DockHoverBubble`，统一开始按钮、任务窗口、AI 小站入口、时钟与托盘箭头的悬停气泡；修复托盘双色图标缓存键、过期提示和托盘展开状态。
- **启动与冷启动**：启动器固定 `$HOME` 工作目录，避免重载后相对图标主题失效；开始菜单在首次调色前初始化自适应表面，修复亮壁纸下的白底白字。
- **桌面与设置**：设置中心、Fences 小组件、日历/音乐/系统监视和快捷设置统一视觉回退；补充 UKUI 壁纸异步同步、设置加载节奏和恢复状态处理。
- **锁定与验证**：更新 `sources.lock.json`，保留统一仓库的 `framework.py verify / health / pin / export` 工作流，实时玻璃兼容评估记录见 [KWIN_REALTIME_GLASS_EVALUATION_20261219.md](code-work/ukui-liquid-desktop/docs/KWIN_REALTIME_GLASS_EVALUATION_20261219.md)。

## V2.0.0 · 2026-12-19 · 液态桌面 V2 主版本发布

标签：`v2.0.0`。本次为覆盖登录链路、统一设置、桌面恢复、玻璃渲染与原生 Rust AI 空间的架构级大版本更新：

- **登录直启与会话稳定性**：支持 UKUI X11 登录早期直启液态任务栏（实测登录校验 82ms，消除先闪原版再切换）；修复任务栏退出误拉起与登录接管竞态；`ukui-fences.service` 改用 `KillMode=process` 并配合 watchdog 进程组超时管控，避免桌面重启/注销时误杀从桌面打开的独立用户应用；`fcitx-liquid-panel.service` 与恢复热键加入 X11 存活 `ExecCondition` 防注销核心转储，并为输入法进程配置无特权 `best-effort` 最高 IO 优先级。
- **独立会话恢复与桌面精修**：新增独立桌面恢复中心与全局 `Ctrl+Alt+Shift+P` 恢复快捷键（含 X11 异常与超时防护）；Fences 分区玻璃边缘抗锯齿与原生材质实时预览工作室；优化日历、时钟、音乐、资源监视器小组件与天气请求传输兼容。
- **统一设置 V2 与跨进程草稿保护**：重做桌面概览页与全量离线搜索；新增跨分类草稿保护、排队文本同步提交与异步保存态守卫，修复 `SettingsBridge::Discard` 根控件忙态检查及 Peony 适配层 `Discard` 兼容；快捷控制中心替换原生 Wi-Fi 弹窗为原生玻璃表单，面板设置支持分级重置并同步滑块数值显示。
- **AI 空间原生 Rust 引擎（`-DAI_SPACE_RUST=ON`）**：新增受限 Rust Worker、只读 FTS5 排序检索、事务型增量写入器、阶段调度与断点续建、原生 Office/旧格式/文本/RTF 文档提取与受控 OCR 预算/页缓存；修复大文件截断多字节边界、畸形 XLSX 共享字符串、检索 `limit` 边界、Worker 瞬时超时恢复与设置保存回滚校验。
- **开发与发布体系收口**：统一 `code-work/` 唯一源码入口，提供 `framework.py verify / health / logins / pin / export` 校验与可复现干净源码导出。

## 主分支更新 · 2026-12-08 · 视觉精修与待办双向同步

- 玻璃面板在 HiDPI 屏幕上采用抗锯齿边缘，24 px 连续圆角配合定向边缘高光和细颗粒纹理。小尺寸胶囊收敛折射位移，玻璃底色融入壁纸环境色。
- 文件夹图标去掉白色衬底，保留悬浮效果。层级阴影只烘焙一次，避免叠加变黑。AI 小站采用纸张质感的连续圆角底板。
- 顶栏区分指标名称、数值与单位，负载和温度达到阈值时变色。时钟胶囊分段显示信息，天气使用内置矢量图标。
- 日历调整日期圆点位置和列表文字省略宽度，删除按钮按可用状态显示警示色，确认框默认取消。弹窗微弹动效不触发布局重排，统一设置新增深色液态主题开关。
- 桌面日历与任务栏日历共用 `tasks.sqlite`。任务栏新建的个人待办会出现在桌面日期圆点、折叠摘要和清单中，两端都可完成、恢复、改期、改名或删除，写入前检查版本。系统日程的完成标记也在两端同步。
- 优化亮白壁纸下的桌面可读性与边缘表现：恢复亮色图标文字的双层深色阴影，去除桌面小组件上/侧外边距灰边晕影并仅保留底部轻薄接触阴影，修复设置页分区液态玻璃开关初始同步，并将液态玻璃分区标题图标收紧为 16 px 无外框直绘以避开左上圆角。

## 主分支更新 · 2026-11-10 · 桌面日历与待办

- 折叠卡片在右下角以小号「！」和最多两行短摘要显示待办，保留原卡片尺寸和休班图例。摘要默认显示今天，点选日期后跟随当天。
- 展开后可完成、恢复、编辑和确认删除待办。完成状态由桌面保存；编辑和删除写回系统日历，保存前检查是否有并发修改，重复事项的整组操作会提示。
- 系统日历变化后自动同步，文件通知遗漏时由可见卡片的轻量检查补刷。未完成事项用更醒目的琥珀色圆点提示，全部完成后恢复青色。

操作和同步边界见[日历与系统待办](code-work/ukui-liquid-desktop/apps/ukui-fences/docs/DESKTOP_WIDGETS.md#日历与系统待办)。

## 主分支更新 · 2026-11-09 · AI 小站、设置与托盘

- AI 小站的 Codex 后台新增相互独立的普通思考/快问快答配置，可分别设置模型、思考强度与 Fast，并选择下次启动的默认模式；聊天、图片、草稿和线程按模式隔离，手动技能指令继续原样传递。
- 新增“＋ 新对话”：归档当前模式旧消息和附图后开启空白对话，保留输入草稿，另一模式不受影响；回复、压缩或截图期间不可新建，归档失败时保留原对话。
- 设置中的两张模式配置卡等宽等高、逐行对齐，模型/强度/Fast 控件靠上对齐；页面动作固定在底部，AI 抽屉内容受可用区域约束。
- 设置与快捷设置加入事件驱动的按压反馈、滚动边缘渐隐，隐藏时释放渐隐图像，稳定后停止动画计时。
- 修复隐藏托盘展开框内的应用名称气泡，移开、点击图标或关闭展开框时清理提示，并继续抑制箭头的过期气泡。
- 统一 Fences 内外的图标悬停轮廓，取消分区内整格填充和额外悬停放大，保留点击与拖动反馈。

AI 模式和归档说明见 [AI 小站](code-work/liquid-cli/README.md)，反馈效果的测量范围见[低开销特效记录](docs/LOW_COST_UI_EFFECTS_20261108.md)。Fast 的可用性以模型目录和账号为准，本轮协议测试不等于服务端提速验证。

## 主分支更新 · 2026-11-07 · 桌面与任务栏

- 统一文件与系统图标的拖放锚点，按实际距离选择最近空格，优先保留未拖动图标的位置；去掉拖动中的重复图标与额外阴影。
- 将右下角托盘、温度、网速和日期合并为一个外框，以三条竖线分隔，保留原有按钮与托盘交互。
- 监视器将任务栏标为“原生任务栏”，仅检查真正的 `ukui-panel` 宿主判断样式；启动器仍计入资源，不再造成“原生样式”误报。
- 更正 Dock 构建依赖说明：液态插件使用 Qt/X11/XCB/OpenGL，不要求整套 KDE Frameworks 5 开发包。

修复与验证细节见[桌面拖放和状态栏记录](docs/DESKTOP_DRAG_STATUS_GROUP_FIX_20261106.md)。

## 主分支修复 · 2026-11-04 · Peony CLI

- 补充旧 QTermWidget 对 OSC 10/11 前景/背景查询的响应，修复浅色主题下用户消息显示为黑块的问题；保持 ANSI 色板不变。
- 文件夹 CLI 改用独立 Codex profile 保存模型与推理强度，避免桌面端切换默认模型时覆盖；设置页与 CLI 的 `/model` 默认保存使用同一份偏好，保留旧配置迁移与仅本次会话语义。

详见 [CLI 终端说明](peony-manager/plugins/peony-cli-panel/README.md)。本次为主分支代码修复，已发布的 Peony Window Tools v1.1.0 标签与附件保持不变。

## Peony Window Tools 1.1.0 · 2026-11-04

标签：`peony-window-tools-v1.1.0`。

- 新增实际右键菜单排序：文件、文件夹、空白处及多选菜单分类保存，支持拖动、上下移动和仅恢复当前菜单默认顺序。
- 新增将其他窗口标签合并到当前窗口，保留重复目录与标签顺序；核对成功后关闭可安全关闭的来源窗口，保留存在终端会话、标签变化或拒绝关闭的窗口。
- 提供独立 ARM64 DEB、校验文件及源码构建/测试/打包入口，随包包含说明与许可证。

完整功能、兼容范围与升级说明见[更新内容](docs/updates/peony-window-tools-v1.1.0.md)。
