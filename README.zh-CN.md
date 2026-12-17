<p align="center"><img src="Quest/res/drawable/lumen.png" alt="Lumen VR" width="100"></p>

# Lumen VR

[English](README.md) · **简体中文**　 | 　[下载安装](https://github.com/qwe2210/LumenVR/releases/tag/v1.6.0) · [更新记录](CHANGELOG.md) · [问题反馈](https://github.com/qwe2210/LumenVR/issues)

在 Mac 上运行兼容的 **macOS VR 应用**，把双眼画面和声音串流到 Meta Quest 3。连接后，头显会在本地绘制一个虚拟房间。你可以从房间启动 Mac 允许的应用，或在虚拟屏幕上使用 Mac 桌面。Lumen 保留系统原有的 VR 运行时和显示设置。

**1.7 预览版**　请使用同一份 1.7 源码构建两端。顶部下载链接仍指向 1.6 正式版，该版本没有远程桌面及英文界面。在 Mac 端「串流设置 → Language」中选择语言，头显端在配对页或房间顶部切换。两端独立保存。

**关于项目的制作**　Lumen VR 主要由 AI 编写。OpenAI Codex 完成了大部分自有代码、测试和文档。**qwe2210** 提出需求、决定功能方向，并在 Mac 和 Quest 3 上亲自体验和测试。多轮修改来自这些实测反馈。

> 安装前请先确认游戏有可用的 macOS 版，并支持 Lumen 已实现的 OpenXR 或 OpenVR 接口。Lumen 不能直接运行 Windows 程序、翻译 DirectX、提供完整的 SteamVR 服务或把普通平面游戏变成 VR 游戏。游戏需单独获取。

## 主要功能

- 支持 USB 数据线、同一局域网和头显创建的无线直连网络。
- 在房间里使用 Touch 手柄或手势。游戏中按左手 **☰**，或用拇指和中指长捏，打开本地菜单。可以继续、静音、确认结束游戏，或点右上角齿轮切换坐姿和手柄震动。游玩时 B 键交给游戏。
- 传输 48 kHz 双声道音频，回传头部与手柄位姿、按键和可用的速度、地面、活动区数据。支持手柄震动，徒手模式只映射部分操作。
- 可申请 72、80、90 或 120 Hz（实验性），实际帧率取决于场景、设备与网络。最高每眼 2064 × 2208（HEVC），另有 1832 × 1920（AVC）等档位。游戏内部渲染分辨率可能更低。
- 用「Mac 桌面」替代原有文件浏览器。在房间或游戏内菜单中打开，默认关闭共享。

## 兼容性与系统要求

| 项目 | 1.7 预览版支持范围 |
|---|---|
| Mac | macOS 14 以上、支持 Metal 和硬件视频编码。捕获外部游戏声音需要 macOS 14.2 以上及录音权限。 |
| 头显 | 已实测 Quest 3。清单声明支持 Quest 3S，并提供对应分辨率，尚未在 3S 实机验证。侧载 APK 需要开发者模式及 USB 调试。 |
| 架构 | arm64 与 x86_64 通用构建。已实测 Apple 芯片原生进程及 Rosetta 下的 Intel 进程，实体 Intel Mac 和独立显卡尚未验证。 |
| OpenXR | 实现 1.0 和 1.1 的部分接口，单会话、双眼，每帧最多 16 层，包含投影、平面和圆柱曲面。未做一致性认证。 |
| OpenVR | 实验性进程内兼容层，覆盖部分 System、Compositor、Input 和 Overlay 方法，支持场景加最多 15 个面板。 |
| Metal | 支持原生纹理，OpenXR 使用 `XR_KHR_metal_enable`。 |
| Vulkan | 使用可导出 Metal 纹理的 MoltenVK，OpenXR 支持 `XR_KHR_vulkan_enable2` 及旧绑定。 |
| OpenGL | macOS CGL Core 3.2–4.1，OpenXR 使用 [Lumen 的 CGL 绑定](Shared/LumenOpenGL.h)。 |

三条图形路径都由 Metal 完成按层序合成。暂不支持图层间逐像素深度遮挡、跨进程面板、SteamVR 仪表板和完整手指骨骼。

**实测范围**　1.6 的本机校验覆盖两种架构，共 47 组图形组合。发布前用 Quest 3 通过 USB 佩戴测试，在两段各约十秒的窗口内，OpenVR 和 OpenXR 分别取用 688 帧和 672 帧新画面，每帧均匹配到姿态。校验板数据不能代表具体游戏性能，详见[测试记录](Tests/兼容性实测.md)。

## 安装

1. 按下文的说明构建同一版本的两端，打开构建目录。
2. 打开构建目录中的 Lumen.app。Mac 版使用 **ad hoc 本地签名，未经 Apple 公证**。遇到系统拦截，请核对来源和校验值后参阅 [Apple 针对单个应用的打开说明](https://support.apple.com/zh-cn/102445)，保留系统安全保护。
3. 安装 [Android SDK Platform Tools](https://developer.android.com/tools/releases/platform-tools)。Mac 端会在 `~/Library/Android/sdk/platform-tools`、Homebrew 的常用 bin 目录及 Genymotion 应用包中查找 `adb`。在终端运行下面的命令前，先将对应目录加入 PATH。
4. 用数据线接一台 Quest，解锁后允许 USB 调试。在构建目录执行以下命令。

```sh
adb devices
adb -d install -r Lumen-Quest.apk
```

头显状态应为 `device`。包名为 `studio.lumen.bridge`，版本码为 22。自行签名的构建无法与正式包互相覆盖。Mac 应用标识为 `studio.lumen.host`。

## 连接

建议首次使用 USB。在 Mac 打开「串流总览」。需要更换共享应用或画质时先点「停止主机」。可从每眼 1536 × 1536 开始测试。

| 模式 | 操作 |
|---|---|
| USB 数据线 | 选择 USB，点击「连接 Quest 3」。ADB 会启动客户端并建立端口转发，自动配对。 |
| 无线局域网 | 两端加入同一可信局域网。Mac 启动局域网主机，在头显「未知来源」里打开 Lumen VR，选择匹配的主机，输入 Mac 上的六位码。 |
| 无线直连 | 在头显允许「附近设备」，创建 DIRECT 网络。Mac 用头显显示的 Wi-Fi 密码加入该网络，再启动直连主机并在头显选择它。首次连接陌生头显时，仅批准你本人发起的请求。无需另输应用验证码。该 Wi-Fi 接口可能暂时无法访问互联网。 |

请在可信设备和私有网络使用。传输实现了加密，尚未经过独立安全审计。直连会记住头显身份，可在「串流设置」里忘记设备。网络名称和密码可在 Mac 或头显设置。

### Mac 桌面

1. 连接头显后，在 Mac 的「Mac 桌面」选择「仅查看」或「允许控制」。前者需要屏幕与系统音频录制权限，后者还需要辅助功能权限。若系统要求重启，请重新打开 Lumen、连接头显并再次授权。若不想共享其他应用的声音，请先关闭「共享桌面系统音频」。
2. 在房间或游戏内 ☰ 菜单打开「Mac 桌面」。游戏可能继续在后台运行。关闭面板会回到之前的界面，本次连接仍可再次打开。点 Mac 上的「停止桌面共享」可立即撤销权限。断线后权限自动关闭。
3. 在「屏幕」中调整宽度、距离、曲率、水平和垂直位置。「居中」会将屏幕放在面前。所有调整只作用于虚拟屏幕。
4. 允许控制后，瞄准并扣扳机或食指捏合，按住拖动，摇杆上下滚动。点「右键」后再点目标可右击。「键盘」支持字母、数字、符号和导航键。Mac 原有鼠标照常使用，头显外接鼠标取决于系统能否向应用传递鼠标事件。

仅采集主屏幕。请只向可信设备开放，先收起敏感窗口和通知。受保护的视频可能黑屏。桌面使用硬件 HEVC，最高 60 帧每秒。游戏内双路串流需要设备有足够的编解码能力。

「无线直连」优先申请 5 GHz。头显报告 2.4 GHz 或无法确定频段时，自动画质最高为 1080p，起始码率最高为 9 Mbps。在这两种情况下，默认启用「屏幕 → 平稳 36 FPS」，按 72 Hz 房间每两次刷新的间隔采样最新画面。点击按钮可切换到「优先 60 FPS」。桌面会自动重开，头显会记住选择。这两个目标帧率不影响游戏刷新率。无线桌面开启时，头显会尝试申请低延迟 Wi-Fi，关闭时释放请求。

桌面编码器根据头显逐帧回执调节码率，最多保留三帧在途。网络拥堵时，未编码的旧画面会被最新画面替代。「Mac 桌面」页显示收到回执的帧率、目标码率和从提交编码到 Mac 收到回执的平均耗时 ACK。该耗时不包含头显实际显示的等待时间。桌面静止时帧数会自然降低。

其他连接下，「自动」在码率预算达到 48 Mbps 时选 1440p，否则选 1080p。1080p、1440p、4K 分别以短边 1080、1440、2160 像素为上限，最高不超过源尺寸。「原始分辨率」使用主屏幕实际渲染像素。编码尺寸取偶数，虚拟屏保持原始宽高比。若硬件不支持超大屏幕，请降低串流画质。更改画质或音频会关闭当前面板，在头显中重新打开即可。

### 串流调校与诊断

- 在「串流设置」选择刷新率，头显按支持情况申请并回报实际值。高负载场景可以先用 72 Hz。高刷新率会增加耗电，游戏未必能达到相同帧率。
- 「动态码率」把所选 Mbps 作为上限。连续检测到发送耗时增加、往返变慢或解码器堵塞时调低目标，稳定后逐步恢复。应用库的运行时菜单可单独设置分辨率、刷新率、码率、动态调节和光追。修改后重新连接。光追需要游戏支持。
- 在 ☰ → 齿轮打开性能面板。FPS 统计头显实际取用的新双眼画面，Mbps 显示接收视频码率与当前目标，RTT 为反馈往返时间。VT、TX、DEC、LAT 依次表示编码、写入套接字、解码输出、解码输入到纹理上屏前锁存的耗时，单位为毫秒。LAT 包含 DEC。DROP 显示主机跳帧和头显丢帧或被更新画面替代的次数。以上数据不能代表从动作到显示的完整延迟。
- 意外断线后，使用相同签名身份的 1.7 头显可在约 15 秒内尝试恢复游戏。主机会在此期间继续读取游戏输出。恢复取决于网络、USB 转发和游戏进程是否仍可用。桌面权限不会自动恢复。

### 接入游戏

1. 在「应用库 → 添加应用…」选择可信的 Mac `.app` 或可执行程序。已配对的头显能够启动列入应用库的程序。默认「自动」支持 OpenXR 和 OpenVR，「仅 OpenXR」会关闭 OpenVR 覆盖。通用游戏需要 Intel 专属插件时，可选「使用 Intel 版本」。
2. 连接后，从头显房间启动，或点 Mac 上的「开始串流」。游戏有 VR 模式时请启用它。退出前先在游戏中存档，再通过 ☰ 菜单确认结束。
3. 开发者可查看[接口说明与示例](INTEGRATION.md)。没有游戏也可以按下文编译校验程序，把 `build/Lumen-Graphics/Lumen Layers` 或 `Lumen OpenVR` 加入应用库。保留相邻的 `build/Lumen.app`。

## 从干净源码构建

在 Mac 上安装含 Swift、Clang 和 macOS SDK 的近期 Xcode 命令行工具，以及 Python 3.9 或以上。Quest 端使用 JDK 21、Android SDK Platform 35、Build Tools 35.0.0 和 NDK r27c（27.2.12479018）。脚本使用 macOS 版 NDK 工具链。必要的运行库和头文件已[随仓库提供](DEPENDENCIES.md)。

```sh
# 在 1.7 源码根目录中执行
./build-mac.sh
export ANDROID_HOME="$HOME/Library/Android/sdk"
# 如有缺少的 SDK 组件，先安装 Android 命令行工具，再执行下一行
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" "platform-tools" "platforms;android-35" "build-tools;35.0.0" "ndk;27.2.12479018"
./build-quest.sh
```

产物为 `build/Lumen.app` 与 `build/Lumen-Quest.apk`。重新构建 Mac 应用时请使用空输出目录。脚本不会安装应用。Quest 默认在 `~/.local/share/lumenvr-dev` 创建独立的开发签名，请妥善保留并保密，以便后续本地升级。外部密钥的用法见[依赖与签名说明](DEPENDENCIES.md)。

### 本机验证

```sh
./Tests/build-metal.sh
./Tests/build-graphics.sh
./Tests/run.sh
./Tests/pairing.sh
./Tests/stream.sh
python3 Licenses/bundle.py --verify build/Lumen.app
python3 Licenses/bundle.py --verify build/Lumen-Quest.apk
```

测试使用 Metal、本机套接字和自动生成的双声道校验程序，无需商业游戏或头显。逐帧解码检查另需 FFmpeg 7，可通过 `FFMPEG` 指定可执行程序。详见[测试组合](INTEGRATION.md#verification)。

## 常见问题

- **一直等待画面**　保持头显唤醒，从 Lumen 启动校验程序。若示例正常，请核对游戏的加载器、进程架构、VR 模式和库验证限制。若有启动器，需将环境和连接传给最终渲染进程。
- **USB 找不到头显**　检查 `adb devices`，在头显允许 USB 调试，断开其他 Android 设备，再点「重试 USB」。仅允许传输文件无法启动串流。
- **没有声音**　在「串流设置」开启外部游戏声音捕获，允许 macOS 录制音频后重新启动游戏。游戏也可直接输出立体声 PCM。一般校验板默认静音。
- **卡顿或重影**　不适时先退出，降低分辨率和码率，比较 USB 与局域网的表现，再用校验板检查双眼方向和合像。

## 问题反馈和许可

[提交 Issue](https://github.com/qwe2210/LumenVR/issues/new/choose) 时请注明系统版本、Mac 芯片、头显型号、连接模式、运行时、图形接口和脱敏后的复现步骤。不要公开配对码、密码、私人路径或个人文件。

Lumen VR 自有代码 © 2026 qwe2210，采用 [Apache License 2.0](LICENSE)。另见 [NOTICE](NOTICE) 和 [第三方声明](THIRD_PARTY_NOTICES.md)。Mac 菜单「许可证与第三方声明…」和头显房间「开源许可」均可离线查看。
