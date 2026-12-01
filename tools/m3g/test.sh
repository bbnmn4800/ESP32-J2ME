#!/usr/bin/env bash
# 3D renderer on the PC: compare with the reference rasterizer. `test.sh save` keeps the pictures in tools/dev/out/m3g.
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1
export OUT=tools/dev/out/m3g; mkdir -p $OUT
g++ -O2 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize=float-cast-overflow -DPIX565_NATIVE -Iespjvm/m3g -Iespjvm/j2me \
    tools/m3g/test.cpp espjvm/m3g/m3g_core.cpp -lpthread -o $OUT/test && $OUT/test "$@"
