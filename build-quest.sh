#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
base="$(pwd)"
dest="${LUMEN_OUTPUT:-$base/build}"
out="${BUILD_DIR:-$base/.build/quest}"
sdk="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
ndk="${ANDROID_NDK_HOME:-$sdk/ndk/27.2.12479018}"
bt="${BUILD_TOOLS:-$sdk/build-tools/35.0.0}"
jar="$sdk/platforms/android-35/android.jar"
bin="$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin"
for file in "$bin/aarch64-linux-android29-clang++" "$jar" "$bt/apksigner" "$bt/d8" "$bt/aapt2" "$bt/zipalign";do
  if [[ ! -f "$file" ]];then echo "Missing Android build input: $file" >&2; exit 1;fi
done
mkdir -p "$out" "$dest"
tmp="$(mktemp -d "$out/android.XXXXXXXX")"
mkdir -p "$tmp/lib/arm64-v8a" "$tmp/classes"
"$bin/aarch64-linux-android29-clang++" -std=c++17 -O3 -shared -fPIC -static-libstdc++ -fvisibility=hidden -IVendor -Wl,-z,max-page-size=16384 -Wl,--no-undefined Quest/Main.cpp -LVendor -lopenxr_loader -llog -landroid -ljnigraphics -lEGL -lGLESv3 -o "$tmp/lib/arm64-v8a/liblumen.so"
"$bin/llvm-strip" "$tmp/lib/arm64-v8a/liblumen.so"
cp Vendor/libopenxr_loader.so "$tmp/lib/arm64-v8a/"
javac --release 11 -encoding UTF-8 -classpath "$jar" -d "$tmp/classes" Quest/*.java
"$bt/d8" --min-api 29 --lib "$jar" --output "$tmp" "$tmp"/classes/studio/lumen/bridge/*.class
"$bt/aapt2" compile --dir Quest/res -o "$tmp/res.zip"
python3 Licenses/bundle.py "$tmp/lumen-assets/licenses"
mkdir -p "$tmp/lumen-assets/rooms"
cp Quest/Environments/*.{room,jpg} "$tmp/lumen-assets/rooms/"
cp Artwork/Coast.png "$tmp/lumen-assets/coast.png"
cp Quest/res/drawable/lumen.png "$tmp/lumen-assets/brand.png"
"$bt/aapt2" link "$tmp/res.zip" -I "$jar" --manifest Quest/AndroidManifest.xml -A "$tmp/lumen-assets" -o "$tmp/plain.apk"
(cd "$tmp";zip -q plain.apk classes.dex lib/arm64-v8a/*.so)
"$bt/zipalign" -f -P 16 4 "$tmp/plain.apk" "$tmp/aligned.apk"
# Use an external key for releases. Each developer gets a separate,
# persistent test identity. No credentials in arguments or tracked files.
if [[ -n "${LUMEN_KEYSTORE:-}" ]];then
    : "${LUMEN_STORE_PASS:?Missing external keystore password}"
    export LUMEN_KEY_PASS="${LUMEN_KEY_PASS:-$LUMEN_STORE_PASS}"
    key="$LUMEN_KEYSTORE"
    aliasName="${LUMEN_KEY_ALIAS:-lumen}"
    options=(--ks-pass env:LUMEN_STORE_PASS --key-pass env:LUMEN_KEY_PASS)
else
    umask 077
    keyDir="${LUMEN_DEV_KEY_DIR:-$HOME/.local/share/lumenvr-dev}"
    mkdir -p "$keyDir"
    key="$keyDir/dev.p12"
    aliasName=lumen
    if [[ ! -e "$key" ]];then
        python3 -c 'import secrets;print(secrets.token_hex(32))' > "$keyDir/dev.pass"
        keytool -genkeypair -alias "$aliasName" -storetype PKCS12 -keystore "$key" -storepass:file "$keyDir/dev.pass" -keyalg RSA -keysize 3072 -validity 3650 -dname "CN=LumenVR Development"
    fi
    options=(--ks-pass "file:$keyDir/dev.pass")
fi
"$bt/apksigner" sign --ks "$key" --ks-key-alias "$aliasName" "${options[@]}" --v4-signing-enabled false --out "$tmp/signed.apk" "$tmp/aligned.apk"
unset LUMEN_STORE_PASS LUMEN_KEY_PASS
"$bt/apksigner" verify --verbose "$tmp/signed.apk"
python3 Licenses/bundle.py --verify "$tmp/signed.apk"
cp "$tmp/signed.apk" "$dest/Lumen-Quest.apk"
