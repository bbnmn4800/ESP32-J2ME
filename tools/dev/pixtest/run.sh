#!/usr/bin/env bash
# PC tests of the pixel and memory loops. The code under test is extracted from the firmware sources.
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT=../../..; OUT=../out; mkdir -p $OUT
sed 's/#include "esp_attr.h"//' $ROOT/boards/JC4880P443C/main/fast_mem.c > fast_mem_test.inc
python3 - <<'PY'
t = open('../../../espjvm/j2me/flint_native_pix.cpp').read()
a = t.index('static inline void copy16('); z = t.index('jobject NativePix_Spans')
b = t.index('/* n pixels of a row, starting'); e = t.index('/* Transformed region: the pixel painted')
open('span_code.inc', 'w').write(t[a:z] + t[b:e])
PY
gcc -O2 -fno-builtin -o $OUT/mem_test mem_test.c && $OUT/mem_test
g++ -std=c++17 -O1 -o $OUT/span_test span_test.cpp && $OUT/span_test
g++ -O2 -DPIX565_NATIVE -o $OUT/blend_test blend_test.cpp && $OUT/blend_test
