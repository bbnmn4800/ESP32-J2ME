#!/usr/bin/env bash
#
# One-shot build: java.base -> midp.jar -> FlintApp.jar -> ESP-IDF firmware -> merged flash image.
# Run from anywhere; it locates itself. Override paths via env vars (see CONFIG below).
#
#   ./build.sh                       # default board: JC4880P443C (ESP32-P4)
#   BOARD=ESP32-S3N16RX ./build.sh   # the original JC3248W535EN (ESP32-S3) board
#
# Requires: ESP-IDF v5.5.x, a JDK 17+ (javac/jar on PATH), make, unzip, python3.
# Produces: boards/build/<BOARD>_FlintJVM_Release.bin   (flash at 0x0 — see the DONE line)
#
set -e
set -o pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

# ---------------- CONFIG (override via environment) ----------------
: "${BOARD:=JC4880P443C}"                                # board directory under boards/
: "${ESP_IDF:=$HOME/esp/v5.5.2/esp-idf}"                 # path to ESP-IDF v5.5.x checkout
: "${GAME_JAR:=$ROOT/game/DiamondRush_s40v5.jar}"        # the J2ME game jar (NOT shipped, see game/README.md)
JDK="$ROOT/FlintJDK"
LIB="files/lib"
# -------------------------------------------------------------------

case "$BOARD" in
    JC4880P443C)   TARGET=esp32p4 ;;
    ESP32-S3N16RX) TARGET=esp32s3 ;;
    *) echo "Unknown BOARD=$BOARD (known: JC4880P443C, ESP32-S3N16RX)"; exit 1 ;;
esac

# ESP-IDF environment (skip if already exported)
if [ -z "$IDF_PATH" ]; then
    [ -f "$ESP_IDF/export.sh" ] || { echo "ESP-IDF not found at $ESP_IDF (set ESP_IDF=...)"; exit 1; }
    # shellcheck disable=SC1091
    . "$ESP_IDF/export.sh" >/dev/null 2>&1
fi

# Need javac >= 17 (FlintJDK compiles with --release 17). Use $JAVA_HOME, else PATH, else the
# Minecraft-bundled JDK 21 — whichever is first to be new enough.
javac_major() { "$1" -version 2>&1 | sed -n 's/^javac \([0-9]*\).*/\1/p'; }
for cand in ${JAVA_HOME:+"$JAVA_HOME/bin/javac"} "$(command -v javac || true)" \
            "$HOME/.minecraft/runtime/java-runtime-delta/linux/java-runtime-delta/bin/javac"; do
    if [ -x "$cand" ] && [ "$(javac_major "$cand")" -ge 17 ] 2>/dev/null; then
        export PATH="$(dirname "$cand"):$PATH"; break
    fi
done
[ "$(javac_major "$(command -v javac || echo none)")" -ge 17 ] 2>/dev/null \
    || { echo "need a JDK 17+ (javac). Install one or set JAVA_HOME=..."; exit 1; }

echo "=== java.base ==="
( cd "$JDK" && rm -rf bin && make bin/run/java.base JC=javac >/dev/null && cp bin/run/java.base.jar "$ROOT/$LIB/java.base.jar" ) \
    && echo "  java.base OK" || { echo "  java.base FAILED — aborting (stderr above)"; exit 1; }

echo "=== midp.jar ==="
rm -rf midp/bin && mkdir -p midp/bin
javac -g -XDstringConcat=inline --system=none -encoding UTF-8 --module-path "$LIB/java.base.jar" -cp "$LIB/*" \
    -d midp/bin $(find midp/src -name '*.java')
jar c0f "$LIB/midp.jar" -C midp/bin . && echo "  midp OK"

echo "=== conformance suite (files/test/conform.jar) ==="
bash tools/conform/mkjar.sh 2>&1 | { grep -v "^Note:" || true; }
[ -f files/test/conform.jar ] && echo "  conform OK"

