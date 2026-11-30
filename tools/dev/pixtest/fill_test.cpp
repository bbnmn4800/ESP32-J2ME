/* Old polygon fill vs. the incremental one: must give identical pixels. g++ -O2 fill_test.cpp && ./a.out */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct { int x0, y0, x1, y1; } Clip;
namespace Old {
#include "old_fill.inc"
}
namespace New {
#include "new_fill.inc"
}
int main() {
    static uint8_t a[240 * 320 * 2], b[240 * 320 * 2];
    srand(1);
    long bad = 0, total = 0;
    for (int it = 0; it < 400000; it++) {
        int n = 3 + rand() % (it % 50 == 0 ? 30 : 5), xs[64], ys[64];
        int range = (it % 7 == 0) ? 30000 : (it % 5 == 0) ? 2000 : 400;
        for (int i = 0; i < n; i++) { xs[i] = rand() % range - range / 4; ys[i] = rand() % range - range / 4; if (it % 3 == 0 && i) ys[i] = ys[i - 1] + rand() % 9 - 4; }
        Clip c = { rand() % 60, rand() % 60, 240 - rand() % 60, 320 - rand() % 60 };
        int col = rand() & 0xFFFF;
        memset(a, 0x5A, sizeof a); memset(b, 0x5A, sizeof b);
        Old::fill_poly(a, 240, &c, xs, ys, n, col);
        New::fill_poly(b, 240, &c, xs, ys, n, col);
        total++;
        if (memcmp(a, b, sizeof a)) { if (bad++ < 3) { printf("DIFF it=%d n=%d:", it, n); for (int i = 0; i < n; i++) printf(" (%d,%d)", xs[i], ys[i]); puts(""); } }
    }
    printf("%ld polygons, %ld differ\n", total, bad);
    return bad != 0;
}
