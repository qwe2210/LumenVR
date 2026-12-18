#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
app="${LUMEN_OUTPUT:-$(pwd)/build}/Lumen.app"
res="$app/Contents/Resources"
out="${BUILD_DIR:-$(pwd)/.build/mac}"
if [[ -e "$app" ]]; then
    echo "Choose an empty LUMEN_OUTPUT (or move the previous Lumen.app out of build/)." >&2
    exit 1
fi
mkdir -p "$res" "$app/Contents/MacOS" "$out/modules"
export MACOSX_DEPLOYMENT_TARGET=14.0
flags=(-framework CoreGraphics -framework CoreImage -framework ImageIO -arch x86_64 -arch arm64 -std=c++17 -O2 -IVendor -fobjc-arc -framework Foundation -framework Metal -framework CoreVideo -framework CoreMedia -framework VideoToolbox -framework OpenGL -framework IOSurface)
clang++ "${flags[@]}" -dynamiclib -fvisibility=hidden -Wl,-install_name,@rpath/libLumenXR.dylib Runtime/Runtime.mm -o "$res/libLumenXR.dylib"
clang++ "${flags[@]}" Runtime/Native.mm -o "$res/LumenEncode"
codesign --force --sign - "$res/LumenEncode"
cp Runtime/runtime.json "$res/"
mkdir -p "$app/Contents/Frameworks"
vr="$app/Contents/Frameworks/OpenVR/bin"
mkdir -p "$vr"
python3 OpenVR/interfaces.py > "$out/generated.inc"
clang++ "${flags[@]}" -dynamiclib -fvisibility=hidden -I"$out" -Wl,-install_name,@rpath/libopenvr_api.dylib OpenVR/Client.mm -o "$app/Contents/Frameworks/libopenvr_api.dylib"
cp "$app/Contents/Frameworks/libopenvr_api.dylib" "$vr/vrclient.dylib"
install_name_tool -id @rpath/vrclient.dylib "$vr/vrclient.dylib"
codesign --force --sign - "$vr/vrclient.dylib"
codesign --force --sign - "$app/Contents/Frameworks/libopenvr_api.dylib"
mkdir -p "$vr/osx32"
cp "$vr/vrclient.dylib" "$vr/osx32/"
cp Vendor/OpenVR/LICENSE "$res/OpenVR-LICENSE"
cp Vendor/MoltenVK/libMoltenVK.dylib "$app/Contents/Frameworks/"
cp Vendor/MoltenVK/LICENSE "$res/MoltenVK-LICENSE"
sed 's@\./libMoltenVK.dylib@../Frameworks/libMoltenVK.dylib@' Vendor/MoltenVK/MoltenVK_icd.json > "$res/MoltenVK_icd.json"
codesign --force --sign - "$app/Contents/Frameworks/libMoltenVK.dylib"
cp Artwork/Coast.png Artwork/Lumen.icns Vendor/OpenXR-LICENSE Vendor/jsoncpp-LICENSE "$res/"
python3 Licenses/bundle.py "$res/Licenses"
clang -arch arm64 -arch x86_64 -O2 Runtime/Launch.c -o "$res/Launch"
cp Host/Info.plist "$app/Contents/"
for arch in arm64 x86_64;do
    swiftc -target "$arch-apple-macosx14.0" -O -module-cache-path "$(cd "$out" && pwd -P)/swiftUI" Host/*.swift -o "$out/Lumen-$arch"
done
lipo -create "$out/Lumen-arm64" "$out/Lumen-x86_64" -output "$app/Contents/MacOS/Lumen"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
python3 Licenses/bundle.py --verify "$app"
