<p align="center"><img src="Quest/res/drawable/lumen.png" alt="Lumen VR" width="100"></p>

# Lumen VR

**English** · [简体中文](README.zh-CN.md)　 | 　[Downloads](https://github.com/qwe2210/LumenVR/releases/tag/v1.6.0) · [Changelog](CHANGELOG.md) · [Issues](https://github.com/qwe2210/LumenVR/issues)

Run a compatible **macOS VR application** on a Mac and stream its stereo view and audio to Meta Quest 3. Start in a room rendered on the headset, open an approved application or browse a folder you chose on the Mac. The host leaves the system VR runtime unchanged. The current app interface is in Simplified Chinese.

**How Lumen VR was built.** OpenAI Codex wrote most of the project's original code, tests and documentation. **qwe2210** defined the requirements, made product decisions and tested the experience on a Mac and Quest 3. Feedback from those hands-on sessions guided subsequent revisions.

> Check that your game has a macOS build with an accessible OpenXR or OpenVR path before installing. Lumen does not run Windows executables, translate DirectX, provide the full SteamVR service or convert flat games into VR. Games are separate downloads.

## What works

- Connect over USB, a shared LAN or a Wi-Fi group created by the headset.
- Use Touch controllers or hand tracking in the room. In a game, open the local menu with the **left ☰** button or a long thumb–middle finger pinch. Resume, mute, confirm exit or open ⚙ for seated mode and haptics. B remains available to games.
- Stream 48 kHz stereo audio and return poses, controller inputs and supported haptic commands. Tracking includes stage, floor and velocity data when available. Hand gestures map to a subset of controls.
- Choose per-eye output up to 2064 × 2208 (HEVC), including 1832 × 1920 (AVC). The target is 72 FPS. Output size may differ from the game's internal resolution.
- Share one folder read-only for image and UTF-8 previews. Sharing is off by default. Choose a dedicated folder without sensitive content.

## Compatibility

| Component | Support in v1.6.0 |
|---|---|
| Mac | macOS 14+, Metal-capable GPU and hardware video encoding. Process audio capture requires macOS 14.2+ and permission. |
| Headset | Quest 3 tested. Quest 3S is declared in the manifest and has a resolution preset, without hardware verification. Developer mode and USB debugging are needed to sideload the APK. |
| Architecture | Universal arm64 and x86_64. Tested on Apple silicon natively and under Rosetta. Physical Intel Macs and discrete GPUs remain unverified. |
| OpenXR | Partial 1.0 and 1.1 support, one stereo session. Up to 16 layers per frame including projections, quads and cylinders. No conformance claim. |
| OpenVR | Experimental in-process compatibility for selected System, Compositor, Input and Overlay methods. Up to 15 overlays plus the scene. |
| Metal | Native textures. OpenXR uses `XR_KHR_metal_enable`. |
| Vulkan | MoltenVK with exportable Metal textures. OpenXR supports `XR_KHR_vulkan_enable2` and the older binding. |
| OpenGL | macOS CGL Core 3.2–4.1. OpenXR uses the [Lumen CGL binding](Shared/LumenOpenGL.h). |

All three render paths use Metal for composition. Layers are blended in order. Inter-layer depth occlusion, cross-process overlays, the SteamVR dashboard and full skeletal input are outside this release.

**Test evidence.** The 1.6 calibration suite passed 47 local graphics cases across two CPU architectures. During pre-release USB tests on Quest 3, the headset consumed 688 OpenVR and 672 OpenXR video frames in separate windows of about ten seconds, with matching poses for every consumed frame. These measurements cover calibration scenes only. See the [test record in Chinese](Tests/兼容性实测.md) for conditions and limitations.

## Install

1. Download [Lumen-macOS-v1.6.0.zip](https://github.com/qwe2210/LumenVR/releases/download/v1.6.0/Lumen-macOS-v1.6.0.zip), [Lumen-Quest-v1.6.0.apk](https://github.com/qwe2210/LumenVR/releases/download/v1.6.0/Lumen-Quest-v1.6.0.apk) and [SHA256SUMS.txt](https://github.com/qwe2210/LumenVR/releases/download/v1.6.0/SHA256SUMS.txt) into one folder. Run `shasum -a 256 -c SHA256SUMS.txt` there. Both files should report `OK`.
2. Extract the ZIP and copy `Lumen.app` to Applications. This build is **ad hoc signed and not notarized by Apple**. If blocked, verify the source and checksums, then follow [Apple’s per-app instructions](https://support.apple.com/en-us/102445). Keep system security enabled.
3. Install [Android SDK Platform Tools](https://developer.android.com/tools/releases/platform-tools). For USB, the Mac app looks for `adb` in `~/Library/Android/sdk/platform-tools`, Homebrew's standard bin directories and the Genymotion app bundle. Add the chosen directory to your shell's PATH for the following commands.
4. Connect one Quest with a data cable. Unlock it and allow USB debugging. Run the following in the download folder.

```sh
adb devices
adb -d install -r Lumen-Quest-v1.6.0.apk
```

The headset should appear as `device`. The package is `studio.lumen.bridge`, version code 21. The release retains the 1.6 test signing identity. Separately signed builds cannot replace it in place. The Mac identifier is `studio.lumen.host`.

## Connect and launch

Start with USB. Open **串流总览** (Overview) on the Mac. To change applications or quality, first stop the host with **停止主机**. For a first run, try 1536 × 1536 per eye.

| Mode | Steps |
|---|---|
| USB 数据线 | Select USB and click **连接 Quest 3**. ADB launches the client, forwards the port and pairs automatically. |
| 无线局域网 | Join the same trusted LAN. Start the LAN host. Open Lumen VR from Unknown Sources, select the matching host and enter the six-digit code shown on the Mac. |
| 无线直连 | On Quest, allow nearby devices and create a DIRECT network. Join it from the Mac using the displayed Wi-Fi password. Start the direct host and select it inside Quest. Approve an unfamiliar headset on the Mac only for your own request. No separate pairing code is needed. The Mac may lose internet access on this Wi-Fi interface. |

Use trusted devices and private networks. The encrypted transport has not undergone an independent security audit. Direct mode remembers a headset identity. You can forget it in **串流设置** and change the network credentials there or on Quest.

### Bring a game

1. Under **应用库 → 添加应用…** (Library → Add), select a trusted Mac `.app` or executable. A paired headset can launch listed apps. Choose **自动** for OpenXR/OpenVR, **仅 OpenXR** to disable the OpenVR override or **使用 Intel 版本** for a universal game with Intel-only plugins.
2. Connect, then launch from the headset room or click **开始串流** on Mac. Choose VR mode inside the game if needed. Save in-game before confirming exit in the ☰ menu.
3. Developers can follow [the integration notes](INTEGRATION.md). To try stereo without a game, build the test clients below and add `build/Lumen-Graphics/Lumen Layers` or `Lumen OpenVR`. Keep the adjacent build of `Lumen.app` in place.

## Build from a clean clone

On macOS, install recent Xcode Command Line Tools with Swift, Clang and the macOS SDK, plus Python 3.9+. For Quest, use JDK 21, Android SDK Platform 35, Build Tools 35.0.0 and NDK r27c (27.2.12479018). These scripts use the macOS NDK toolchain. The necessary runtime libraries and headers are [vendored](DEPENDENCIES.md).

```sh
git clone --branch v1.6.0 https://github.com/qwe2210/LumenVR.git
cd LumenVR
./build-mac.sh
export ANDROID_HOME="$HOME/Library/Android/sdk"
# With Android command-line tools installed, provision missing SDK packages
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" "platform-tools" "platforms;android-35" "build-tools;35.0.0" "ndk;27.2.12479018"
./build-quest.sh
```

The products are `build/Lumen.app` and `build/Lumen-Quest.apk`. Use an empty output directory for a fresh Mac build. The scripts do not install either app. The Quest script creates a local development signing identity in `~/.local/share/lumenvr-dev`. Keep it private and retain it for future local updates. See [signing and dependency details](DEPENDENCIES.md) for external keys.

### Verify locally

```sh
./Tests/build-metal.sh
./Tests/build-graphics.sh
./Tests/run.sh
./Tests/pairing.sh
./Tests/stream.sh
python3 Licenses/bundle.py --verify build/Lumen.app
python3 Licenses/bundle.py --verify build/Lumen-Quest.apk
```

The tests use a Metal-capable session, local sockets and a generated stereo test app. No commercial games or headset are required. For decoded-frame checks install FFmpeg 7 or set `FFMPEG` to its executable, then see the [test matrix](INTEGRATION.md#verification).

## Troubleshooting

- **Waiting for video?** Wake the headset, launch through Lumen and try the Layers client. Check the game’s loader, architecture, VR mode and library validation. A launcher must preserve the child process environment and connection.
- **No USB connection?** Check `adb devices`, accept debugging in the headset, disconnect other Android devices and click **重试 USB**. File-transfer permission alone is insufficient.
- **No audio?** Enable game audio capture in **串流设置**, grant macOS audio recording permission and relaunch the game. A game can also supply stereo PCM directly. Calibration boards normally run silently.
- **Stutter or double vision?** Exit if uncomfortable. Lower resolution and bitrate, compare USB with LAN and check the stereo calibration board before trying the game again.

## Feedback and licensing

[Open an issue](https://github.com/qwe2210/LumenVR/issues/new/choose) with OS versions, Mac chip, headset, connection mode, runtime, renderer and redacted steps to reproduce. Keep pairing codes, passwords, private paths and personal files out of reports.

Original Lumen VR code © 2026 qwe2210, [Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and [third-party notices](THIRD_PARTY_NOTICES.md). Open **许可证与第三方声明…** on Mac or **开源许可** in the headset room to review the offline copies.
