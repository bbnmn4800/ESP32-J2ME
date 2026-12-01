/* PC test of espjvm/m3g/m3g_core.cpp against a brute-force reference: every pixel of every triangle is solved on
 * its own, in double precision and homogeneous coordinates (no clipping, snapping or stepping). */
#include "m3g_core.h"
#include "pix565.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#include <vector>
using namespace m3g;

static const int W = 240, H = 320;
static uint16_t color[W * H];
static double rz[W * H];
static uint32_t rc[W * H];
static uint32_t seed = 1;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static double frnd(double a, double b) { return a + (b - a) * (rnd() & 0xFFFFFF) / 16777215.0; }

static std::vector<uint32_t> tex8888, texKey32, texA, tile32; static std::vector<uint16_t> tex565, texKey, tile16; static std::vector<uint8_t> tex8, tile8; static uint32_t pal[256];
static const void *linear;                  /* the reference reads the texture in row order */

static uint32_t texel(const Texture &t, double u, double v)
{
    int w = 1 << t.ws, h = 1 << t.hs, x = (int)floor(u * w), y = (int)floor(v * h);
    x = t.clampS ? (x < 0 ? 0 : x >= w ? w - 1 : x) : (x & (w - 1));
    y = t.clampT ? (y < 0 ? 0 : y >= h ? h - 1 : y) : (y & (h - 1));
    int i = y * w + x;
    if (t.fmt == TEX_PAL8) return t.pal[((const uint8_t *)linear)[i]];
    if (t.fmt == TEX_565) return pix_rgb(((const uint16_t *)linear)[i]) | 0xFF000000u;
    return ((const uint32_t *)linear)[i];
}

