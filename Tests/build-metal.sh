#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest="${LUMEN_OUTPUT:-$(pwd)/build}/Lumen-Graphics"
mkdir -p "$dest"
clang++ -std=c++17 -arch arm64 -arch x86_64 -O2 -mmacosx-version-min=14.0 -fobjc-arc -IVendor \
  Tests/Metal.mm Vendor/libopenxr_loader.a -framework Foundation -framework Metal \
  -framework CoreGraphics -o "$dest/Lumen Metal"
codesign --force --sign - "$dest/Lumen Metal"
codesign --verify --strict "$dest/Lumen Metal"
clang++ -std=c++17 -arch arm64 -arch x86_64 -O2 -mmacosx-version-min=14.0 -fobjc-arc -IVendor \
  -DLUMEN_LAYERS Tests/Metal.mm Vendor/libopenxr_loader.a -framework Foundation -framework Metal \
  -framework CoreGraphics -framework CoreText -o "$dest/Lumen Layers"
codesign --force --sign - "$dest/Lumen Layers"
codesign --verify --strict "$dest/Lumen Layers"
frameworks="$(dirname "$dest")/Lumen.app/Contents/Frameworks"
clang++ -std=c++17 -arch arm64 -arch x86_64 -O2 -mmacosx-version-min=14.0 -fobjc-arc -IVendor \
  -framework CoreGraphics -framework CoreText Tests/OpenVRBoard.mm "$frameworks/libopenvr_api.dylib" -framework Foundation -framework Metal \
  -Wl,-rpath,@loader_path/../Lumen.app/Contents/Frameworks -o "$dest/Lumen OpenVR"
codesign --force --sign - "$dest/Lumen OpenVR"
codesign --verify --strict "$dest/Lumen OpenVR"
