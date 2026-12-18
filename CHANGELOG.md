# Lumen VR changelog

[English](README.md) · [简体中文](README.zh-CN.md)

## [v1.9.0](https://github.com/qwe2210/LumenVR/releases/tag/v1.9.0) · Build 25

- Point at any of three panels, move two independently, or drag an upper-right handle to resize around the center. Individual Mac windows support rounded corner masks and input when the host permits control. Each toolbar includes Reset position and Exit desktop.
- 可直接操作三个面板，双手分别移动两个面板，拖动右上角，围绕窗口中心等比缩放。单独共享的 Mac 窗口支持透明圆角，在主机允许控制后可操作内容。每个工具栏都提供「重置位置」和「退出桌面」。

- Add optional UDP media and parity repair, stream presets, live picture adjustments, game hand joints, multiple desktop sources, microphone return and device management. See the [1.9 guide](GUIDE-1.9.md) for limitations.
- 新增可选无线 UDP 媒体传输与丢包恢复、串流预设和游戏内画面调节、手部关节、多屏桌面、麦克风回传及设备管理。详见[1.9 指南](GUIDE-1.9.zh-CN.md)。
- Reduce Quest AVC decoder buffering when the host sends high-rate video without frame ordering information. Preserve decoder startup and present the newest completed image from a burst.
- 补全部分高刷新率 H.264 视频缺少的显示顺序声明，减少头显预缓冲。保留解码启动所需的参考帧，优先显示同批次中的最新画面。

## [v1.8.0](https://github.com/qwe2210/LumenVR/releases/tag/v1.8.0)

- Quest build 24 replaces build 23 in this release. Walk and turn in the lodge and loft before pairing and after a disconnect. The room movement switch still applies. Games, Minimal and Passthrough retain their existing behavior.
- 本次发行中的 Quest 构建 24 替换构建 23。配对前及断开连接后均可在暮光山居和现代公寓移动、转向。仍可在房间设置关闭移动。游戏、极简环境和透视模式的行为不变。
- Distribute the Mac host in an uncompressed, read-only DMG with an Applications shortcut. Both apps use version 1.8.0. The Mac host stays at build 23. The 1.7 changes below are included in this release.
- Mac 主机端改用未压缩的只读 DMG，可拖入「应用程序」安装。两端版本均为 1.8.0，Mac 端保持构建 23。本次发布包含下方的 1.7 开发阶段更新。

- Give the Mac window and Quest room matching desktop cards, quick launch and favorites. Add custom cover thumbnails, a Mac menu bar control and a recent FPS graph.
- Add Blender interiors with baked light, a minimal background and optional compositor passthrough. Add panel dragging, two-hand scaling, direct touch, focus feedback and desktop sliders on a fading toolbar.
- Walk with the left stick and turn in 30° steps with the right stick in either interior, even while holding a window. Push or pull the right stick to adjust distance. Grab the bar below the window to move it, even near its ends. It stays above the desktop toolbar and keyboard. Quest Settings separates the language button from its label and puts the license link in the footer. The Mac library now uses compact rows. Desktop settings have a fixed position and menu tilt is adjustable in half-degree steps.
- Simplify the in-game menu. Keep elapsed time and FPS visible, move diagnostics into settings and confirm before ending a game. Show connection stages and recovery time. Hide direct network passwords until explicitly revealed.
- 统一两端首页、桌面入口、常用应用、收藏和自定义封面。Mac 新增菜单栏控制和帧率曲线。Quest 新增两套烘焙光照房间、极简背景和系统透视，支持面板拖动、双手缩放、近距离触摸、焦点反馈和自动淡出的桌面工具栏。两间室内环境支持抓住窗口同时用左摇杆移动，右摇杆左右拨动每次转向 30°，上下推拉调节距离。移动条改到窗口下方，位于桌面工具栏和键盘上方，抓取范围延伸到短条两端之外。头显设置中的语言切换独占一行，许可入口移到右下角。Mac 应用库采用紧凑列表。桌面调整面板固定，游戏菜单可单独调平。精简游戏菜单，保留退出确认，增加连接阶段与恢复倒计时，默认隐藏直连密码。

### From the 1.7 development cycle · 1.7 开发阶段

- Add an optional Mac desktop in the room and game menu, with a curved virtual display, system audio, pointer control, a virtual keyboard and per-connection permissions. Retire folder sharing.
- Pace desktop frames using decoder feedback. Retry direct channels when the 5 GHz request fails. On 2.4 GHz or unknown-band Wi-Fi Direct, space out burst arrivals and select a 36 or 60 fps target in the headset.
- Add English and Simplified Chinese settings, negotiated refresh rates, bounded encoding queues, adaptive bitrate, authenticated game recovery, performance monitoring and per-game profiles.
- 新增可调曲面桌面、桌面音频、控制与会话授权，移除文件浏览。桌面根据解码回执调节码率和发送节奏。增加直连信道回退和突发到帧调度，2.4 GHz 或未知频段直连可在头显选择 36 或 60 FPS 目标。新增中英文界面、高刷新率、编码队列优化、动态码率、游戏断线恢复、性能面板及逐应用设置。

## [v1.6.0](https://github.com/qwe2210/LumenVR/releases/tag/v1.6.0)

- Compose up to 16 OpenXR layers on the Mac. Add flat and curved panels, per-eye visibility, texture subregions, transparency and color scale/bias.
- Support selected OpenXR 1.1 calls, batch space location and menu focus changes. Add in-process OpenVR overlays with device-relative transforms, sorting and ray intersections.
- Add independent calibration clients and decoded-frame tests. Include offline notices, portable build scripts and separate development signing. Public package versions are 1.6.0, build 21.
- 新增多图层合成、平面和曲面、部分 OpenXR 1.1 接口、OpenVR 进程内面板、焦点通知和校验程序。两端附带离线许可。正式包构建号为 21。

## Earlier development builds · 早期开发版本

These milestones describe local development builds before v1.6.0.

| Series | Highlights | 主要变化 |
|---|---|---|
| 1.5 | Universal Mac runtime, Intel launch preference and experimental general OpenVR support. | 双架构运行时、按应用选择 Intel 版本、实验性通用 OpenVR 兼容层。 |
| 1.4 – 1.4.1 | Stage and floor spaces, velocities, haptics, seated mode and a compact headset settings page. | 活动区、地面高度、追踪速度、震动、坐姿模式和头显设置页。 |
| 1.3 – 1.3.1 | Vulkan and CGL paths, asymmetric stereo calibration and the local in-game menu with fades. | 扩展 Vulkan 和 CGL，校正双眼视场，加入带渐变的游戏内菜单。 |
| 1.2 – 1.2.1 | Hand gestures, headset resolution presets, automatic USB and direct pairing, six-digit LAN codes. | 手势、机型画质预设、USB 和直连免输验证码、局域网六位码。 |
| 1.1 and earlier | Mac-to-Quest stereo streaming, local room, application library, read-only previews, audio and configurable direct Wi-Fi. | 双眼串流、虚拟房间、应用库、只读文件预览、音频和可配置的无线直连。 |
