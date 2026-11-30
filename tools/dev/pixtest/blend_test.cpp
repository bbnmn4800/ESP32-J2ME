/* pix_blend2 must equal pix_blend on both pixels. g++ -O2 -DPIX565_NATIVE blend_test.cpp && ./a.out */
#include <stdio.h>
#include <stdlib.h>
#include "../../../espjvm/j2me/pix565.h"
int main() {
    long bad = 0, n = 0;
    for (int i = 0; i < 20000000; i++) {
        uint32_t bg = (uint32_t)rand() ^ ((uint32_t)rand() << 16), fg = (uint32_t)rand() ^ ((uint32_t)rand() << 16), a = 1 + rand() % 14;
        uint32_t want = pix_blend((uint16_t)bg, (uint16_t)fg, a) | (uint32_t)pix_blend((uint16_t)(bg >> 16), (uint16_t)(fg >> 16), a) << 16;
        n++;
        if (pix_blend2(bg, fg, a) != want) { if (bad++ < 3) printf("DIFF bg %08x fg %08x a %u: %08x want %08x\n", bg, fg, a, pix_blend2(bg, fg, a), want); }
    }
    printf("%ld pairs, %ld differ\n", n, bad);
    return bad != 0;
}
