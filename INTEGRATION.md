# Connecting a Mac VR application

[English guide](README.md) · [中文指南](README.zh-CN.md)

## Launch contract

Add a trusted Mac app or executable in the library. Lumen launches a game with its own working directory, a duplex stream and process-local runtime settings. Launchers must preserve the environment and inherited descriptor 27 in the final rendering process. Only one process can own the session. Avoid initializing both APIs. The application uses the VR API normally. Only the Lumen runtime needs to interpret [the wire format](Shared/Wire.h).

### OpenXR

Use a loader that honors `XR_RUNTIME_JSON`. Some signed programs restrict library loading. Check with the game developer if loading fails. Do not disable system security or replace the game's libraries.

1. Enumerate extensions, request one graphics binding, create an HMD session with `PRIMARY_STEREO` and `OPAQUE`. Use [the Metal client](Tests/Metal.mm) or [the GL/Vulkan client](Tests/Graphics.cpp) as a working example.
2. Start the session on READY. Continue polling events. Use `xrWaitFrame`, `xrBeginFrame`, `xrSyncActions` and `xrLocateViews` with the predicted display time. Use the actual pose and all four FOV angles for each eye. Resolve multisampling before submission.
3. For each swapchain, acquire, wait, render and release. A texture array uses indices 0 and 1, with one acquire/release pair for the array. Use the recommended width **and height**. The highest output presets are rectangular. Submit left and right projection views with `xrEndFrame`.
4. Send a visible loading panel while loading assets. A zero-layer frame produces no video. A visible menu can replace the scene or follow it in the layer array. [XRLayers.h](Tests/XRLayers.h) demonstrates a world-space quad, view-space cylinder, static atlas and color scale. Enumerate `XR_KHR_composition_layer_cylinder` and `XR_KHR_composition_layer_color_scale_bias` before use.
5. The headset menu keeps tracking live but may return the session to VISIBLE. Suspend input on `XR_SESSION_NOT_FOCUSED`, resume on FOCUSED and keep the frame loop running. Handle STOPPING and session loss. [SpatialProbe.h](Tests/SpatialProbe.h) exercises origins, velocities and haptics.

| Binding | Details |
|---|---|
| Metal | Query `xrGetMetalGraphicsRequirementsKHR`. Provide a queue on the selected device. Finish writing on that queue before the runtime samples the image. |
| Vulkan | Prefer `XR_KHR_vulkan_enable2`. Enable the requested device extensions and export Metal textures via `VK_EXT_metal_objects`. A game using a Vulkan loader must supply it. The Mac app includes MoltenVK. |
| OpenGL | Use `XR_KHR_opengl_enable` and `XR_LUMEN_opengl_cgl`. Supply a current Core CGL context and keep it alive. The bridge handles the vertical conversion. See [the binding](Shared/LumenOpenGL.h). |

### Hand tracking, depth and dynamic rendering in 1.9

- Enumerate and enable `XR_EXT_hand_tracking`, create a default tracker per hand and call `xrLocateHandJointsEXT` with a valid base space, display time and 26 slots. Check `isActive` and per-joint validity before drawing. Joint velocities are marked unavailable. When inactive, release hand actions and accept controller input. See [the test client](Tests/Metal.mm).
- With `XR_KHR_composition_layer_depth`, attach depth info to each projection view. Use matching color and depth subimages, a valid depth range and near/far distances. Only the Metal compositor currently uses first-projection depth for occlusion.
- For optional dynamic scaling, look up `lumenRenderScale` through the active Lumen runtime. Its type is `float (*)()`. Keep a scale of 1 if unavailable. Use the same scale for viewport and subimage extent. See [Panel.h](Tests/Panel.h). This hook is specific to Lumen.
- For OpenVR skeletal input, declare a skeleton action and corresponding hand binding. Query activity before requesting model or parent transforms. The 31-bone result has partial tracking quality. [openvr.py](Tests/openvr.py) provides an example manifest and binding, [OpenVR.mm](Tests/OpenVR.mm) exercises both spaces.

### OpenVR

