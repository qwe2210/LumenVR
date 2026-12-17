#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest="$PWD/.build/verification/Fixture.app/Contents"
mkdir -p "$dest/MacOS"
cp "build/Lumen-Graphics/Lumen Metal" "$dest/MacOS/Fixture"
cat > "$dest/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Fixture</string>
<key>CFBundleDisplayName</key><string>Fixture</string>
<key>CFBundleIdentifier</key><string>studio.lumen.tests.fixture</string>
<key>LumenStereoPCM</key><true/>
</dict></plist>
PLIST
codesign --force -s - "$dest/.."
