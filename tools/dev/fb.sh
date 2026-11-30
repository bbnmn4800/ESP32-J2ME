#!/usr/bin/env bash
# Build and flash the default board; prints only errors. Logs in tools/dev/out/.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
OUT=tools/dev/out; mkdir -p $OUT
./build.sh "$@" > $OUT/build.log 2>&1
if ! grep -q "=== DONE" $OUT/build.log; then
    echo "BUILD FAILED"
    grep -hE "error:|undefined reference" $OUT/build.log | cut -c1-220 | head -14
    ls -t boards/JC4880P443C/build/log/idf_py_std* 2>/dev/null | head -2 | xargs grep -hE "error:|undefined reference|overflowed" 2>/dev/null | cut -c1-220 | sort -u | head -14
    exit 1
fi
for i in 1 2 3; do
    ~/.espressif/python_env/idf5.5_py3.12_env/bin/python -m esptool --chip esp32p4 -p /dev/ttyACM0 -b 921600 write_flash -z 0x0 boards/build/JC4880P443C_FlintJVM_Release.bin > $OUT/flash.log 2>&1 \
        && grep -q "Hash of data verified" $OUT/flash.log && { echo FLASHED; sleep 3; exit 0; }
    sleep 2
done
echo "FLASH FAILED"; tail -5 $OUT/flash.log; exit 1
