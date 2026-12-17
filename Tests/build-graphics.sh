#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest="${LUMEN_OUTPUT:-$(pwd)/build}/Lumen-Graphics"
mkdir -p "$dest"
common=(-std=c++17 -O2 -arch arm64 -arch x86_64 -mmacosx-version-min=14.0 -IVendor Tests/Graphics.cpp Vendor/libopenxr_loader.a -framework Foundation -framework CoreGraphics)
clang++ "${common[@]}" -framework OpenGL -o "$dest/Lumen OpenGL"
clang++ "${common[@]}" -DLUMEN_TEST_VULKAN -LVendor/MoltenVK -lMoltenVK -Wl,-rpath,@loader_path/../Lumen.app/Contents/Frameworks -o "$dest/Lumen Vulkan"
clang++ "${common[@]}" -DLUMEN_SPATIAL_TEST -framework OpenGL -o "$dest/Lumen Spatial"
for f in "$dest/Lumen Spatial" "$dest/Lumen OpenGL" "$dest/Lumen Vulkan";do
  codesign --force --sign - "$f"
  codesign --verify --strict "$f"
done
