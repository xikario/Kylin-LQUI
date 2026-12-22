# Kylin-LQUI 会话接管与恢复

正式入口是 `Kylin-LQUI/code-work`。生产使用 **liquid-panel**；独立 Dock 只是备选，不由桌面更新自动切换。

## 运行约定

- UKUI 保留 `peony-desktop` 登录 provider。用户服务与 XDG 启动桥均可触发接管。`ukui-fences-takeover.service` 在后台核对 D-Bus 所有者、当前用户和 DISPLAY、Fences 可见属性、X11 已映射的桌面窗口。原生桌面 PID 若还承载普通文件或对话窗口则拒绝移交。登录时请求会话管理器停止 `peony-desktop.desktop`；若是自行托管的恢复桌面，核实 MainPID、启动时间与窗口后仅停对应单元。不杀文件管理器。未见原生模块时观察 15 秒；发出停止请求后至少连续 2 秒无原生桌面才算成功。超过 32 秒仍未就绪则报错，保留现状。
- 用户点击隐藏/退出时，受管 Fences 通过独立的 `ukui-fences-native.service` 异步恢复原生桌面（系统 `startModule` 请求可能没有实际效果），实际窗口映射后才隐藏。短时崩溃由 watchdog 标记安全模式；30 秒内达到 3 次启动上限后，systemd 启动原生回退并检查窗口。安全模式不等同于正常通过。
- 输入法在 Kimpanel 启动后异步监听 SNI Watcher、Host 和本实例的注销事件。Qt 5 首次创建图标前必须确认宿主就绪；最多 5 次退避重试，下一次宿主事件再开启一轮，不用重启 fcitx。服务、desktop 启动桥以本目录模板为准。输入法安装器将模板打入 release；`manage.py apply` 只补缺失服务，不覆盖既有服务。 用户服务日志使用 `journalctl --user -b -u fcitx-liquid-panel.service`；首次启动无需预先存在日志目录。
- 登录检查是一次性任务，不常驻。只记录 PID、状态和会话标识，不读取输入内容。会话启动 150 秒内的首次样本按 boot id、UKUI 会话进程启动时刻和 DISPLAY 去重，之后的手动部署另存 `session-checks`，不计作冷启动。`framework.py logins` 在连续成功覆盖 3 次不同启动且至少一次同一次启动内重新登录后通过；不能用重启服务替代。

## 登录时序与兼容

- 登录桥仍负责同步图形环境，随后非阻塞启动输入法与 Fences。Fences 单元已声明 `Wants=ukui-fences-takeover.service`；无需在 XDG 启动项中再次点名接管。服务安装和启用策略不变。登录检查一次读取三个 unit 状态，复用本轮原生桌面进程快照；异常、缺项和重复面板不会当成验收成功。
- 完整安装仅在系统 `im-launch.desktop` 与已知单引号版本匹配时，创建同名用户级启动项和独立 `im-launch-compat` 脚本。它保留 Wayland、无 ibus-daemon 和 `IM_CONFIG_CHECK_ENV=1` 三个条件；不修改系统文件或输入法配置，不覆盖用户自定义入口。系统更新修复该问题后，可先删除带 `X-Kylin-Lqui-Managed=true` 的用户 `im-launch.desktop`，再删除对应兼容脚本。`--fences-only` 不安装该适配。
- 完整安装同时调用 `integration/peony/install-user.py`，默认安装并启用 `ukui-peony-blur-compat.service` 及对应的 UKUI 登录桥，消除开启魔壶动画（`magiclampEnabled=true`）时文件管理器、软件商店、系统设置、麒麟管家普通窗口最小化残留的矩形模糊区域。服务含 `ExecCondition` X11 检查，无 `DISPLAY` 时仅 `enable` 不报错；登录桥会检查 `is-enabled`，执行 `systemctl --user disable --now ukui-peony-blur-compat.service` 后下次登录不会再拉起。`--fences-only` 不安装该服务。

## 安装和无损检查

先按各应用安装器部署二进制。`./install.sh --fences-only` 更新 Fences 会话文件和独立恢复入口；`./install.sh` 安装整套用户服务并启用 Fences、液态输入法及系统应用模糊兼容服务（`ukui-peony-blur-compat.service`），不切换任务栏。安装不会重启 Fences/面板等活动进程。只在实际使用 UKUI X11 的用户会话中执行（若无 `DISPLAY`，模糊兼容服务仅写入并启用）。

```sh
./tests/test_ha_recovery.sh --live            # 默认：只读，检查真实映射、托盘、UI、任务栏及安全模式
./tests/test_ha_recovery.sh --isolated        # 编译 Fences 和输入法后：私有 Xvfb、D-Bus、bwrap、KWin
/usr/bin/python3 tests/systemd_fixture.py    # 可选：临时同名空间隔离单元，自行退出的假进程，测限流/OnFailure
/usr/bin/python3 tests/test_fcitx_first_start.py # 可选：用临时用户服务验证空状态目录下能启动
```

隔离套件不会杀真实桌面进程；systemd 夹具只用随机命名的临时单元，退出后清理。实验室窗口回退、systemd 启动时间和真实登录记录是三种不同证据。

## 独立恢复快捷键

两种安装模式均启用 `kylin-lqui-recovery-key.service`，并安装 UKUI 登录桥以同步 X11 环境。**Ctrl + Alt + Shift + P** 按需启动 `kylin-lqui-recovery.service` 或唤回已打开的窗口。监听器只注册这个组合键。若快捷键冲突，先从终端执行 `~/.local/bin/kylin-lqui-recovery`，再查看 `journalctl --user -b -u kylin-lqui-recovery-key.service`。

若要停用快捷键并保留应用入口，请执行以下命令。重新运行安装器将恢复快捷键。

```sh
systemctl --user disable --now kylin-lqui-recovery-key.service
rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/kylin-lqui-recovery-key.desktop"
```

## 回退

```sh
./rollback-native-desktop.sh   # 仅本会话，先确认原生桌面已映射；不改登录 provider
systemctl --user reset-failed ukui-fences.service
systemctl --user start ukui-fences.service ukui-fences-takeover.service
```

手动恢复时请先完成文件操作。异常优先查看 `journalctl --user -u ukui-fences-takeover.service -u kylin-liquid-login-check.service -b`，不要用宽泛进程名清理桌面。

## X11 会话边界

受管 Fences 通过 `/usr/bin/xdpyinfo` 检查登录显示器。启动时若连接失败，会短暂等待，仍未就绪则交给 systemd 重试，保留原崩溃计数。运行期间若 X11 已断开，子进程异常退出时看门狗结束本次服务，避免关机时反复启动 Qt。稳定运行满 60 秒后遇到该情况会清除旧的降级状态。探测工具缺失、超时或显示器仍可连接时，沿用原有崩溃处理。与此前相同，真实短时崩溃仍会触发安全模式和启动限流。

运行 `/usr/bin/python3 -B tests/test_watchdog.py -v` 可在临时目录和私有 Xvfb 中验证显示器失联、真实进程异常退出和信号转发。该测试不重启当前桌面。
