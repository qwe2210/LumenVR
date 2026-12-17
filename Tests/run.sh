#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(pwd)/.build/verification"
mkdir -p "$tmp"
bash Tests/fixture.sh
javac --release 11 -encoding UTF-8 -d "$tmp" Quest/GameMenu.java Tests/GameMenuTest.java
java -ea -cp "$tmp" studio.lumen.bridge.GameMenuTest
clang++ -std=c++17 -IVendor Tests/Hands.cpp -o "$tmp/Hands"
"$tmp/Hands"
clang++ -std=c++17 -IVendor Tests/SpatialMath.cpp -o "$tmp/SpatialMath"
"$tmp/SpatialMath"
python3 Tests/spatial.py
for name in FilesTest GameTest; do
  swiftc -O -module-cache-path "$(cd "$tmp" && pwd -P)/modules" Host/{Beacon,Files,Link,Hub,Sound}.swift "Tests/$name.swift" -o "$tmp/$name"
  "$tmp/$name"
done
python3 Tests/smoke.py
