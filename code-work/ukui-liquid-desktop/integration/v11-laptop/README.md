# UKUI V11 笔记本部署记录（2026-12-21，arm64 / X11）

这是可选的机型配置，不属于默认安装路径。应用源码 diff 不会改动用户会话、安装第三方软件、删除软件包或替换登录项。迁移前分别备份用户配置、桌面布局、原面板启动器及其配套插件；不要把测试机的路径、身份、登录凭据或聊天数据整份拷贝到新机器。

## 桌面、面板和登录

- 桌面随 `ukui-fences.service` 接管。系统图标由 `computer:///`、`trash:///` 标识；实际测试还有 WorkBuddy 桌面入口。保留 `~/.config/kyfences/layout.json`，不预写图标坐标。此机 `autoArrange=false`，`iconScale` 和 `desktopIconScale` 都为 0.9。框选后从已选图标起拖，所有选中成员应保持相对间距；抽查正反向、部分选择及单个移动，松手后核对 `looseIconPositions`。
- 天气使用 Qt 5 `QSettings` 的 `IniFormat` 读写 `~/.config/kylin/ukui-fences.conf`。在数字时钟设置中启用 `desklets/clock/autoStart` 和 `weatherEnabled`，`face=digital`，`city=杭州`（此机示例）。用 Qt 回读中文而不是把 UTF-8 字节当作 Latin-1 直接拼 INI。资源监视器 `systemMonitor/scale` 约 0.6511，不是显示器的缩放。
- 面板由 `apps/ukui-panel-liquid/scripts/install.py --direct-login` 生成与插件匹配的启动器。检查 `~/.local/bin/ukui-panel-liquid --check-compatibility`，以及 `PLUGIN_SHA256` 与 `~/.local/lib/ukui-panel-liquid/plugins/styles/libukuiliquidpanel.so` 的 SHA256 和进程映射。不要单独换库而沿用旧启动器。V10/V11 的任务按钮返回类型不同，需在两种宿主上分别验运行点和切换窗口。
- `org.ukui.panel load-plugin` 现场顺序为 startbar、viewbar、quickbar、taskbar、statusnotifier、calendar、showdesktop。`~/.config/ukui/liquid-panel.ini` 的 controls 开启 showTemperature/showBandwidth；layout 采用内屏居中自适应。用 `org.ukui.AiStationPanel` 的 `/AiStation`、`State()` 获取 orbs、systemEntries 和 desktopCorners，按当前屏幕 DPR 定位，不能把此机像素坐标写死。
- 隐藏 OEM 助手与启用 Liquid 宠物是两件事。`ukui-panel-liquid` 现已内置原生隐藏支持（`controls/hideOemAssistant=true` 默认开启，可在任务栏布局设置中切换“隐藏系统自带 AI 助手图标”），无需卸载系统包或依赖 `LD_PRELOAD`。同时仍建议去掉面板 aiassistant 启用项并将用户 `~/.config/autostart/kylin-bot.desktop` 设为 `Hidden=true`（系统 `kylin-bot` 包仍在）。本目录保留 `hide-kylin-assistant.cpp` 与 `ukui-panel-liquid-noassist` 作为旧版构建或特殊现场的应急参考（已补齐 `dlsym` 判空与一次性启动保护）；依赖 Qt 私有符号及 `LD_PRELOAD`，不应全局注入或默认推广。若旧现场曾使用包装器，恢复时先恢复正常面板 Exec，再撤包装器及库。

## 桌宠和 WorkBuddy

- 配置 `~/.config/kylin-lqui/ai-entry.ini` 的 `[entry]`：`mode=pet`、`character=fish`、`animateTaskbarPet=false`。头像和动画索引在 `~/.local/share/kylin-ai-pets/`。单击等待系统双击间隔后切换 `org.ukui.AiPet` 的 `/Pet`、`Toggle`，无服务则 `gtk-launch kylin-ai-pet`；双击取消单击，调用 `org.ukui.LiquidCli` 的 `/Cli`、`PetChatAt`。不得将缺服务的单击回退到聊天。
- 外部桌宠（Electron）安装在 `~/.local/opt/kylin-ai-pet/`，用户应用入口 `~/.local/share/applications/kylin-ai-pet.desktop` 要以 `--show` 启动该应用；检查 `scripts/x11-drop-target.py` 及其 Python/Qt D-Bus 依赖。`assets/pets/fish/idle.webm` 必须能解析到 `~/.local/opt/share/dsh-pet-7/` 下的真实动画；只有头像不够。不要将测试环境的无沙箱选项作为正式发行默认值。
- `~/.local/bin/liquid-cli --resident` 使用 workbuddy 后端；`~/.local/bin/codebuddy` 指向 `~/.local/lib/workbuddy-code/current/node_modules/.bin/codebuddy`，此机为 2.191.3。Node、WorkBuddy 及本地账号授权单独准备。验收时先让桌宠服务不在总线上，单击应有本体而无聊天，单击可收起；双击应打开角色聊天且不改变宠物显隐，必须实际收到回复。