Automatic mode sets `VR_OVERRIDE` for this process. Use a compatible Valve loader or link the test client against the local API library. See [OpenVRBoard.mm](Tests/OpenVRBoard.mm). Initialize a scene application, wait for poses, apply each eye-to-head transform, render with the per-eye projection, submit once per eye and call `VR_Shutdown` at exit.

Use an action manifest with Touch bindings or legacy input. Check `IsInputAvailable` and `ShouldApplicationPause`. The application handles panel interaction using `ComputeOverlayIntersection`. Overlay content can use RGBA bytes or supported textures. API version lookup does not imply implementation of every method. See [interface generation](OpenVR/interfaces.py) and [overlay support](OpenVR/Overlay.h).

### Audio

Enable process capture on macOS 14.2+ or opt into raw PCM with a boolean `LumenStereoPCM` in the game's Info.plist. When `LUMEN_SOUND` is present, write interleaved little-endian 16-bit stereo at 48 kHz to stdout. Log only to stderr. On stop, the host may terminate the opted-in process. Save state before leaving.

## Verification

Run the build and basic tests in the [README](README.md) first. Use a Mac with a GPU session and FFmpeg 7. The following matrix targets Apple silicon with Rosetta installed.

```sh
for cpu in 0 1; do
  LUMEN_FORCE_INTEL=$cpu python3 Tests/verify-kit.py
  for width in 1024 2064; do
    LUMEN_FORCE_INTEL=$cpu LUMEN_LAYER_WIDTH=$width python3 Tests/layers.py
  done
done
python3 Tests/openvr.py
```

This covers 22 stereo checks, 16 layer checks and 6 direct OpenVR checks. Another three checks use a separately supplied x86_64 Valve SDK library, with `python3 Tests/openvr.py "/path/to/libopenvr_api.dylib"`. The pure-color probe in that test is for offline use only.

Test a trusted app using synthetic tracking from the repository root with `python3 Tests/run-game.py "build/Lumen-Graphics/Lumen Layers" --width 1832`. For the OpenVR board, substitute `build/Lumen-Graphics/Lumen OpenVR` and optionally pass `--intel`. Successful runs receive 100 frames. This does not measure motion-to-photon latency.

For a headset check, launch the Layers or OpenVR board through the library. The center cross and upper label should remain fixed, the lower curved strip should follow the head and either trigger should change the accent color. Exit through the left ☰ menu if the view is uncomfortable.

## 中文接入要点

1.9 的 OpenXR 游戏可启用 `XR_EXT_hand_tracking`，为双手分别创建追踪器，按每手 26 个关节读取。先检查活动状态和每个关节的有效位。关节速度暂不可用。OpenVR 示例提供骨骼动作、绑定及父节点和模型空间的调用方法。发生追踪丢失时请释放手势动作。Metal 的首个投影可用深度遮挡面板，其他接口仅校验深度信息。可选的 `lumenRenderScale` 是 Lumen 专用函数，找不到时保持比例 1。

从 Lumen 应用库启动可信的 Mac VR 程序。若应用另有启动器，需将环境变量和文件描述符 27 传到实际渲染进程。游戏通过标准接口读取输入、提交画面，运行时负责传输。每次只使用一套 API。

- OpenXR 按推荐宽高创建交换链，使用每眼独立位姿和四个视场角。先提交双眼场景，再按绘制顺序添加面板。加载阶段可只提交可见面板，连续零层不会产生视频。
- OpenVR 选「自动」，使用支持的加载器和场景模式。每帧等待位姿、分别渲染并各提交一次。面板点击由游戏根据射线求交结果处理。
- 头显打开本地菜单时，按焦点变化暂停游戏输入，继续出帧。音频可用系统进程捕获，或显式声明 `LumenStereoPCM` 后按上文格式写入标准输出。日志写到标准错误。
- 上述回环测试使用模拟姿态。佩戴检查请在应用库启动 Lumen Layers 或 Lumen OpenVR，确认双眼合像、上方平面固定、下方曲面随头部转动和扳机变色。
