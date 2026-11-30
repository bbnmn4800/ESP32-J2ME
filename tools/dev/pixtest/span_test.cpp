// PC test: the opacity-run blitter against a per-pixel reference. Build: see run line below.
// python3 tools/dev/pixtest/extract.py > /dev/null; g++ -O1 -fsanitize=address,undefined ...
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#define PIX565_NATIVE
#include "../../../espjvm/j2me/pix565.h"
#include "span_code.inc"

int main() {
    long checked = 0;
    for (int it = 0; it < 60000; it++) {
        srand(it);
        int w = 1 + rand() % 70, h = 1 + rand() % 6;
        std::vector<uint16_t> src(w * h);
        std::vector<uint8_t> ap((w * h + 1) / 2 + 1);
        int a = 0;
        for (int i = 0; i < w * h; i++) {
            src[i] = (uint16_t)rand();
            if (rand() % 6 == 0) { int r = rand() % 4; a = r == 0 ? 0 : r == 1 ? 15 : rand() % 16; }
            ap[i / 2] = (uint8_t)((i & 1) ? (ap[i / 2] & 0x0F) | a << 4 : (ap[i / 2] & 0xF0) | a);
        }
        uint32_t n = encode_spans(ap.data(), w, h, nullptr);
        std::vector<uint32_t> sp(n);
        encode_spans(ap.data(), w, h, sp.data());
        for (int q = 0; q < 4; q++) {
            int r = rand() % h, x = rand() % w, cnt = 1 + rand() % (w - x);
            bool mirror = rand() & 1;
            std::vector<uint16_t> d(cnt + 4), e;
            for (auto &v : d) v = (uint16_t)rand();
            e = d;
            int o = rand() % 4;
            for (int i = 0; i < cnt; i++) {
                uint32_t k = r * w + x + i, v = nib(ap.data(), k);
                uint16_t &t = e[o + (mirror ? cnt - 1 - i : i)];
                if (v == 15) t = src[k]; else if (v) t = pix_blend(t, src[k], v);
            }
            if (mirror) draw_spans_mirrored(&d[o + cnt - 1], src.data() + r * w, sp.data() + sp[r], ap.data(), r * w, x, cnt);
            else draw_spans(&d[o], src.data() + r * w, sp.data() + sp[r], ap.data(), r * w, x, cnt);
            if (d != e) { printf("MISMATCH it %d r %d x %d n %d mirror %d\n", it, r, x, cnt, mirror); return 1; }
            checked++;
        }
    }
    printf("ok, %ld rows identical\n", checked);
}
