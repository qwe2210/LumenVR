#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
tmp="$(pwd)/.build/verification"
mkdir -p "$tmp"
bash Tests/fixture.sh
swiftc -D LUMEN_TEST -O -module-cache-path "$(cd "$tmp" && pwd -P)/modules" Host/{Beacon,Files,Link,Hub,Sound}.swift Tests/HostTest.swift -o "$tmp/ReceiverHost"
javac --release 11 -encoding UTF-8 -d "$tmp" Quest/Handshake.java Tests/StreamTest.java
java -cp "$tmp" StreamTest "$tmp/ReceiverHost" "$tmp/play"
