#!/usr/bin/env bash
# What does the player's class library lack compared with CLDC 1.1? Prints javac's "cannot find symbol" list.
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
JDK="${JAVA_HOME:+$JAVA_HOME/bin}"; JDK="${JDK:-$HOME/.minecraft/runtime/java-runtime-delta/linux/java-runtime-delta/bin}"
OUT="$(mktemp -d)"
"$JDK/javac" -nowarn -Xmaxerrs 1000 -XDstringConcat=inline --system=none -encoding UTF-8 --module-path "$ROOT/files/lib/java.base.jar" \
    -cp "$ROOT/files/lib/midp.jar" -d "$OUT" "$HERE"/*.java 2>&1 | grep -E "error:|symbol:|location:|required:|found:" | paste -sd' ' | sed 's/[^ ]*Api.java:/\n/g' | sed 's/  */ /g' | cut -c1-220