## Peony、输入法

- `peony.desktop` 为目录默认程序。使用匹配目标 ABI 的 Kylin-LQUI `peony-manager/plugins` 构建产物。管理员审核后安装 `libpeony-copy-path.so`、`libpeony-cli-panel.so` 和整个 `peony-cli-panel/` 到目标系统的 Peony 扩展目录（此机 `/usr/lib/aarch64-linux-gnu/peony-extensions/`）；包含 `libpeony-cli-terminal.so`、`libqtermwidget5.so.0`、可执行的 `peony-cli-session`。确认未被禁用，安全重启 Peony 后核对进程映射及文件、目录右键。不要覆盖用户已有 CLI 配置。此机 `~/.config/peony-manager/cli-profiles.json` 为 `enabled=true`，`menuLabel=在此打开 WorkBuddy Code CLI`，`command=LQUI_FOLDER_CLI=1 exec codebuddy`；`/bin/bash` 是 managedCommand，不是最终菜单命令。首次目录信任由用户决定。
- Fcitx 4 + fcitx-rime，用户 `~/.config/fcitx/rime/` 为雾凇方案，`default.custom.yaml` 首项 `rime_ice`，`profile` 中 `IMName=rime`，只启用 `fcitx-keyboard-us` 和 `rime`。Qt/GTK IM 模块为 fcitx，XMODIFIERS 为 `@im=fcitx`。`Ctrl+Space` 使用 Fcitx 默认键，液态候选面板的用户服务将输出写入 journal。验证中英文切换、候选和保存后的正文。
- 本机型已移除讯飞：先禁用三个 iflyime addon、watchdog，再核对 `apt-get -s purge com.iflytek.iflyime` 只有该可选包，获管理员许可后单独 purge，不执行 autoremove。用户 `autostart/fcitx.desktop` 还带防止加载讯飞的 `--disable` 参数。历史配置、词库和备份不随补丁删除。
- 本机型 UKUI KWin 启用魔壶动画（`magiclampEnabled=true`），需启用 `ukui-peony-blur-compat.service` 清除文件管理器、软件商店、系统设置、麒麟管家普通窗口的 `_KDE_NET_WM_BLUR_BEHIND_REGION` 请求，否则最小化过程会残留暗色矩形。现已由 `integration/systemd/install.sh` 完整安装默认启用，也可手动运行 `python3 integration/peony/install-user.py`。

## 仅此机可选：登录后恢复内屏 100%

系统给 301×188 mm 的 1920×1200 内屏推荐 125%，重启后曾恢复到此值。正常设置优先使用 UKUI 显示设置和 `org.ukui.SettingsDaemon.plugins.xsettings scaling-factor`；本机实测 100% 对应 Xft.dpi 96、面板高 48。以下补救脚本不改分辨率、不强设 Qt/GTK 环境变量。只在 UKUI X11 登录后检查一次，且只匹配安装时的单独内屏、原生分辨率及 125%。如果希望主动改为 125%，先撤销该登录项。

在本目录手动安装，先确认没有同名自定义文件：

```sh
set -eu
set -- /sys/class/drm/card*-eDP-1/edid
[ "$#" = 1 ] && [ "$(wc -c < "$1")" -ge 128 ] || exit 1
hash=$(sha256sum "$1" | cut -d' ' -f1)
script="$HOME/.local/libexec/kylin-lqui/restore-scale.sh"
entry="$HOME/.config/autostart/lqui-internal-panel-scale.desktop"
[ ! -e "$script" ] && [ ! -e "$entry" ] || exit 1
install -Dm700 restore-scale.sh "$script"
mkdir -p "$(dirname "$entry")"
cat > "$entry" <<END
[Desktop Entry]
Type=Application
Name=Liquid 内屏缩放恢复
Exec="$script" $hash
NoDisplay=true
X-UKUI-Autostart-Phase=Application
X-UKUI-AutoRestart=false
END
desktop-file-validate "$entry"
```

撤销：移除上述用户登录项与 `restore-scale.sh`，再由显示设置选择缩放。连接外接屏、不同内屏、不同分辨率或其他缩放值时脚本不写入。登录项语法和隔离设置库验证不能代替实际重启复核。
