#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$PWD/.build/verification/media"
mkdir -p "$tmp"
swiftc -O -module-cache-path "$tmp/modules" Host/{Datagrams,Link}.swift Tests/Shards.swift -o "$tmp/generate"
"$tmp/generate" > "$tmp/shards.bin"
javac --release 11 -d "$tmp" Quest/ShardBuffer.java Tests/Shards.java
java -ea -cp "$tmp" studio.lumen.bridge.Shards "$tmp/shards.bin"
swiftc -O -module-cache-path "$tmp/modules" Host/{Datagrams,Link}.swift Tests/LaneHost.swift -o "$tmp/lane"
javac --release 11 -d "$tmp" -cp "$tmp" Quest/Handshake.java Tests/Lane.java
java -ea -cp "$tmp" studio.lumen.bridge.Lane "$tmp/lane"
