#!/usr/bin/env bash
# Build files/test/conform.jar: the JVM conformance suite (see run.py).
set -e
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
JDK="$HOME/.minecraft/runtime/java-runtime-delta/linux/java-runtime-delta/bin"
major() { "$1" -version 2>&1 | sed -n 's/^javac \([0-9]*\).*/\1/p'; }
for cand in ${JAVA_HOME:+"$JAVA_HOME/bin"} "$(dirname "$(command -v javac || echo /none/x)")" "$JDK"; do
    if [ -x "$cand/javac" ] && [ "$(major "$cand/javac")" -ge 17 ]; then JDK="$cand"; break; fi
done
rm -rf "${HERE:?}/bin"
mkdir -p "$HERE/bin" "$ROOT/files/test"
python3 "$HERE/mkold.py" "$HERE/bin"
"$JDK/javac" -nowarn -XDstringConcat=inline --release 17 -encoding UTF-8 -cp "$HERE/bin" -d "$HERE/bin" "$HERE"/src/conf/*.java
"$JDK/jar" c0fe "$ROOT/files/test/conform.jar" conf.Conform -C "$HERE/bin" .
