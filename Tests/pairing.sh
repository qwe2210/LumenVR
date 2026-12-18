#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(pwd)/.build/verification"
mkdir -p "$tmp"
swiftc -D LUMEN_TEST -D PAIRING_TEST -O -module-cache-path "$(cd "$tmp" && pwd -P)/modules" Host/{Beacon,Voice,Datagrams,Desktop,StreamPolicy,Link,Hub,Sound}.swift Tests/PairHost.swift -o "$tmp/PairHost"
javac --release 11 -encoding UTF-8 -d "$tmp" Quest/Handshake.java Tests/{StreamTest,PairTest}.java
java -cp "$tmp" PairTest "$tmp/PairHost"
