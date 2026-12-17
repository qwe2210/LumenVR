# Dependency and signing notes

[English](README.md) · [简体中文](README.zh-CN.md) · [License catalog](THIRD_PARTY_NOTICES.md)

## Binary provenance

The repository includes three prebuilt third-party libraries. Run `shasum -a 256 -c Vendor/SHA256SUMS.txt` at the repository root. See [NOTICE](NOTICE), [copyright credits](Licenses/ATTRIBUTIONS.txt) and the [license catalog](THIRD_PARTY_NOTICES.md) for individual terms. Use the same license files when redistributing builds.

| File | Source and verification for v1.6.0 | Used by |
|---|---|---|
| `Vendor/libopenxr_loader.a` | [OpenXR SDK release-1.1.59](https://github.com/KhronosGroup/OpenXR-SDK/tree/release-1.1.59), Apache-2.0 option. Both architecture slices matched fresh builds after comparing all archive members without their timestamps. | Mac OpenXR test clients |
| `Vendor/libopenxr_loader.so` | [Khronos Android AAR 1.1.59](https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.59/), `jni/arm64-v8a/libopenxr_loader.so`. Exact byte match. AAR license matches [Apache-2.0](Vendor/OpenXR-LICENSE). | Quest client |
| `Vendor/MoltenVK/libMoltenVK.dylib` | [MoltenVK v1.4.2](https://github.com/KhronosGroup/MoltenVK/releases/tag/v1.4.2), `MoltenVK-macos.tar`, Apache-2.0. Exact byte match before app signing. The host build changes the bundled ICD path and signs the copied library. | Mac host bundle and Vulkan tests |

The [Apache 2.0 license](https://www.apache.org/licenses/LICENSE-2.0) permits redistribution in source and object form subject to its conditions. Other components retain their own licenses, including the MIT, Boost and BSD texts and LLVM exceptions in the catalog. The OpenVR layer is built from this repository. Only Valve headers and ABI declarations are vendored under the [Valve BSD license](Vendor/OpenVR/LICENSE). The Valve loader, Android SDK/NDK tools, FFmpeg and games are not bundled.

Rebuild the Mac test loader from an extracted copy of the upstream SDK with CMake 3.31 and Apple's toolchain. Run in an empty directory with `SDK_SRC` set to the extracted SDK directory. Keep source and build directories separate.

```sh
for cpu in arm64 x86_64; do
  cmake -S "$SDK_SRC" -B "$cpu" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DDYNAMIC_LOADER=OFF -DCMAKE_OSX_ARCHITECTURES="$cpu" -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0
  cmake --build "$cpu" --target openxr_loader
done
lipo -create arm64/src/loader/libopenxr_loader.a x86_64/src/loader/libopenxr_loader.a -output libopenxr_loader.a
```

`Tests/Board.h` embeds shaders generated from the adjacent vertex and fragment sources. Regenerate only after edits with `GLSLC=/path/to/glslc python3 Tests/shaders.py`. [The icon source](Artwork/Icon.swift) accompanies the icons.

## Build and signing

- Mac builds are universal and signed locally with an ad hoc identity. Verify with `codesign --verify --deep --strict build/Lumen.app`. Ad hoc signing does not identify a Developer ID team or imply notarization.
- Both scripts default to `build/` for products and `.build/` for intermediates. Use an absolute `LUMEN_OUTPUT` to choose another output directory and `BUILD_DIR` to change intermediates. The basic tests expect default locations.
- The Quest build uses JDK 21, API level 35, Build Tools 35.0.0, NDK r27c and Python 3.9+. Set `ANDROID_HOME` to the SDK root. `ANDROID_NDK_HOME` and `BUILD_TOOLS` can point to alternate absolute paths for the specified versions.
- The default development certificate belongs to the local developer. `LUMEN_DEV_KEY_DIR` overrides its private directory. Keep the directory out of version control and back it up securely.
- To use an existing Android identity, provide an external `LUMEN_KEYSTORE` path, `LUMEN_KEY_ALIAS` (defaults to `lumen`), `LUMEN_STORE_PASS` and optionally `LUMEN_KEY_PASS` through a private build environment. The script passes password variable names to apksigner. Never place secrets in source, shell history, reports or CI logs. Confirm the signer against a previous known-good APK using `apksigner verify --print-certs` before distributing an update. See [Android app signing](https://developer.android.com/studio/publish/app-signing).
- Both builds invoke [the catalog verifier](Licenses/bundle.py). It checks each bundled notice byte for byte. Mac stores them under `Contents/Resources/Licenses`, Quest under `assets/licenses`.

## 中文说明

仓库只包含上表中的三个第三方预编译库。Mac 的 OpenXR 静态加载器仅用于校验程序。Quest 加载器和 MoltenVK 来自上游发行物。重新分发时请一并保留许可、版权声明和修改记录。

默认 Android 开发签名保存在仓库之外。需要使用自己的签名时，用上表下方列出的环境变量传入外部密钥库、别名和口令。请勿在仓库、日志或命令历史中写入凭据。正式 APK 的签名私钥不在本仓库。