if [ -f "$GAME_JAR" ]; then
    echo "=== extract game assets -> files/res ==="
    rm -rf files/res; mkdir -p files/res
    ( cd files/res && unzip -oq "$GAME_JAR" -x '*.class' && rm -rf META-INF )
    mkdir -p files/res/META-INF && unzip -oq "$GAME_JAR" META-INF/MANIFEST.MF -d files/res/ 2>/dev/null || true
    cp files/res/META-INF/MANIFEST.MF files/res/MANIFEST.MF 2>/dev/null || true
    echo "  res files: $(find files/res -type f | wc -l)"

    echo "=== app FlintApp.jar ==="
    rm -rf apps/GameRun/stage apps/GameRun/bin; mkdir -p apps/GameRun/stage apps/GameRun/bin
    ( cd apps/GameRun/stage && unzip -oq "$GAME_JAR" '*.class' )
    javac -g -XDstringConcat=inline --system=none -encoding UTF-8 --module-path "$LIB/java.base.jar" \
        -cp "$LIB/*:apps/GameRun/stage" -d apps/GameRun/bin apps/GameRun/src/*.java
    cp apps/GameRun/bin/*.class apps/GameRun/stage/
    jar c0fe files/FlintApp.jar Main -C apps/GameRun/stage . && echo "  app OK"
else
    # Never wipe staged assets when the jar is missing: files/res + files/FlintApp.jar are only
    # regenerable from it. Reuse what is already staged.
    echo "=== game jar NOT FOUND ($GAME_JAR) — reusing staged files/res + files/FlintApp.jar ==="
    [ -f files/FlintApp.jar ] && [ -n "$(ls -A files/res 2>/dev/null)" ] \
        || { echo "  nothing staged either. See game/README.md (or set GAME_JAR=...)"; exit 1; }
fi

echo "=== firmware ($BOARD, $TARGET) ==="
cd "boards/$BOARD"
[ -f sdkconfig ] || idf.py set-target "$TARGET" >/dev/null
idf.py build 2>&1 | tail -20
echo "  firmware OK"   # only reached if idf.py build succeeded (set -e + pipefail)

cd build
echo "=== pack storage partition + merge flash image ==="
# Chip, flash offsets and the storage partition's offset/size all come from this build's own outputs
# (flasher_args.json + partition table): the P4 bootloader sits at 0x2000 (S3: 0x0) and the boards
# use different partition layouts, so nothing is hard-coded here.
read -r CHIP STO_OFF STO_SIZE < <(python3 - <<'PY'
import json, os, subprocess, sys
d = json.load(open("flasher_args.json"))
csv = subprocess.check_output([sys.executable, os.environ["IDF_PATH"] + "/components/partition_table/gen_esp32part.py",
                               "partition_table/partition-table.bin"], stderr=subprocess.DEVNULL).decode()
def num(v):
    return int(v[:-1]) * (1024 if v[-1] == "K" else 1024 * 1024) if v[-1] in "KM" else int(v, 0)
for line in csv.splitlines():
    f = [x.strip() for x in line.split(",")]
    if f and f[0] == "storage":
        print(d["extra_esptool_args"]["chip"], hex(num(f[3])), hex(num(f[4])))
PY
)
[ -n "$STO_SIZE" ] || { echo "  could not read the storage partition from the partition table — aborting"; exit 1; }
python3 "$IDF_PATH/components/fatfs/wl_fatfsgen.py" --output_file storage.bin \
    --partition_size "$STO_SIZE" --sector_size 512 --long_name_support ../../../files >/dev/null
FLASH_ARGS=$(python3 -c "import json; print(' '.join(json.load(open('flasher_args.json'))['write_flash_args']))")
FLASH_FILES=$(python3 -c "import json; d=json.load(open('flasher_args.json'))['flash_files']; print(' '.join(k+' '+v for k,v in sorted(d.items(), key=lambda kv:int(kv[0],16))))")
OUT="boards/build/${BOARD}_FlintJVM_Release.bin"
mkdir -p "$ROOT/boards/build"
MERGE_LOG=$(python3 -m esptool --chip "$CHIP" merge_bin $FLASH_ARGS -o "$ROOT/$OUT" $FLASH_FILES "$STO_OFF" storage.bin 2>&1) \
    || { echo "$MERGE_LOG"; echo "  merge_bin FAILED"; exit 1; }
echo "$MERGE_LOG" | grep -iE 'Wrote' | tail -1

echo "=== DONE $(date +%H:%M) -> $OUT  (chip $CHIP, storage @$STO_OFF) ==="
echo "Flash:  $IDF_PYTHON_ENV_PATH/bin/python -m esptool --chip $CHIP -p /dev/ttyACM0 write_flash -z 0x0 $OUT"
echo "Play:   python3 tools/play.py /dev/ttyACM0"
