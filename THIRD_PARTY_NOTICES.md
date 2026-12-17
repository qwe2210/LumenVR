# LumenVR 第三方许可与版权声明

LumenVR 自有代码采用 Apache License 2.0。第三方材料各自适用下列条款。
Mac 与 Quest 均附带这份完整清单，组件的使用范围见各节。源码中的路径以项目根目录为起点。
应用内可按组件名查看相应原文。各组件的上游版权行汇总在 [ATTRIBUTIONS.txt](Licenses/ATTRIBUTIONS.txt)。

## 两端共用

**OpenXR SDK 1.1.59** · Copyright 2017-2026 The Khronos Group Inc. 及其他贡献者。
使用 [OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.59)
的头文件、Mac 静态加载器和 [Android arm64 加载器](https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.59/)。
核心代码按 [Apache 2.0](Vendor/OpenXR-LICENSE) 使用，允许二选一的文件保留其 MIT 选项。
源码中的 Vendor/COPYING.adoc 和 Vendor/LICENSES 保留上游的逐文件许可说明。

**JsonCpp** · Copyright (c) 2007-2010 Baptiste Lepilleur and The JsonCpp Authors.
OpenXR 加载器使用 SDK 随附的 [JsonCpp](https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.59/src/external/jsoncpp)。
公有领域声明及 MIT 条款见 [jsoncpp-LICENSE](Vendor/jsoncpp-LICENSE)。

## Quest 客户端

**jnipp** · Copyright (c) 2016 Mitchell Dowd.
Android 加载器包含 [jnipp](https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.59/src/external/jnipp)，
见 [MIT 许可](Licenses/jnipp.txt)。

**Android JNI wrappers** · Copyright 2020-2021, Collabora, Ltd.
Android 加载器包含 [JNI 封装](https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.59/src/external/android-jni-wrappers)，
见 [Boost Software License 1.0](Vendor/LICENSES/BSL-1.0.txt)。

**LLVM 运行库** · Quest 原生客户端静态链接 Android NDK 的 C++ 标准库。
[LLVM.txt](Licenses/LLVM.txt) 从 [NDK r27c](https://github.com/android/ndk/releases/tag/r27c)
的 NOTICE.toolchain 原样摘录 compiler_rt、libc++、libc++abi 的三个完整区段，含 Apache 2.0、
LLVM Exceptions、上游版权及历史许可。升级 NDK 时需重新核对。

## Mac 主机和兼容层

**OpenVR SDK** · Copyright (c) 2015, Valve Corporation. All rights reserved.
使用 [Valve OpenVR](https://github.com/ValveSoftware/openvr) 2.15.6 和历史版本的头文件及接口定义。
见 [BSD 3-Clause](Vendor/OpenVR/LICENSE)。随包的 OpenVR 兼容库由 LumenVR 构建，未随包分发 Valve 加载器。

**Vulkan-Headers 1.4.357** · Copyright 2014-2026 The Khronos Group Inc.
[Vulkan 与视频头文件](https://github.com/KhronosGroup/Vulkan-Headers/tree/e3b1eec08173d6b825cd3ac88c885a63b621504a)
按 [Apache 2.0](LICENSE) 使用，保留原文件的 MIT 选项。

**MoltenVK 1.4.2** · Copyright (c) 2015-2026 The Brenwill Workshop Ltd. 及其他贡献者。
使用 [官方 macOS 通用动态库及驱动清单](https://github.com/KhronosGroup/MoltenVK/releases/tag/v1.4.2)，
见 [Apache 2.0](Vendor/MoltenVK/LICENSE)。打包时调整清单内的动态库路径并在本机签名，详见 [NOTICE](NOTICE)。

以下同时收录 MoltenVK [依赖版本表](https://github.com/KhronosGroup/MoltenVK/tree/v1.4.2/ExternalRevisions)
中与着色器转换和缓存相关的许可。部分文件只参与构建，未单独随包分发。

- [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross/tree/6c09849fe88c48eaed08413aa022aaa136a3a057) · Arm Limited 等。核心代码采用 [Apache 2.0](LICENSE)。特定头文件的 MIT 和 Khronos 授权见 [SPIRV-Cross.txt](Licenses/SPIRV-Cross.txt)。
- [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools/tree/0d6fd73ca73830ccab5fa1f00ed5ed40124e2c55) · Google、The Khronos Group Inc. 等。见 [Apache 2.0](LICENSE)。
- [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers/tree/29981f65241605e08b0ede4cfeb999fe3b723c6a) · Copyright (c) 2015-2024 The Khronos Group Inc. 逐文件许可见 [SPIRV-Headers.txt](Licenses/SPIRV-Headers.txt)。
- [cereal](https://github.com/USCiLab/cereal/tree/a56bad8bbb770ee266e930c95d37fff2a5be7fea) · Copyright (c) 2013-2022, Randolph Voorhies, Shane Grant. All rights reserved. 见 [BSD 3-Clause](Licenses/cereal.txt)。部分头文件同时致谢 Boost.Serialization 的 Robert Ramey 和 David Abrahams，见 [Boost Software License 1.0](Vendor/LICENSES/BSL-1.0.txt)。

## 其他工具

测试用的 FFmpeg 由开发环境单独提供。Mac 和 Quest 安装包均不包含 FFmpeg。
此清单限于 LumenVR 串流软件，独立游戏及外部适配器分别管理其许可。