static double cl(double v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static void reference(const Draw &d)
{
    double mvp[16];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { mvp[4 * r + c] = 0; for (int k = 0; k < 4; k++) mvp[4 * r + c] += (double)d.proj[4 * r + k] * d.modelview[4 * k + c]; }
    int at = 0;
    for (int s = 0; s < d.nStrips; at += d.strips[s], s++) for (int i = 2; i < d.strips[s]; i++) {
        double P[3][4], uv[3][2] = {}, col[3][4], fog[3];
        for (int k = 0; k < 3; k++) {
            int ix = d.idx ? d.idx[at + i - 2 + k] : d.first + at + i - 2 + k;
            double p[3];
            for (int q = 0; q < 3; q++) p[q] = d.posSize == 2 ? ((const int16_t *)d.pos)[3 * ix + q] : d.posSize == 1 ? ((const int8_t *)d.pos)[3 * ix + q] : ((const float *)d.pos)[3 * ix + q];
            for (int q = 0; q < 4; q++) P[k][q] = mvp[4 * q] * p[0] + mvp[4 * q + 1] * p[1] + mvp[4 * q + 2] * p[2] + mvp[4 * q + 3];
            double ez = d.modelview[8] * p[0] + d.modelview[9] * p[1] + d.modelview[10] * p[2] + d.modelview[11];
            fog[k] = d.fog == FOG_LINEAR ? (d.fogFar + ez) / (d.fogFar - d.fogNear) : d.fog == FOG_EXP ? exp(d.fogDensity * ez) : 1;
            fog[k] = fog[k] < 0 ? 0 : fog[k] > 1 ? 1 : fog[k];
            if (d.nTex) {
                double a, b;
                const Texture &t = d.tex[0];
                if (t.tcSize == 1) { a = ((const int8_t *)t.tc)[t.tcComps * ix]; b = ((const int8_t *)t.tc)[t.tcComps * ix + 1]; }
                else { a = ((const int16_t *)t.tc)[t.tcComps * ix]; b = ((const int16_t *)t.tc)[t.tcComps * ix + 1]; }
                uv[k][0] = t.m[0] * a + t.m[1] * b + t.m[3]; uv[k][1] = t.m[4] * a + t.m[5] * b + t.m[7];
            }
            if (d.col) for (int q = 0; q < 4; q++) col[k][q] = q < d.colComps ? d.col[d.colComps * ix + q] : 255;
            else { col[k][0] = (d.defColor >> 16) & 255; col[k][1] = (d.defColor >> 8) & 255; col[k][2] = d.defColor & 255; col[k][3] = d.defColor >> 24; }
            col[k][3] *= d.alpha;
        }
        /* window-space homogeneous points: (x, y, w) */
        double X[3], Y[3], Wc[3];
        for (int k = 0; k < 3; k++) { X[k] = (P[k][0] + P[k][3]) * W / 2; Y[k] = (P[k][3] - P[k][1]) * H / 2; Wc[k] = P[k][3]; }
        double E[3][3];
        for (int k = 0; k < 3; k++) {
            int m = (k + 1) % 3, n = (k + 2) % 3;
            E[k][0] = Y[m] * Wc[n] - Y[n] * Wc[m]; E[k][1] = X[n] * Wc[m] - X[m] * Wc[n]; E[k][2] = X[m] * Y[n] - X[n] * Y[m];
        }
        double det = X[0] * E[0][0] + Y[0] * E[0][1] + Wc[0] * E[0][2];
        if (det == 0) continue;
        bool cw = det > 0, front = (cw != ((i & 1) != 0)) == d.cw;
        if (front ? d.cullFront : d.cullBack) continue;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            double px = x + 0.5, py = y + 0.5, b[3];
            bool in = true;
            for (int k = 0; k < 3 && in; k++) { b[k] = (E[k][0] * px + E[k][1] * py + E[k][2]) / det; if (b[k] < 0) in = false; }
            if (!in) continue;
            double iw = b[0] + b[1] + b[2];                 /* = 1/w */
            if (iw <= 0) continue;
            double z = (b[0] * P[0][2] + b[1] * P[1][2] + b[2] * P[2][2]);        /* z/w */
            if (z < -1 || z > 1) continue;
            z = (z + 1) / 2;
            if (d.depthTest && z > rz[y * W + x] + 1e-9) continue;
            double w = 1 / iw, u = 0, v = 0, c[4] = {}, f = 0;
            for (int k = 0; k < 3; k++) {
                u += b[k] * uv[k][0] * w; v += b[k] * uv[k][1] * w;
                for (int q = 0; q < 4; q++) c[q] += b[k] * w * col[k][q];
                f += b[k] * w * fog[k];
            }
            uint32_t frag = (uint32_t)(cl(c[3]) + 0.5) << 24 | (uint32_t)(cl(c[0]) + 0.5) << 16 | (uint32_t)(cl(c[1]) + 0.5) << 8 | (uint32_t)(cl(c[2]) + 0.5);
            if (d.nTex) {
                uint32_t t = texel(d.tex[0], u, v);
                bool hasA = d.tex[0].cls == CLS_RGBA;
                if (d.tex[0].func == FUNC_REPLACE) frag = hasA ? t : ((frag & 0xFF000000u) | (t & 0xFFFFFF));
                else {
                    uint32_t o = 0;
                    for (int q = 0; q < 24; q += 8) o |= (uint32_t)(((frag >> q) & 255) * ((t >> q) & 255) / 255.0 + 0.5) << q;
                    o |= (uint32_t)((frag >> 24) * (hasA ? (t >> 24) : 255) / 255.0 + 0.5) << 24;
                    frag = o;
                }
            }
            if ((frag >> 24) < d.alphaThr) continue;
            if (d.fog) for (int q = 0; q < 24; q += 8) {
                double m = ((frag >> q) & 255) * f + ((d.fogColor >> q) & 255) * (1 - f);
                frag = (frag & ~(255u << q)) | (uint32_t)(m + 0.5) << q;
            }
            if (d.blend == BLEND_ALPHA || d.blend == BLEND_ADD) {
                double a = (frag >> 24) / 255.0; uint32_t o = 0, dst = rc[y * W + x];
                for (int q = 0; q < 24; q += 8) o |= (uint32_t)(cl(((frag >> q) & 255) * a + ((dst >> q) & 255) * (d.blend == BLEND_ADD ? 1 : 1 - a)) + 0.5) << q;
                frag = o;
            }
            rc[y * W + x] = frag & 0xFFFFFF;
            if (d.depthWrite) rz[y * W + x] = z;
        }
    }
}

static void persp(float *m, double fovy, double asp, double n, double f)
{
    memset(m, 0, 64);
    double h = tan(fovy * M_PI / 360);
    m[0] = (float)(1 / (asp * h)); m[5] = (float)(1 / h); m[10] = (float)((f + n) / (n - f)); m[11] = (float)(2 * f * n / (n - f)); m[14] = -1;
}

