#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Package the existing signed app without changing it or copying sibling files.
set -euo pipefail
cd "$(dirname "$0")"
out="${LUMEN_OUTPUT:-$(pwd)/build}"
app="$out/Lumen.app"
if [[ ! -d "$app" || -L "$app" ]]; then
    echo "Run ./build-mac.sh first." >&2
    exit 1
fi
version=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
dmg="$out/Lumen-macOS-v$version.dmg"
if [[ -e "$dmg" || -L "$dmg" ]]; then
    echo "Already exists: $dmg" >&2
    exit 1
fi
codesign --verify --deep --strict "$app"
python3 Licenses/bundle.py --verify "$app"
stage=$(mktemp -d "${TMPDIR:-/tmp}/lumen-dmg.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
ditto --noextattr --norsrc "$app" "$stage/Lumen.app"
codesign --verify --deep --strict "$stage/Lumen.app"
ln -s /Applications "$stage/Applications"
hdiutil create -quiet -fs HFS+ -format UDRO -nospotlight -noanyowners \
    -volname "Lumen VR $version" -srcfolder "$stage" "$dmg"
hdiutil verify -quiet "$dmg"
echo "$dmg"
