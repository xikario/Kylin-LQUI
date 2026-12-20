# KWin 实时折射合成器插件可行性评估（V2.1 Item 3）

- **评估日期**：2026-12-19
- **评估目标**：评估在银河麒麟 UKUI ARM64 X11 平台上开发原生 `KWin::Effect` 合成器插件，实现后方动态窗口 60fps 实时 Snell 光学折射的可行性、硬件预算、维护风险与分阶段路线。
- **评估环境（实机采证）**：
  - CPU：`Phytium-D3000M HL8-C`（8 核 ARM64，600–3100 MHz）
  - GPU / 显示：`Phytium FTG340`（`card2`/`renderD129`，`OpenGL 4.6 V1.3.1`，`GLSL 4.60`），`eDP-1` **2880×1800 @ 60 Hz**（518 万像素/帧，帧预算 **16.67 ms**）
  - 合成器：`/usr/bin/ukui-kwin_x11`（`UKUI-KWin 1.0.0`，基于 KWin 5.17/5.18 定制分支，Qt 5.12.12，X11/GLX，`glCoreProfile: false`，`OpenGL 2 Shaders are used`，`glStrictBinding: true`）

---

## 一、核心结论

**结论：在本机 Phytium D3000M 上做窄范围、绑定特定包版本的研发 PoC 技术可行；但作为 V2.1 生产默认特性风险过高，不建议直接进生产主线。**

1. **现有开源参考 `4v3ngR-kwin-effects-glass` 无法直接移植（核心插件接口与 ABI 不兼容）**：
   - 目标栈为 **Plasma / KWin 6.4–6.7、Qt 6.6+、KF6、KDecoration3、C++20、GLSL `#version 140`**，大量依赖 KWin 6 专属 API（`RenderTarget`、`RenderViewport`、`GLFramebuffer`、`GLVertexBuffer::streamingBuffer()`、`BorderRadius`、`EglContext`）；本机虽然存在 `libukui-kwineffects.so.12` 与 `libukui-kwinglutils.so.12`，但缺少对应的 KWin 6 接口与导出符号（部分着色算法、光学公式和设计思路仍可参考，不可直接编译移植）。
2. **从零编写 KWin 5 定制插件在当前机型上技术可行**：
   - 实测 `libukui-kwin.so.1` 保留了 `KWin::PluginEffectLoader`，并实际加载了 `/usr/lib/aarch64-linux-gnu/qt5/plugins/ukui-kwin/effects/plugins/libwindowsview.so`（Qt Plugin IID `org.kde.KPluginFactory`，ServiceTypes `UKUIKWin/Effect` / `org.ukui.kwin.effect`，ABI 符号 **`kde_plugin_version = 230`**）。
   - `libukui-kwinglutils.so.12` 导出了抓帧与着色所需的 KWin 5 原语：`GLRenderTarget::blitFromFramebuffer`、`pushRenderTarget`/`popRenderTarget`、`GLTexture`、`GLShader`、`ShaderManager::loadShaderFromCode`。
3. **四道硬约束决定其暂不适合 V2.1 生产交付**：
   - **OEM 专有 C++ ABI 强耦合与版本漂移**；
   - **2880×1800 @ 60Hz 下 FTG340 填充率与带宽压力**；
   - **国产多 GPU 碎片化（大量机型被 quirk 表强制回退 XRender）**；
   - **故障爆炸半径大（合成器插件崩溃直接卡死或拖垮整个桌面会话，且需 root 权限部署）**。

---

## 二、本机实证细节

### 1. 运行态合成器与 GL 管线
通过 `org.ukui.KWin /KWin supportInformation` 实测确认：
- 合成模式为 **X11 + GLX Desktop OpenGL**（非 EGL/GLES），驱动报告 `Driver: Unknown`、`GPU class: Unknown`。
- 虽然 FTG340 暴露了 OpenGL 4.6 / GLSL 4.60，但 `ukui-kwin_x11` 运行在 **`OpenGL 2 Shaders` 兼容模式**，因此任何 KWin 5 插件着色器必须提供 **GLSL `#version 120`** 兼容路径。
- 当前已启用 `blur`、`contrast`、`ubr`（圆角）、`stickyborder`、`colorfilter`；内置 `blur` 静态链接在 `libukui-kwin.so.1` 中，由 `_KDE_NET_WM_BLUR_BEHIND_REGION` 驱动（且已存在 `peony/blur_compat.py` 绕过的 `magiclamp` 残影缺陷）。

