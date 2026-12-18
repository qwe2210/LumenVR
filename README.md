<p align="center"><img src="Quest/res/drawable/lumen.png" alt="Lumen VR" width="100"></p>

# Lumen VR

[1.9 guide](GUIDE-1.9.md) · Multi-window controls, streaming presets, voice and privacy

**English** · [Simplified Chinese](README.zh-CN.md)　 | 　[Release v1.9.0](https://github.com/qwe2210/LumenVR/releases/tag/v1.9.0) · [Changelog](CHANGELOG.md) · [Issues](https://github.com/qwe2210/LumenVR/issues)

Run a compatible **macOS VR application** on a Mac and stream its stereo view and audio to Meta Quest 3. Start in a room rendered on the headset. Launch an approved VR app or bring your Mac desktop into the room. Lumen leaves the system VR runtime and Mac display settings untouched.

**v1.9.0**　[Mac app (DMG)](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/Lumen-macOS-v1.9.0.dmg) · [Quest client (APK)](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/Lumen-Quest-v1.9.0.apk) · [SHA-256 checksums](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/SHA256SUMS.txt)

Install both 1.9.0 apps together. Select **Settings → Language → English** on Mac. Choose **English** on the pairing screen or in **Settings** on the room dock. Each device remembers its own choice.

**How Lumen VR was built.** OpenAI Codex wrote most of the project's original code, tests and documentation. **qwe2210** defined the requirements, made product decisions and tested the experience on a Mac and Quest 3. Feedback from those hands-on sessions guided subsequent revisions.

> Check that your game has a macOS build with an accessible OpenXR or OpenVR path before installing. Lumen does not run Windows executables, translate DirectX, provide the full SteamVR service or convert flat games into VR. Games are separate downloads.

## What works

- Connect over USB, a shared LAN or a Wi-Fi group created by the headset.
- Use Touch controllers or hand tracking in the room. In a game, open the local menu with the **left ☰** button or a long thumb–middle finger pinch. Resume, mute, confirm exit or open ⚙ for seated mode and haptics. B remains available to games.
- Stream 48 kHz stereo audio and return poses, controller inputs and supported haptic commands. Tracking includes stage, floor and velocity data when available. Hand gestures map to a subset of controls.
- Choose per-eye output up to 2064 × 2208 (HEVC), including 1832 × 1920. Request 72, 80, 90 or experimental 120 Hz. Actual frame rates depend on the scene, hardware and network. Output size may differ from the game's internal resolution.
- Arrange up to three Mac windows or displays in the room. Open the desktop from the game menu. Sharing and control start off.
- Tune picture settings in game, adjust room movement and choose a stream preset. Experimental UDP media, optional voice return and device management are covered in the [1.9 guide](GUIDE-1.9.md).

## Compatibility

| Component | Support in v1.9.0 |
|---|---|
| Mac | macOS 14+, Metal-capable GPU and hardware video encoding. Process audio capture requires macOS 14.2+ and permission. |
| Headset | Quest 3 tested. Quest 3S is declared in the manifest and has a resolution preset, without hardware verification. Developer mode and USB debugging are needed to sideload the APK. |
| Architecture | Universal arm64 and x86_64. Tested on Apple silicon natively and under Rosetta. Physical Intel Macs and discrete GPUs remain unverified. |
| OpenXR | Partial 1.0 and 1.1 support, one stereo session. Up to 16 layers per frame including projections, quads and cylinders. No conformance claim. |
| OpenVR | Experimental in-process compatibility for selected System, Compositor, Input and Overlay methods. Up to 15 overlays plus the scene. |
| Metal | Native textures. OpenXR uses `XR_KHR_metal_enable`. |
| Vulkan | MoltenVK with exportable Metal textures. OpenXR supports `XR_KHR_vulkan_enable2` and the older binding. |
| OpenGL | macOS CGL Core 3.2–4.1. OpenXR uses the [Lumen CGL binding](Shared/LumenOpenGL.h). |

All three paths use Metal for composition. Metal can use depth from the first projection for panel occlusion. Vulkan and OpenGL only validate submitted depth. OpenXR supports 26 tracked joints per hand. OpenVR provides an approximate 31-bone skeleton. Cross-process overlays and the SteamVR dashboard remain unsupported.

**Quest 3 tests.** The 1.9 preview streamed three animated windows from one test app over USB for 103 seconds and a shared Wi-Fi LAN for 43 seconds. All three accepted clicks and scrolling. Estimated updates per window averaged 57.2 and 56.3 FPS respectively. Two wireless streams each had one 85 ms frame interval. These are short local measurements. Three windows over Wi-Fi Direct remain untested. Earlier tests showed periodic stalls on 2.4 GHz Direct.

**Earlier measurements.** The 1.6 calibration suite passed 47 local graphics cases across two CPU architectures. During the 1.6 USB tests on Quest 3, the headset consumed 688 OpenVR and 672 OpenXR video frames in separate windows of about ten seconds, with matching poses for every consumed frame. These measurements cover calibration scenes only. See the [test record in Chinese](Tests/%E5%85%BC%E5%AE%B9%E6%80%A7%E5%AE%9E%E6%B5%8B.md) for conditions and limitations.

## Install

1. Download [Lumen-macOS-v1.9.0.dmg](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/Lumen-macOS-v1.9.0.dmg), [Lumen-Quest-v1.9.0.apk](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/Lumen-Quest-v1.9.0.apk) and [SHA256SUMS.txt](https://github.com/qwe2210/LumenVR/releases/download/v1.9.0/SHA256SUMS.txt) into the same folder. Run the following in that folder and check that both files report `OK`.

   ```sh
   shasum -a 256 -c SHA256SUMS.txt
   ```

2. Quit the old host before upgrading. Open the DMG and drag **Lumen** into **Applications**. Eject the disk image, then launch Lumen from Applications. The Mac app is **ad hoc signed and not notarized by Apple**. If blocked, check the source and hashes first, then follow [Apple’s per-app instructions](https://support.apple.com/en-us/102445). Keep system security enabled. macOS may ask you to grant screen recording or Accessibility access again if you use desktop sharing.
3. Install [Android SDK Platform Tools](https://developer.android.com/tools/releases/platform-tools). For USB, the Mac app looks for `adb` in `~/Library/Android/sdk/platform-tools`, Homebrew's standard bin directories and the Genymotion app bundle. Add the chosen directory to your shell's PATH for the following commands.
4. Connect one Quest with a data cable. Unlock it and allow USB debugging. In the download folder, confirm that the headset appears as `device`, then install or update the client.

   ```sh
   adb devices
   adb -d install -r Lumen-Quest-v1.9.0.apk
   ```

Both apps are v1.9.0, build 25. The Mac identifier is `studio.lumen.host` and the headset package is `studio.lumen.bridge`. The public 1.6 and 1.8 APKs can be updated in place. Custom builds signed with another key cannot replace them. Separate preview apps have their own settings and library.

## Connect and launch

Start with USB. Open **Overview** on the Mac. To change applications or quality, first stop the host with **Stop host**. For a first run, try 1536 × 1536 per eye.

| Mode | Steps |
|---|---|
| USB cable | Select USB and click **Connect Quest 3**. ADB launches the client, forwards the port and pairs automatically. |
| Local network | Join the same trusted LAN. Start the LAN host. Open Lumen VR from Unknown Sources, select the matching host and enter the six-digit code shown on the Mac. |
| Wi-Fi Direct | On Quest, allow nearby devices and create a DIRECT network. Join it from the Mac using the password under **Show**. Start the direct host and select it inside Quest. Approve an unfamiliar headset on the Mac only for your own request. No separate pairing code is needed. The Mac may lose internet access on this Wi-Fi interface. |

Use trusted devices and private networks. The encrypted transport has not undergone an independent security audit. Direct mode remembers a headset identity. You can forget it in **Settings** and change the network credentials there or on Quest.

### The room and the Mac window

- **Home** shows a desktop illustration and up to three quick launches. The illustration stays in place even with sharing enabled. Select the Mac name to see connection details or disconnect. Use the dock for mute, centering or settings.
- **Library** on Mac lets you star apps and change covers while the host is stopped. Click the thumbnail to replace it or right-click to restore the icon. Reconnect to load changes. Paired headsets receive a small JPEG without its source path. Up to 64 thumbnails share a size limit. Other tiles use initials. In **All apps** on Quest, a star overrides that app’s initial favorite state locally. Favorites appear first, then recent launches.
- **Settings** offers Twilight lodge, City loft, Minimal and Passthrough. The last option uses the headset compositor. Lumen receives no camera frames. If the system cannot provide passthrough, Lumen falls back to Minimal. Switch sounds and controller vibration independently.
- **Explore the lodge or loft** with the left stick. Walking and turning work on the pairing screen, before you connect to a Mac and after a disconnect. Movement follows your horizontal viewing direction. Release the stick to stop. Flick the right stick left or right to turn 30° by default around your current head position. Return the stick to center before each turn. If you feel uncomfortable, stop and disable movement in Settings. Physical room boundaries still apply. In Minimal, Passthrough and games, room movement and turning are disabled. Move the right stick vertically to scroll the desktop. Adjust speed and turning in **Motion & devices**.
- **Move and resize.** Hold a grip while pointing at a panel, or drag the bar below it with a trigger or pinch. Walk or turn while holding the panel. Push the right stick to move it away or pull to bring it closer. Drag the upper-right handle to resize around the center. Two hands can move separate panels or scale one panel together. Hold B in the room to recenter.
- **On Mac**, closing the window leaves the host available from the menu bar. Use the headset icon to reopen the window, mute, revoke desktop sharing, stop the host or quit Lumen. The graph shows recent game frame rates during a stream.

### Mac Desktop

With sharing off, connect the headset and open **Mac Desktop** on Mac. Choose up to three displays or windows. Keep the chosen windows visible on the current Mac desktop when starting the stream. Additional panels are capped at 1080p. Choosing any individual window disables desktop audio.

1. Connect the headset. On Mac, open **Mac Desktop** and choose **View only** or **Allow control**. The first requires Screen & System Audio Recording access. Control also requires Accessibility. If macOS requests a restart, reopen Lumen, reconnect, then grant access again. Turn off **Share system audio** before opening the desktop if other apps should stay private.
2. Open **Mac Desktop** from the room or the in-game **☰** menu. Closing the panel restores the previous view. The game can keep running in the background. **Stop sharing** on Mac immediately revokes the grant. Closing the panel alone allows reopening it during the same connection. A new connection always starts with access off.
3. Aim below any panel to reveal its toolbar. **Reset position** restores its placement. Use **•••** for curvature, pacing and layouts. **Exit desktop** closes all panels.
4. In control mode, aim and pull the trigger or pinch your index finger. Hold to drag. Use the stick vertically to scroll, or choose **Right click** before selecting a target. **Keyboard** provides letters, digits, symbols and navigation keys. A mouse connected to the Mac works as usual. A headset mouse needs OS pointer events delivered to the app.

macOS uses a single pointer for content. Click a window to focus it before typing. Obscured or unfocused targets can reject input. See [permission troubleshooting](GUIDE-1.9.md). Hide sensitive windows and notifications before sharing a display. Protected video may be blank. Desktop streaming uses hardware HEVC up to 60 FPS. Extra streams need additional codec capacity.

**Wi-Fi Direct** first requests 5 GHz, then tries channels 44 and 6 before falling back to system selection. Check the actual frequency in MHz on the pairing screen. If the headset reports 2.4 GHz or the band is unknown, Auto starts at up to 1080p and 9 Mbps. **••• → Prefer 60 FPS** prioritizes responsiveness. Tap it to try **Steady 36 FPS**, which samples the latest capture every two refresh periods of the 72 Hz room. The desktop reopens and Quest remembers your choice. These targets do not change the game refresh rate. During wireless desktop use, Quest requests low-latency Wi-Fi if available and releases the request when the desktop closes.

On those slower direct links, Quest spaces out decoded frames that arrive together. It can hold up to two decoded frames in the 60 FPS mode or three at 36 FPS. This can add a small delay during bursts. Frequent pauses were observed with 2.4 GHz Direct on channel 1. The updated channel selection and playback pacing have been tested separately. Smooth playback on this link remains unconfirmed. Try a shared 5 GHz LAN or USB if pauses persist.

The desktop encoder adjusts its bitrate using frame acknowledgements. At most three frames can be awaiting acknowledgement. Newer screen captures replace unsent ones when the network slows. The Mac Desktop tab shows acknowledged FPS, target bitrate and mean ACK time from encoder input until the Mac receives the decoder acknowledgement. This excludes headset display time. Static desktops need fewer updates.

On other links, **Auto** chooses 1440p with a bitrate budget of at least 48 Mbps and 1080p below it. **1080p**, **1440p** and **4K** target the short edge (1080, 1440 or 2160 pixels), capped at source size. **Native** uses the source backing pixels. The encoded dimensions round to even pixels and the virtual surface keeps the source aspect ratio. If the hardware rejects a very large display, try a lower preset. Changing quality or audio closes the active panel. Reopen it from Quest.

### Tuning and diagnostics

- Choose a refresh rate in **Settings**. Quest requests a supported rate and reports the actual value. Start with 72 Hz for heavy scenes. Higher rates can increase power use and do not guarantee matching game FPS.
- **Adaptive bitrate** treats the configured Mbps as a ceiling. It lowers the target after sustained write delays, increased round trips or decoder stalls and recovers gradually. The menu next to each app in **Library** stores independent resolution, refresh rate, bitrate, adaptation and ray tracing overrides. Reconnect after changing a profile. Ray tracing needs game support.
- In **☰ → Settings**, use **Lift left** or **Lift right** to level the game menu in half-degree steps. This only affects the local menu. Turn on the performance panel for diagnostics. FPS counts newly latched stereo frames. Mbps shows received video and current target. RTT measures a feedback round trip. VT, TX, DEC and LAT show encoder time, socket write time, decoder output delay and time from decoder input to texture latch in ms. LAT includes DEC. DROP shows host skips and client losses or superseded outputs. These metrics do not measure motion-to-photon latency.
- After an unexpected interruption, a paired 1.9 headset with the same device signing key can retry for about 15 seconds. The host drains the game socket during that window. Recovery depends on the network, USB forwarding and the game staying alive. Desktop sharing is never restored automatically.

### Bring a game

1. Under **Library → Add app…**, select a trusted Mac `.app` or executable. A paired headset can launch listed apps. Choose **Auto** for OpenXR/OpenVR, **OpenXR only** to disable the OpenVR override or **Run Intel version** for a universal game with Intel-only plugins.
2. Connect, then launch from the headset room or click **Start stream** on Mac. Choose VR mode inside the game if needed. Save in-game before confirming exit in the ☰ menu.
3. Developers can follow [the integration notes](INTEGRATION.md). To try stereo without a game, build the test clients below and add `build/Lumen-Graphics/Lumen Layers` or `Lumen OpenVR`. Keep the adjacent build of `Lumen.app` in place.

## Build from a clean clone

On macOS, install recent Xcode Command Line Tools with Swift, Clang and the macOS SDK, plus Python 3.9+. For Quest, use JDK 21, Android SDK Platform 35, Build Tools 35.0.0 and NDK r27c (27.2.12479018). These scripts use the macOS NDK toolchain. The necessary runtime libraries and headers are [vendored](DEPENDENCIES.md).

```sh
# From the root of the source checkout
./build-mac.sh
export ANDROID_HOME="$HOME/Library/Android/sdk"
# With Android command-line tools installed, provision missing SDK packages
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" "platform-tools" "platforms;android-35" "build-tools;35.0.0" "ndk;27.2.12479018"
./build-quest.sh
```

The products are `build/Lumen.app` and `build/Lumen-Quest.apk`. To package the signed Mac app as an uncompressed read-only disk image, run `./build-dmg.sh`. Use an empty output directory for a fresh Mac build. The scripts do not install either app. The Quest script creates a local development signing identity in `~/.local/share/lumenvr-dev`. Keep it private and retain it for future local updates. See [signing and dependency details](DEPENDENCIES.md) for external keys.

The app builds use the included room meshes and backdrops. To regenerate them optionally from the project root, run `swift Artwork/Wallpaper.swift` → `swift Artwork/Horizon.swift` → `blender -b --factory-startup --python-exit-code 1 --python Artwork/Rooms.py` (Blender 4.5).

### Verify locally

```sh
./Tests/build-metal.sh
./Tests/build-graphics.sh
./Tests/run.sh
./Tests/pairing.sh
./Tests/stream.sh
./Tests/datagrams.sh
python3 Licenses/bundle.py --verify build/Lumen.app
python3 Licenses/bundle.py --verify build/Lumen-Quest.apk
```

The tests use a Metal-capable session, local sockets and a generated stereo test app. No commercial games or headset are required. For decoded-frame checks install FFmpeg 7 or set `FFMPEG` to its executable, then see the [test matrix](INTEGRATION.md#verification).

## Troubleshooting

- **Waiting for video?** Wake the headset, launch through Lumen and try the Layers client. Check the game’s loader, architecture, VR mode and library validation. A launcher must preserve the child process environment and connection.
- **No USB connection?** Check `adb devices`, accept debugging in the headset, disconnect other Android devices and click **Retry USB**. File-transfer permission alone is insufficient.
- **No audio?** Enable game audio capture in **Settings**, grant macOS audio recording permission and relaunch the game. A game can also supply stereo PCM directly. Calibration boards normally run silently.
- **Stutter or double vision?** Exit if uncomfortable. Lower resolution and bitrate, compare USB with LAN and check the stereo calibration board before trying the game again.

## Feedback and licensing

[Open an issue](https://github.com/qwe2210/LumenVR/issues/new/choose) with OS versions, Mac chip, headset, connection mode, runtime, renderer and redacted steps to reproduce. Keep pairing codes, passwords, private paths and personal files out of reports.

Original Lumen VR code © 2026 qwe2210, [Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and [third-party notices](THIRD_PARTY_NOTICES.md). On Mac, choose **Licenses and third-party notices…**. In the headset room, open **Settings** and select **Open source licenses and copyright** in the bottom-right corner to read the offline copies.
