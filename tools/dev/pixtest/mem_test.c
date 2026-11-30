/* PC test of boards/JC4880P443C/main/fast_mem.c against byte loops, every alignment and overlap. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IRAM_ATTR
#include "fast_mem_test.inc"
int main(void) {
    static unsigned char a[700], b[700], c[700];
    long n = 0;
    for (int it = 0; it < 400000; it++) {
        int len = rand() % (rand() % 8 ? 70 : 560), so = 8 + rand() % 60, d_ = 8 + rand() % 60;
        for (int i = 0; i < 700; i++) a[i] = b[i] = (unsigned char)rand();
        int kind = rand() % 3;
        if (kind == 0) { __wrap_memset(a + d_, it, len); for (int i = 0; i < len; i++) b[d_ + i] = (unsigned char)it; }
        else if (kind == 1) { for (int i = 0; i < 700; i++) c[i] = (unsigned char)rand(); __wrap_memcpy(a + d_, c + so, len); for (int i = 0; i < len; i++) b[d_ + i] = c[so + i]; }
        else { __wrap_memmove(a + d_, a + so, len); memcpy(c, b, 700); for (int i = 0; i < len; i++) b[d_ + i] = c[so + i]; }
        if (memcmp(a, b, 700)) { printf("MISMATCH kind %d len %d src %d dst %d\n", kind, len, so, d_); return 1; }
        n++;
    }
    printf("ok, %ld cases\n", n);
    return 0;
}
