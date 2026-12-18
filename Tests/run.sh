#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(pwd)/.build/verification"
mkdir -p "$tmp"
bash Tests/fixture.sh
javac --release 11 -d "$tmp" Quest/VideoWindow.java Tests/VideoWindowTest.java Quest/AvcTiming.java Tests/AvcTimingTest.java
java -ea -cp "$tmp" studio.lumen.bridge.AvcTimingTest
java -ea -cp "$tmp" studio.lumen.bridge.VideoWindowTest
javac --release 11 -encoding UTF-8 -d "$tmp" Quest/GameMenu.java Tests/GameMenuTest.java
java -ea -cp "$tmp" studio.lumen.bridge.GameMenuTest
javac --release 11 -encoding UTF-8 -d "$tmp" Quest/DesktopPacer.java Tests/DesktopPacerTest.java
java -ea -cp "$tmp" studio.lumen.bridge.DesktopPacerTest
clang++ -std=c++17 -IVendor Tests/Hands.cpp -o "$tmp/Hands"
"$tmp/Hands"
clang++ -std=c++17 -IVendor Tests/SpatialMath.cpp -o "$tmp/SpatialMath"
"$tmp/SpatialMath"
clang++ -std=c++17 -IVendor Tests/Screen.cpp -o "$tmp/Screen"
"$tmp/Screen"
clang++ -std=c++17 -IVendor Tests/Manipulation.cpp -o "$tmp/Manipulation"
"$tmp/Manipulation"
clang++ -std=c++17 -IVendor Tests/Panels.cpp -o "$tmp/Panels"
"$tmp/Panels"
python3 Tests/spatial.py
for name in DesktopTest GameTest; do
  swiftc -O -module-cache-path "$(cd "$tmp" && pwd -P)/modules" Host/{Beacon,Voice,Datagrams,Desktop,StreamPolicy,Link,Hub,Sound}.swift "Tests/$name.swift" -o "$tmp/$name"
  "$tmp/$name"
done
python3 Tests/smoke.py
