# Lumen VR 1.9 guide

[简体中文](GUIDE-1.9.zh-CN.md) · [Project and build instructions](README.md)

Install both v1.9.0 apps, build 25. Source builds use the release package name by default. Keep your local signing key for future updates. Android requires the original signer for an in-place update.

## Try a game first

1. Connect over USB and add your build of `build/Lumen-Graphics/Lumen Layers` to the Mac library. Leave desktop sharing and voice off for the first test. Press the left ☰ button to exit.
2. Stop the host to choose Smooth, Balanced, Quality or Custom. Per-app settings take precedence. Choose H.264 or HEVC manually if needed. The source build defaults to HEVC at widths of 1832 pixels per eye and above on native Apple silicon hosts. The 2064 preset always uses HEVC. For hardware encoder issues try 1536, 72 Hz and H.264.
3. In the room, open **Settings → Motion & devices** to adjust walking speed, choose 15°, 30° or 45° turns, or enable smooth turning. In game, use **☰ → ⚙ → Video & voice** to change brightness, contrast, saturation, gamma, sharpness and the current bitrate cap. Reset restores the five picture controls. The default path skips color processing.
4. With screenshots enabled on the host, request a single-eye PNG from the headset. Check **Pictures / Lumen** on the Mac to verify that the file was saved.

## Features and limits

| Area | How it works |
| --- | --- |
| Wireless media | Enable experimental UDP + FEC in the host settings. LAN and Wi-Fi Direct try the media path after validating the peer. Each parity shard can recover one missing fragment per group of up to eight. TCP carries keyframes, sequencing, controls and extra panels. Repeated failures return media to TCP. USB stays on TCP. The speed estimate comes from a short local burst. |
| Frame quality | Optional fixed peripheral sampling simplifies detail around the center without gaze data. Dynamic rendering requires the game to read the private Lumen function `lumenRenderScale` and adjust its viewport and submitted image rect. See [Metal.mm](Tests/Metal.mm). Stream dimensions remain fixed. |
| Game interfaces | OpenXR exposes poses for 26 optical joints per hand while tracking and game focus are active. OpenVR provides an approximate 31-bone skeleton with auxiliary bones derived from fingertips. Metal can use first-projection depth for panel occlusion. Vulkan and OpenGL validate depth submissions only. The library stethoscope checks binary hints. Confirm compatibility by launching the game. |
| Multiple panels | With sharing off, choose up to three displays or windows on Mac Desktop. Additional panels are capped at 1080p. Including any window disables system audio. View only lets you arrange virtual panels. To interact with their contents, grant Accessibility on the Mac and select Allow control. |
| Microphone | Off by default. Install BlackHole 2ch separately, choose it as the game's input and keep the system output unchanged. Allow requests on the Mac, grant microphone access on Quest and enable it again. Adjust gain, hold left Y to talk or enable device noise suppression where supported. Push-to-talk reserves Y. Capture stops on game exit, disconnect or backgrounding. |
| Devices & tools | Optional login launch and authorized USB detection, battery readings and diagnostics containing state and counters. Controller battery levels depend on device support. Pair on LAN with six digits. Explicitly trust a headset on the Mac to reconnect at the same address. Pair again on address changes. Stop the host to revoke trust. Forget saved Macs under Motion & devices on Quest. |

## Working with windows in VR

- Point directly at any panel. Use the trigger or an index pinch to drag the bottom bar to move it, or drag the handle just outside the upper-right corner to resize proportionally around the panel’s center. While holding a panel, push the right stick up or down to adjust distance. Use one hand per panel or grab one with both hands to scale it.
- Reset position restores just that panel’s location and keeps its size and curvature. Use ••• to adjust curvature, save dimensions and offsets, reset all positions, minimize or restore secondary panels, or pin a view in game. Press ☰ to interact again. Minimized streams stay active. Exit desktop closes all panels.
- If Allow control stays off, check Window focus and Mouse & keyboard under Devices & tools → Access and diagnostics. These indicate whether Lumen can identify the focused window and send input, respectively. Show in Finder locates the running copy. Separate ad hoc builds with the same name can have different signatures and may need fresh approval.
- macOS uses one pointer. With control enabled, click a window to bring it forward before typing. Select a Pinyin input source on Mac before using Pinyin keys. Input may be rejected if the target is obscured, lacks focus or cannot be identified. Actions in one window can still affect other content in its app. Sharing a whole display can allow interaction with other applications. For a shared window, Mac Desktop shows the last click or key status. Input sent means the host posted the event. An application can still ignore it.

Use trusted devices and private networks. Trusted credentials use the Mac Keychain and Android Keystore. Reconnection leaves desktop access and the microphone off. To withdraw desktop access after closing the panel, turn off sharing on the Mac.

Update checks contact GitHub on request by default. The stable host can update an installed Quest release over USB after confirmation while hosting is stopped. This requires Android SDK Build Tools and ADB. Checks cover the APK digest, signer, package and increasing build number. Preview installations disable stable APK updates.

## Reproduce the checks

Build both apps and the graphics examples as described in the README. Python video checks use FFmpeg. Intel processes on Apple silicon require Rosetta.

```sh
bash Tests/run.sh
bash Tests/pairing.sh
bash Tests/stream.sh
bash Tests/datagrams.sh
python3 Tests/graphics.py
python3 Tests/layers.py
python3 Tests/openvr.py
LUMEN_EYE_PX=1280 LUMEN_HEVC=1 LUMEN_DYNAMIC=1 LUMEN_JOINT_TEST=1 python3 Tests/smoke.py
```

Local network fixtures exercise loss, reordering, integrity and fallback. Synthetic hand samples cover tracking loss and recovery. See the README for short three-window tests. Multi-window Wi-Fi Direct and voice return still need hardware verification. Quest 3S, physical Intel Macs, the full SteamVR feature set and arbitrary third-party games remain unverified.
