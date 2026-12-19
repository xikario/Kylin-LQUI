# Kylin-LQUI 统一设置

独立 PyQt5 程序，左侧分类/搜索，右侧原生卡片控件。无需 WebEngine、网页服务或常驻设置守护进程。

配置仍由所属模块写入：模块导出 `org.kylin.Lqui.SettingsModule`，中心调用 Catalog / Page / Set / Activate。每次变更均经过原控件的校验与回调，不维护另一套互相覆盖的配置文件。模块未运行时可显式启动；AI 空间的 settings-service 模式不显示主窗、不载入索引、不开始建库。

覆盖 Fences 全部页面及动态分区、任务栏三个页面、开始菜单、AI 小站、输入法五个分类和预览、AI 空间八个分类、Peony 全局设置/终端配置/扩展管理。原入口自动定位中央页面。`LQUI_SETTINGS_LEGACY=1` 仅供诊断和隔离回归测试保留旧入口。

桌面概览显示常用设置、启动方式与模块状态。进程、PSS 和 Fences 小组件状态在“诊断详情”内。设置页后台每 2.5 秒校对当前页；总览每 6 秒刷新，最小化时停止查询。编辑中的字段不会被轮询覆盖。

## 搜索与应用

内置索引 `settings_guide.py` 在未访问页面时也可用，结合动态分区目录和已加载的非敏感字段标题。只输入文字不会唤醒未运行的模块。用上下键选结果、回车定位、Esc 清除。跳转只选择页面和分类，不执行搜索命中的操作。AI 空间未启动时可选“只加载设置”。新模块需同步维护字段名和分类标题。

全局特效限制优先于任务栏偏好。均衡或轻量下显示暂停原因和已保留的值，前往全局特效调整后可恢复；不会为了显示禁用态写回模块设置。重置按布局、交互与托盘、布局与交互、外观与布局四个范围执行，当前材质可单独恢复。全范围重置也不清空固定应用、系统控制区和图标主题。

输入法的示例预览、开始菜单的图标和字体、AI 空间各分类通过 `commitControl` 与 `dirty` 保护未应用修改。点击放弃时由实际模块销毁隐藏草稿，重新读取已保存状态。剪贴板安全设置仍独立执行，不随外观草稿撤销。`tests/test_modules.py` 在独立显示、会话总线和临时 HOME 下验证三类真实草稿的切换和放弃。

## 桌面与小组件 → 液态外观

示例壁纸、展开预览和折叠示例只影响当前预览，不读取桌面文件。点击材质或用方向键选择后，仍通过 Fences 的 `glassScrim` 即时保存。易读、均衡、通透、轻透分别沿用原来的 0–3，旧版的「轻微」对应「轻透」。保存失败时恢复上一次后端返回的值。

设置和桌面共用 `FenceMaterial`。窗口尺寸、缩放或示例背景变化时才重新生成四档预览，切换档位复用已有图像。缺少新版 `liblqui-glass-bridge.so` 时使用近似预览。没有系统示例壁纸时使用内置绘制的背景。

## 安装

本机依赖 `/usr/bin/python3`、PyQt5 Widgets/DBus、PyGObject，继续使用已有的 UKUI 服务。执行 `install.py` 生成用户目录版本，原子切换 current，并记录文件 SHA-256 和 previous。无需 root。其他模块必须更新到带 SettingsBridge 的版本。

## 检查

- `tests/test_fence_studio.py` 检查预览、搜索、键盘、错误回滚和缓存。构建 `ukui-fences` 与 `lqui-glass-bridge` 后，在本目录执行 `/usr/bin/python3 -B tests/check_fence_studio.py --out /tmp/lqui-appearance-shots`，会在临时 HOME、Xvfb 和私有 D-Bus 中启动真实 Fences，验证四档写入、开关和恢复默认，并保存窗口截图。需要 `python3-dbus`、`xvfb-run` 与 `dbus-run-session`。
- `tests/test_ui.py`：卡片、控件调用、草稿、窄屏、搜索与状态。
- `tests/test_modules.py`：在 Xvfb/独立 D-Bus/临时 HOME 中启动五个真实组件，读取全部分类并切换子页；不调用真实模型。
- `shared/settings/tests`：值范围、列表、秘密字段、标签页、原生回调和隐藏表单。
- Peony 安装/卸载仅在点击后调用现有校验/helper；不自动重启 Peony 或关闭文件窗口。

尚需单独完成原生登录会话、共享采样/全局预设及完整控制中心的后续集成。将设置合并并不表示已经替换这些系统服务。