### 2. OEM 专有 ABI 与构建前置缺口
- `nm -D /usr/lib/aarch64-linux-gnu/libukui-kwineffects.so.12` 证实 `KWin::EffectsHandler` 包含多个麒麟专有方法与信号（`modalShake`、`stickyBorderShow/Hide`、`tabletModeChanged`、`tabletBlurMinimized`、`quickTileStateChange`、`fullscreenforbidChanged`、`cancelAllAnimationEffects` 等）。因此上游 `kwin-dev`（`5.18.7`）**ABI 不兼容，不可用于编译插件**。
- 本机当前未安装 `ukui-kwin-dev` 及 KF5/Qt5/epoxy 开发头文件；且存在 **APT 包版本错位**：
  - 本机已安装运行时：`1.0.3.1-0k7.11update1oemccd3000m0.16.u`；
  - OEM 源中可装 `ukui-kwin-dev`：`1.0.3.1-0k7.11update1oemccd3000m0.17.u`（强依赖同版本 `ukui-kwin-common`）；
  - 通用源另有一支 `1.0.3.1-0k7.13`。
  任何一次常规系统更新都可能改变虚表布局或插件版本，导致已有 `.so` 无法加载甚至登录即崩溃。

### 3. 2880×1800 @ 60Hz 帧预算分析（FTG340）
- **实测基线**：
  - 常驻 `ukui-kwin_x11`（仅开原版 `blur`）在 2880×1800 下平均已占 **~25.2% 单核 CPU / 115 MiB PSS**。
  - 应用侧 `LiquidOpticsRenderer` GPU 基准（1080p 场景、960×540 卡片）：`repeatMeanMs = 36.3 ms`，主要瓶颈在于每帧 `glTexSubImage2D` 上传与 `fbo.toImage()`（`glReadPixels`）回读——进入合成器后可消除 CPU/GPU 往返拷贝，这是合成器方案**唯一真正无法替代的性能收益**。
- **合成器内估算开销**：
  - 2880×1800 单张 `RGBA8` 全屏纹理为 **20.7 MB**；3 级 Dual Kawase 金字塔约 **27.6 MB VRAM/窗**，单次 `blitFromFramebuffer` 即消耗 **~41 MB 读写带宽**；加上 `glStrictBinding: true` 下 X11 texture-from-pixmap 逐帧重绑开销：
    - **窄范围白名单**（仅 Dock、开始菜单、快捷控制中心等 <15% 屏幕面积，2 级 Kawase + 边缘 Snell，关闭 Oklab/噪点）：按带宽模型理论估算 **2–5 ms GPU 时间**（尚未经专用合成器插件的实机 GPU 测量验证，暂不可作为已证实性能指标），在 FTG340 上**有望跑稳 60fps**；
    - **全屏/多重叠大窗**（4 级 Kawase + 全屏 Snell + 三通道色散）：极高概率突破 **16.67 ms**，导致全局掉帧至 30fps 与拖窗卡顿。

### 4. 国产多显卡兼容性风险
`/etc/xdg/kwin-quirk.list` 明确对景嘉微（JM7200/JM9100）、龙芯、芯动风华二号 M、飞腾 X100、兆芯、SM750/768 等 GPU 禁用 OpenGL 合成或 `blur` 效果。KWin OpenGL 插件在这些机型上完全无收益，必须保留应用侧材质管线作为普适底座。

---

## 三、分阶段路线建议

| 阶段 | 定位 | 方案要点 | 风险 |
|---|---|---|---|
| **V2.1（当前推荐）** | 生产默认 | 应用侧 `CohesiveGlass` 静态烘焙 + **明暗双态自适应清透玻璃** + **液态交互物理**；动态后方窗口继续复用系统 KWin 模糊并兼容 XRender/全架构 | 低（零 KWin ABI 耦合） |
| **Phase A（可选研发 PoC）** | 仅 D3000M 开发/演示 | 1. 隔离容器提取匹配版本的 `ukui-kwin-dev` 头文件；<br>2. 编写 ~500 行 GLSL 120 窄范围插件，**不全局替换内置 `blur`**，改用专用 X11 Atom（如 `_LQUI_LIQUID_REFRACT_REGION`）仅对 Dock/弹窗白名单生效，限制 2 级 Kawase + 边缘 Snell；<br>3. 复用 20 秒自动回退护栏 + `dpkg` 版本/SHA 校验（`libukui-kwineffects12` 升级即自动禁用） | 中高（需随 OEM `ukui-kwin` 补丁同步重编） |
| **Phase B（长期演进）** | 下一代系统 | 待麒麟桌面演进至 Wayland / KWin 6 / Qt 6（或 wlroots）后，再将实时后方折射正式下沉至合成器层，届时可直接复用 `4v3ngR-kwin-effects-glass` 等现代管线 | 低（长期标准路线） |