static int bad;
static void two(void (*fn)(int)) { std::thread t(fn, 1); fn(0); t.join(); }
static void compare(const char *name, double maxPercent, int tol, bool save)
{
    int diff = 0, far = 0, drawn = 0;
    double sum = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        uint32_t a = pix_rgb(color[y * W + x]), b = rc[y * W + x];
        int m = 0;
        for (int q = 0; q < 24; q += 8) { int e = abs((int)((a >> q) & 255) - (int)((b >> q) & 255)); if (e > m) m = e; }
        sum += m;
        if (b != 0x102030) drawn++;
        if (m > tol) {
            diff++;
            /* a neighbour of the reference pixel explains it? (edges: positions are snapped to 1/16 pixel) */
            bool ok = false;
            for (int dy = -1; dy <= 1 && !ok; dy++) for (int dx = -1; dx <= 1 && !ok; dx++) {
                int X = x + dx, Y = y + dy;
                if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                uint32_t n = rc[Y * W + X]; int k = 0;
                for (int q = 0; q < 24; q += 8) { int e = abs((int)((a >> q) & 255) - (int)((n >> q) & 255)); if (e > k) k = e; }
                ok = k <= tol;
            }
            if (!ok) far++;
        }
    }
    double pc = 100.0 * diff / (W * H), pf = 100.0 * far / (W * H);
    bool fail = pf > maxPercent || pc > 6;
    printf("%-28s drawn %3d%%  off %.2f%%  not explained by a neighbour %.3f%%  mean error %.2f%s\n", name, 100 * drawn / (W * H), pc, pf, sum / (W * H), fail ? "   FAIL" : "");
    if (fail) bad++;
    if (save || fail) {
        char fn[200];
        snprintf(fn, sizeof fn, "%s/%s.ppm", getenv("OUT") ? getenv("OUT") : ".", name);
        FILE *f = fopen(fn, "wb");
        if (!f) return;
        fprintf(f, "P6 %d %d 255\n", 2 * W, H);
        for (int y = 0; y < H; y++) for (int s = 0; s < 2; s++) for (int x = 0; x < W; x++) {
            uint32_t v = s ? rc[y * W + x] : pix_rgb(color[y * W + x]);
            fputc(v >> 16, f); fputc((v >> 8) & 255, f); fputc(v & 255, f);
        }
        fclose(f);
    }
}

static void begin(void)
{
    target(color, true, W, H, 0, 0, W, H);
    viewport(0, 0, W, H, 0, 1);
    clear(0, 0, W, H, true, 0x102030, true);
    for (int i = 0; i < W * H; i++) { rz[i] = 1; rc[i] = 0x102030; }
}

