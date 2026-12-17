# 桌面与恢复

以下相对命令均在桌面组件目录 `code-work/ukui-liquid-desktop/` 执行。若当前位于统一仓库根目录，请先运行 `cd code-work/ukui-liquid-desktop`。

在 UKUI X11 按 **Ctrl + Alt + Shift + P** 打开独立恢复窗口。重复按键会唤回同一窗口。液态桌面设置中的「桌面与恢复」展示当前桌面、任务栏和开始菜单的实时检测结果。恢复窗口的「恢复缺失组件」只处理缺失项，桌面消失时优先恢复原生 Peony。也可手动切换组件或查看本次登录的日志。切换前请完成文件操作并关闭对话框。

```sh
/usr/bin/python3 -B integration/session/install_recovery.py  # 单独安装到当前用户
~/.local/bin/kylin-lqui-recovery                            # 直接打开窗口
/usr/bin/python3 -B integration/session/recovery.py status   # 只读检查
```

快捷键监听和窗口分别由独立的用户服务管理。即使 Fences、任务栏或菜单退出，只要 X11、用户 systemd 和会话 D-Bus 正常，仍可调出窗口。

## 开发者选项

在恢复窗口勾选「开发者选项」可见 60 秒试运行。仅在两个桌面同时可见时启用。此工具让 Fences 在当前 X11 会话中短时独立承担桌面，并在到期、Fences 退出、隐藏或无响应后恢复原生 Peony 桌面。60 秒试运行不修改登录 provider。永久接管由 `integration/systemd/` 的 `ukui-fences.service`（XDG autostart 桥接 + `RestartSec=0.5`）承担；`--status` 的 `persistentTakeoverSupported` 为 true。`--restore` 在 `ukui-fences.service` 处于 active 时会停止该服务并启动 fallback 原生桌面，不会结束文件管理器 `peony`。

在桌面组件目录运行以下命令。

```sh
/usr/bin/python3 integration/session/session_bridge.py --status
/usr/bin/python3 integration/session/session_bridge.py --trial 60
/usr/bin/python3 integration/session/session_bridge.py --restore
```

只允许 5–300 秒试验。停止前核对 D-Bus 所有者、同一用户、DISPLAY、可执行文件和 PID 启动时间；只针对 `/usr/bin/peony-qt-desktop`。若它还承载普通文件管理器或对话窗口，试验直接拒绝，不关闭这些窗口。恢复优先交给 UKUI 会话管理器，再使用原生桌面程序兜底；恢复必须看到实际桌面窗口，不能只凭进程出现。

试验守护只在试验期间存在。状态位于 `$XDG_STATE_HOME/ukui-liquid-desktop/desktop-trial-<display-hash>.json`，默认目录为 `~/.local/state/ukui-liquid-desktop/`。不同显示会话使用不同锁与状态，文件原子写入且仅用户可读写。恢复后回到原来的运行方式，Fences 可以继续显示；不会擅自清理旧配置或凭据。

## 验证

```sh
env LIQUID_SESSION_ISOLATED=1 QT_SCALE_FACTOR=1 \
  xvfb-run -a -s '-screen 0 1920x1080x24' dbus-run-session -- \
  /usr/bin/python3 integration/session/test_desktop_trial.py \
  --fences apps/ukui-fences/build/ukui-fences \
  --output /tmp/liquid-session-lab
```

测试把实际 KWin、Peony、Fences 和守护放在同一个受限文件系统中，使用私有 X11、会话 D-Bus、配置、缓存、运行与状态目录。覆盖：拒绝同进程普通窗口、独占桌面确实退出原生进程、超时恢复、Fences 退出恢复、隐藏恢复，以及桌面测试文件不变。

2026-10-30 的实机 15 秒试验也完成自动恢复，登录 provider 保持 `peony-desktop`。这不代表注销登录、多屏、休眠和长期稳定性已全部验收；永久接管仍需这些测试。