int main(int argc, char **)
{
    bool save = argc > 1;
    parallel = two;
    /* a smooth texture: a wrong coordinate shows up as a colour error of the same size */
    texKey32.resize(128 * 128); texKey.resize(128 * 128); tile32.resize(128 * 128); texA.resize(128 * 128); tile16.resize(128 * 128); tile8.resize(128 * 128);
    tex8888.resize(128 * 128); tex565.resize(128 * 128); tex8.resize(128 * 128);
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000u | (uint32_t)(i << 16) | (uint32_t)((255 - i) << 8) | (uint32_t)((i * 7) & 255);
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        uint32_t a = ((x >> 4) + (y >> 4)) & 1 ? 255 : 90;
        tex8888[y * 128 + x] = a << 24 | (uint32_t)(abs(x - 64) * 3 + 32) << 16 | (uint32_t)(abs(y - 64) * 3 + 32) << 8 | 128;
        tex565[y * 128 + x] = pix_mem(tex8888[y * 128 + x]);
        tex8[y * 128 + x] = (uint8_t)(abs(x - 64) * 2 + abs(y - 64) * 2 > 255 ? 255 : abs(x - 64) * 2 + abs(y - 64) * 2);
    }
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000u | (uint32_t)i << 16 | (uint32_t)(255 - i) << 8 | 64;
    for (int i = 0; i < 128 * 128; i++) {
        bool on = ((i >> 4) + (i >> 11)) & 1;
        texKey32[i] = on ? tex8888[i] | 0xFF000000u : 0;
        texKey[i] = on ? tex565[i] : 0xF81F;
        texA[i] = (tex8888[i] & 0xFF000000u) | ((tex8888[i] >> 24) + 4) >> 3 << 16 | tex565[i];
    }

    struct Case { const char *name; int fmt, cls, func, blend, thr; bool col, fog, zt; int clamp; int posSize; int tiled = 0; } cases[] = {
        { "pal8-replace", TEX_PAL8, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, true, 0, 2 },
        { "pal8-replace-noz", TEX_PAL8, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, false, 0, 2 },
        { "565-replace", TEX_565, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, true, 0, 2 },
        { "8888-alphatest", TEX_8888, CLS_RGBA, FUNC_REPLACE, BLEND_REPLACE, 128, false, false, true, 0, 1 },
        { "8888-alpha", TEX_8888, CLS_RGBA, FUNC_REPLACE, BLEND_ALPHA, 0, false, false, true, 0, 2 },
        { "8888-add", TEX_8888, CLS_RGBA, FUNC_MODULATE, BLEND_ADD, 0, true, false, true, 0, 2 },
        { "pal8-modulate", TEX_PAL8, CLS_RGB, FUNC_MODULATE, BLEND_REPLACE, 0, false, false, true, 0, 2 },
        { "565-modulate-colors", TEX_565, CLS_RGB, FUNC_MODULATE, BLEND_REPLACE, 0, true, false, true, 0, 4 },
        { "8888-clamp", TEX_8888, CLS_RGBA, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, true, 1, 2 },
        { "pal8-fog", TEX_PAL8, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, true, true, 0, 2 },
        { "pal8-tiled", TEX_PAL8, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, true, 0, 2, 1 },
        { "565-tiled", TEX_565, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, false, true, 0, 2, 1 },
        { "8888-tiled-alpha", TEX_8888, CLS_RGBA, FUNC_REPLACE, BLEND_ALPHA, 0, false, false, true, 0, 2, 1 },
        { "8888-tiled-modulate", TEX_8888, CLS_RGBA, FUNC_MODULATE, BLEND_ALPHA, 0, true, false, true, 0, 2, 1 },
        { "key-tiled", TEX_565K, CLS_RGBA, FUNC_REPLACE, BLEND_REPLACE, 128, false, false, true, 0, 2, 1 },
        { "key-tiled-blend-colors", TEX_565K, CLS_RGBA, FUNC_MODULATE, BLEND_ALPHA, 0, true, false, false, 0, 2, 1 },
        { "pal8-tiled-colors-fog", TEX_PAL8, CLS_RGB, FUNC_MODULATE, BLEND_REPLACE, 0, true, true, true, 0, 2, 1 },
        { "565-tiled-clamp-fog", TEX_565, CLS_RGB, FUNC_REPLACE, BLEND_REPLACE, 0, false, true, true, 1, 2, 1 },
        { "pal8-alpha-const", TEX_PAL8, CLS_RGB, FUNC_REPLACE, BLEND_ALPHA, 0, false, false, true, 0, 2, 3 },
        { "565a-tiled-blend", TEX_565A, CLS_RGBA, FUNC_REPLACE, BLEND_ALPHA, 0, false, false, true, 0, 2, 1 },
        { "565a-blend-colors", TEX_565A, CLS_RGBA, FUNC_MODULATE, BLEND_ALPHA, 0, true, false, true, 0, 2, 1 },
        { "565a-add", TEX_565A, CLS_RGBA, FUNC_REPLACE, BLEND_ADD, 0, false, false, true, 0, 2, 0 },
        { "565a-test", TEX_565A, CLS_RGBA, FUNC_REPLACE, BLEND_REPLACE, 128, false, false, true, 0, 2, 1 },
        { "colors-fog", -1, 0, 0, BLEND_REPLACE, 0, true, true, true, 0, 2 },
        { "colors", -1, 0, 0, BLEND_REPLACE, 0, true, false, true, 0, 2 },
        { "flat", -1, 0, 0, BLEND_REPLACE, 0, false, false, true, 0, 2 },
        { "colors-alpha", -1, 0, 0, BLEND_ALPHA, 0, true, true, true, 0, 2 },
    };
    for (const Case &k : cases) for (int scene = 0; scene < 3; scene++) {
        begin();
        seed = 12345 + scene;
        for (int obj = 0; obj < 8; obj++) {
            int16_t p16[40 * 3]; int8_t p8[40 * 3], tc[40 * 2]; float pf[40 * 3]; uint8_t col[40 * 4];
            /* scene 0: in view; 1: large, crossing the near plane and the sides; 2: a floor towards the horizon + small things */
            double size = scene == 0 ? 30 : scene == 1 ? 120 : obj == 0 ? 127 : 12;
            for (int i = 0; i < 40; i++) {
                for (int q = 0; q < 3; q++) { double v = frnd(-size, size); p16[3 * i + q] = (int16_t)lrint(v); p8[3 * i + q] = (int8_t)lrint(v); }
                if (scene == 2 && obj == 0) { p16[3 * i] = (i & 1) ? 400 : -400; p16[3 * i + 1] = 0; p16[3 * i + 2] = (int16_t)(40 - 60 * (i / 2)); p8[3 * i] = (int8_t)((i & 1) ? 127 : -127); p8[3 * i + 1] = 0; p8[3 * i + 2] = (int8_t)(100 - 10 * (i / 2)); }
                for (int q = 0; q < 3; q++) pf[3 * i + q] = p16[3 * i + q];
                tc[2 * i] = (int8_t)frnd(-100, 100); tc[2 * i + 1] = (int8_t)frnd(-100, 100);
                for (int q = 0; q < 4; q++) col[4 * i + q] = (uint8_t)frnd(60, 255);
            }
            float mv[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, pr[16];
            double a = frnd(0, 6.28), ca = cos(a), sa = sin(a);
            mv[0] = (float)ca; mv[2] = (float)sa; mv[8] = (float)-sa; mv[10] = (float)ca;
            mv[3] = (float)frnd(-30, 30); mv[7] = (float)frnd(-30, 30); mv[11] = (float)frnd(-160, -60);
            if (scene == 2 && obj == 0) { memset(mv, 0, sizeof mv); mv[0] = mv[5] = mv[10] = mv[15] = 1; mv[7] = -25; mv[11] = 0; }
            persp(pr, 60, 0.75, 2, 1200);
            int32_t strips[] = { 12, 9, 7, 12 };
            uint16_t idx[40];
            for (int i = 0; i < 40; i++) idx[i] = (uint16_t)(scene == 2 && obj == 0 ? i : rnd() % 40);
            Draw d;
            memset(&d, 0, sizeof d);
            d.pos = k.posSize == 2 ? (void *)p16 : k.posSize == 1 ? (void *)p8 : (void *)pf; d.posSize = k.posSize; d.nVerts = 40;
            d.defColor = 0xFFC08040; d.alpha = 1;
            if (k.col) { d.col = col; d.colComps = 4; }
            d.modelview = mv; d.proj = pr;
            d.idx = (obj & 1) ? idx : NULL; d.strips = strips; d.nStrips = 4; d.minIdx = 0; d.maxIdx = 39;
            d.cullBack = (obj & 2) != 0 && !(scene == 2 && obj == 0); d.cw = (obj & 4) != 0;
            d.depthTest = d.depthWrite = k.zt; d.colorWrite = true; d.blend = (uint8_t)k.blend; d.alphaThr = (uint8_t)k.thr; d.persp = true;
            if (k.fog) { d.fog = FOG_LINEAR; d.fogColor = 0x8090A0; d.fogNear = 20; d.fogFar = 250; }
            if (k.fmt >= 0) {
                Texture &t = d.tex[0];
                d.nTex = 1; t.fmt = (uint8_t)k.fmt; t.cls = (uint8_t)k.cls; t.func = (uint8_t)k.func; t.ws = t.hs = 7;
                t.px = k.fmt == TEX_PAL8 ? (void *)tex8.data() : k.fmt == TEX_565 ? (void *)tex565.data() : (void *)tex8888.data();
                t.pal = pal; t.palSize = 256; t.tc = tc; t.tcSize = 1; t.tcComps = 2; t.clampS = t.clampT = (uint8_t)k.clamp;
                linear = t.px;
                if (k.fmt == TEX_565K) { linear = texKey32.data(); t.px = texKey.data(); t.key = 0xF81F; t.binary = 1; }
                if (k.fmt == TEX_565A) t.px = texA.data();
                if (k.tiled & 1) {
                    t.tiled = 1;
                    void *dst = k.fmt == TEX_PAL8 ? (void *)tile8.data() : k.fmt == TEX_8888 || k.fmt == TEX_565A ? (void *)tile32.data() : (void *)tile16.data();
                    static const void *done;
                    if (done != t.px) tile(t, t.px, dst);
                    done = t.px;
                    t.px = dst;
                }
                if (k.tiled & 2) d.defColor = 0x80C08040;
                t.m[0] = t.m[5] = 1.0f / 100; t.m[3] = 0.3f; t.m[7] = -0.2f;
            }
            if (obj == 0 && scene == 0) {                   /* a sky: the same triangles, nearer, without depth */
                Draw sky = d;
                float m2[16];
                memcpy(m2, mv, sizeof m2);
                m2[11] = -40;
                sky.modelview = m2; sky.depthTest = sky.depthWrite = false; sky.cullBack = sky.cullFront = false;
                draw(sky); reference(sky);
                clear(0, 0, W, H, false, 0, true);
            }
            draw(d);
            reference(d);
            if (scene == 1 && (obj & 1)) sync();          /* a frame in several steps */
        }
        finish();
        char name[64];
        snprintf(name, sizeof name, "%s-%d", k.name, scene);
        compare(name, 1.0, 24, save);
    }
    finish();
    printf(bad ? "%d comparisons FAILED\n" : "all comparisons passed\n", bad);
    return bad != 0;
}
