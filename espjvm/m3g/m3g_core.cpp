#include "m3g_core.h"
#include "pix565.h"
#include <math.h>
#include <stddef.h>
#include <atomic>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_attr.h"
#define M3G_HOT
#else
#define M3G_HOT
#define heap_caps_malloc(n, c) malloc(n)
#define heap_caps_aligned_alloc(a, n, c) aligned_alloc(a, n)
#define heap_caps_free(p) free(p)
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT 0
#endif

namespace m3g {

Stats stats;

/* ---- target ------------------------------------------------------------------------------------
 * Nothing is drawn at once: triangles are set up and stored, finish() draws them, one horizontal band of the
 * picture after the other, on both cores. The depth buffer is as large as a band and in internal RAM: the
 * external RAM is far too slow for it. Only if a frame has to be drawn in several steps (its triangles do not
 * fit, or a texture changes) the depth of the whole picture is kept in between. */
static uint16_t *s_color, *s_depthAll;
static uint32_t s_depthAllSize;
static bool s_depthOn, s_saved;                            /* s_saved: s_depthAll is in use */
static int s_w, s_h, s_cx0, s_cy0, s_cx1, s_cy1;
static float s_vx, s_vy, s_vw, s_vh, s_zScale, s_zBias;    /* window = viewport transform of x/w, y/w, z/w */

static struct { bool color, depth; uint32_t rgb; int x0, y0, x1, y1; } s_clear;    /* to be done before the stored triangles */

static bool pending(void);
static void flush(bool last);

/* Triangles of the frame, in drawing order, and depth clears in between. */
struct Shade;
struct Entry { int16_t y0, y2; uint32_t at; };
#ifndef MAX_TRIS
#define MAX_TRIS 6000
#endif
#define POOL_SIZE (512 * 1024)
#define MAX_SHADES 96
#define MARK 0x80000000u
#define MAX_MARKS 8
static Entry *s_list;
static uint8_t *s_pool;
static Shade *s_shades;
static uint32_t s_nTris, s_poolAt;
static int s_nShades, s_nMarks;
static struct { int x0, x1; } s_marks[MAX_MARKS];
static Shade *s_cur;

void (*parallel)(void (*fn)(int core));

void target(uint16_t *color, bool depth, int w, int h, int cx0, int cy0, int cx1, int cy1)
{
    finish();
    s_color = color; s_depthOn = depth; s_w = w; s_h = h;
    s_cx0 = cx0 < 0 ? 0 : cx0; s_cy0 = cy0 < 0 ? 0 : cy0;
    s_cx1 = cx1 > w ? w : cx1; s_cy1 = cy1 > h ? h : cy1;
    s_saved = false;
    memset(&s_clear, 0, sizeof s_clear);
}

void viewport(int x, int y, int w, int h, float zNear, float zFar)
{
    s_vw = w * 0.5f; s_vh = h * 0.5f;
    s_vx = x + s_vw; s_vy = y + s_vh;
    s_zScale = (zFar - zNear) * 0.5f; s_zBias = (zFar + zNear) * 0.5f;
}

void clear(int x0, int y0, int x1, int y1, bool color, uint32_t rgb, bool depth)
{
    if (x0 < s_cx0) x0 = s_cx0;
    if (y0 < s_cy0) y0 = s_cy0;
    if (x1 > s_cx1) x1 = s_cx1;
    if (y1 > s_cy1) y1 = s_cy1;
    if (x0 >= x1 || y0 >= y1 || (!color && !depth)) return;
    bool all = x0 <= s_cx0 && y0 <= s_cy0 && x1 >= s_cx1 && y1 >= s_cy1;
    if (pending()) {
        if (all && color && (depth || !s_depthOn)) { s_nTris = s_poolAt = 0; s_nShades = s_nMarks = 0; }     /* nothing of it will be left */
        else if (!color && s_nMarks < MAX_MARKS && s_nTris < MAX_TRIS) {        /* depth only: a mark in the list */
            s_marks[s_nMarks].x0 = x0; s_marks[s_nMarks].x1 = x1;
            Entry &e = s_list[s_nTris++];
            e.y0 = (int16_t)y0; e.y2 = (int16_t)y1; e.at = MARK | (uint32_t)s_nMarks++;
            return;
        }
        else flush(false);
    }
    if (s_clear.color || s_clear.depth) {
        bool same = s_clear.x0 == x0 && s_clear.y0 == y0 && s_clear.x1 == x1 && s_clear.y1 == y1;
        if (!same) flush(false);
        else { if (!color) rgb = s_clear.rgb; color |= s_clear.color; depth |= s_clear.depth; }
    }
    s_clear.color = color; s_clear.depth = depth; s_clear.rgb = rgb;
    s_clear.x0 = x0; s_clear.y0 = y0; s_clear.x1 = x1; s_clear.y1 = y1;
}

static void fill16(uint16_t *p, int n, uint16_t m)
{
    uint16_t *e = p + n;
    if (((uintptr_t)p & 2) && p < e) *p++ = m;
    uint32_t v = (uint32_t)m << 16 | m;
    for (; p + 8 <= e; p += 8) { uint32_t *q = (uint32_t *)p; q[0] = v; q[1] = v; q[2] = v; q[3] = v; }
    while (p < e) *p++ = m;
}

/* ---- matrices ---------------------------------------------------------------------------------- */
void mul(float *dst, const float *a, const float *b)
{
    float t[16];
    for (int r = 0; r < 4; r++) {
        float a0 = a[4 * r], a1 = a[4 * r + 1], a2 = a[4 * r + 2], a3 = a[4 * r + 3];
        for (int c = 0; c < 4; c++) t[4 * r + c] = a0 * b[c] + a1 * b[4 + c] + a2 * b[8 + c] + a3 * b[12 + c];
    }
    memcpy(dst, t, sizeof t);
}

bool invert(float *dst, const float *m)
{
    float s0 = m[0] * m[5] - m[4] * m[1], s1 = m[0] * m[6] - m[4] * m[2], s2 = m[0] * m[7] - m[4] * m[3];
    float s3 = m[1] * m[6] - m[5] * m[2], s4 = m[1] * m[7] - m[5] * m[3], s5 = m[2] * m[7] - m[6] * m[3];
    float c5 = m[10] * m[15] - m[14] * m[11], c4 = m[9] * m[15] - m[13] * m[11], c3 = m[9] * m[14] - m[13] * m[10];
    float c2 = m[8] * m[15] - m[12] * m[11], c1 = m[8] * m[14] - m[12] * m[10], c0 = m[8] * m[13] - m[12] * m[9];
    float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (det == 0 || !(fabsf(det) < INFINITY)) return false;
    float k = 1.0f / det, t[16];
    t[0] = (m[5] * c5 - m[6] * c4 + m[7] * c3) * k;
    t[1] = (-m[1] * c5 + m[2] * c4 - m[3] * c3) * k;
    t[2] = (m[13] * s5 - m[14] * s4 + m[15] * s3) * k;
    t[3] = (-m[9] * s5 + m[10] * s4 - m[11] * s3) * k;
    t[4] = (-m[4] * c5 + m[6] * c2 - m[7] * c1) * k;
    t[5] = (m[0] * c5 - m[2] * c2 + m[3] * c1) * k;
    t[6] = (-m[12] * s5 + m[14] * s2 - m[15] * s1) * k;
    t[7] = (m[8] * s5 - m[10] * s2 + m[11] * s1) * k;
    t[8] = (m[4] * c4 - m[5] * c2 + m[7] * c0) * k;
    t[9] = (-m[0] * c4 + m[1] * c2 - m[3] * c0) * k;
    t[10] = (m[12] * s4 - m[13] * s2 + m[15] * s0) * k;
    t[11] = (-m[8] * s4 + m[9] * s2 - m[11] * s0) * k;
    t[12] = (-m[4] * c3 + m[5] * c1 - m[6] * c0) * k;
    t[13] = (m[0] * c3 - m[1] * c1 + m[2] * c0) * k;
    t[14] = (-m[12] * s3 + m[13] * s1 - m[14] * s0) * k;
    t[15] = (m[8] * s3 - m[9] * s1 + m[10] * s0) * k;
    memcpy(dst, t, sizeof t);
    return true;
}

/* ---- rasterizer -------------------------------------------------------------------------------- */
typedef struct {
    float x, y, z, w;           /* clip space */
    float u[2], v[2];           /* texture coordinates */
    float c[4], c2[4];          /* r, g, b, a 0..255; c2 = back side (two-sided lighting) */
    float fog;                  /* 0 = fog colour, 1 = none */
    float sx, sy, sz, iw;       /* window */
    uint8_t rej, clip;          /* outside which frustum planes; which planes it has to be clipped against */
    bool projected, complete;   /* most vertices belong to invisible triangles only: the rest is computed when needed */
} Vtx;

struct Shade;
struct Tri;
typedef void (*SpanFn)(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float iw, const float *a, uint32_t z);

/* What all triangles of a draw call have in common. */
struct Shade {
    SpanFn span, late;                          /* late: for drawing a background after what covers it, or NULL */
    bool solid;                                 /* opaque, tested against and written to the depth buffer */
    int nAttr;                                  /* perspective-correct attributes: u0, v0 [, u1, v1] */
    bool persp, color, fog;                     /* interpolated colour / fog */
    Texture tex[2]; int nTex;
    bool zTest, zWrite, cWrite;
    uint8_t blend, alphaThr;
    uint32_t constColor, fogColor;
    bool needLut;
    uint32_t lut[256];                          /* TEX_PAL8 + the constant colour -> pix565 in the low half; bit 31 = alpha test fails */
};

/* A triangle, set up: planes of everything that is interpolated. */
struct Tri {
    const Shade *shade;
    int16_t y0, y1, y2;                         /* scanlines: [y0, y1) upper part, [y1, y2) lower part */
    bool midLeft;                               /* the middle vertex is on the left */
    bool affine;
    int32_t xl, dxl, xs0, dxs0, xs1, dxs1;      /* long edge; short edges (16.16, at the first scanline's centre) */
    float iw, dwx, dwy;                         /* 1/w at pixel centre (0, 0), gradients */
    float a[4], dax[4], day[4];                 /* u/w, v/w in texels (or u, v if affine) */
    float z, dzx, dzy;                          /* 16.16 */
    float c[5], dcx[5], dcy[5];                 /* r, g, b, a, fog (0..255), over w like a[]; only if the shade needs them */
};

static inline int32_t fix(float v) { return (int32_t)v; }
static inline int ifloor(float v) { int i = (int)v; return i - ((float)i > v); }

/* 1/n for the last piece of a span */
static float s_recip[33];

/* Textures are stored in blocks of 128 bytes, the size of a cache line of the external RAM's cache: 16 x 8 texels
 * of one byte, 8 x 8 of two, 8 x 4 of four. (Small ones are not: Texture.tiled.) */
static inline int blockW(int fmt) { return fmt == TEX_PAL8 ? 4 : 3; }
static inline int blockH(int fmt) { return fmt == TEX_8888 || fmt == TEX_565A ? 2 : 3; }

static inline uint32_t texelIndex(const Texture &t, uint32_t x, uint32_t y)
{
    if (!t.tiled) return y << t.ws | x;
    uint32_t bw = (uint32_t)blockW(t.fmt), bh = (uint32_t)blockH(t.fmt);
    return (y >> bh) << (t.ws + bh) | (x >> bw) << (bw + bh) | (y & ((1u << bh) - 1)) << bw | (x & ((1u << bw) - 1));
}

void tile(const Texture &t, const void *src, void *dst)
{
    uint32_t w = 1u << t.ws, h = 1u << t.hs;
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) {
        uint32_t i = y << t.ws | x, o = texelIndex(t, x, y);
        switch (t.fmt) {
            case TEX_PAL8: ((uint8_t *)dst)[o] = ((const uint8_t *)src)[i]; break;
            case TEX_8888: case TEX_565A: ((uint32_t *)dst)[o] = ((const uint32_t *)src)[i]; break;
            default: ((uint16_t *)dst)[o] = ((const uint16_t *)src)[i]; break;
        }
    }
}

/* Stepping through a texture in block order without taking the coordinates apart for every texel: the bits of the
 * 16.16 coordinates are spread so that they lie where the index wants them, with gaps between the part inside a
 * block and the block number. Filled with ones, a gap passes the carry on. Coordinates wrap around by themselves. */
struct Walk {
    uint32_t um, vm, vs;            /* index = (u >> 16 & um) | (v >> vs & vm) */
    uint32_t ugap, vgap;
    uint32_t ulow, ush, vlow, vsh;
    explicit Walk(const Texture &t)
    {
        uint32_t ws = t.ws, hs = t.hs;
        if (t.tiled) {
            uint32_t bw = (uint32_t)blockW(t.fmt), bh = (uint32_t)blockH(t.fmt);
            um = ((1u << bw) - 1) | (((1u << ws) - (1u << bw)) << bh);
            vm = ((1u << bh) - 1) << bw | ((1u << (hs - bh)) - 1) << (ws + bh);
            vs = 16 - bw;
            ulow = (1u << (16 + bw)) - 1; ush = bh; ugap = ((1u << bh) - 1) << (16 + bw);
            vlow = (1u << (16 + bh)) - 1; vsh = ws - bw; vgap = ((1u << vsh) - 1) << (16 + bh);
        }
        else {
            um = (1u << ws) - 1; vm = ((1u << hs) - 1) << ws; vs = 16 - ws;
            ulow = vlow = 0xFFFFFFFFu; ush = vsh = 0; ugap = vgap = 0;
        }
    }
    uint32_t su(int32_t x) const { return ((uint32_t)x & ulow) | ((uint32_t)x & ~ulow) << ush; }
    uint32_t sv(int32_t x) const { return ((uint32_t)x & vlow) | ((uint32_t)x & ~vlow) << vsh; }
};
/* Is the texture small enough for that (the spread coordinates have 32 bits)? */
static bool walkable(const Texture &t)
{
    if (t.ws > 10 || t.hs > 10) return false;
    return !t.tiled || t.ws + t.hs <= 16 + blockW(t.fmt);
}

/* A texel as a pix565 halfword; false = transparent (alpha test). */
template<int FMT> static inline bool texel(const Shade &s, const void *px, uint32_t ti, uint32_t *out)
{
    if (FMT == TEX_PAL8) {
        uint32_t e = s.lut[((const uint8_t *)px)[ti]];
        *out = e;
        return (int32_t)e >= 0;
    }
    if (FMT == TEX_565 || FMT == TEX_565K) {
        uint32_t c = ((const uint16_t *)px)[ti];
        *out = c;
        return FMT == TEX_565 || c != s.tex[0].key;
    }
    uint32_t e = ((const uint32_t *)px)[ti];
    *out = FMT == TEX_565A ? e : pix_mem(e);
    return (e >> 24) >= s.alphaThr;
}

/* The most common case: one texture that replaces the colour (or is modulated by a constant one, through the
 * table), no blending, no fog. */
template<int FMT, bool ZT, bool ZW, bool AT>
M3G_HOT static void spanTex(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float iw, const float *at, uint32_t z)
{
    const void *px = s.tex[0].px;
    const Walk k(s.tex[0]);
    const uint32_t um = k.um, vm = k.vm, vs = k.vs, ugap = k.ugap, vgap = k.vgap;
    const uint32_t dz = (z >= 0xFFFF0000u) ? 0 : (uint32_t)fix(t.dzx);     /* (a late span) */
    float a0 = at[0], a1 = at[1];
    int32_t u, v;
    float w = t.affine ? 65536.0f : 65536.0f / iw;
    u = fix(a0 * w); v = fix(a1 * w);
    const float dw16 = t.dwx * 16, da16 = t.dax[0] * 16, db16 = t.dax[1] * 16;
    while (n > 0) {
        int m = n > 16 ? 16 : n, du, dv;
        int32_t u1 = u, v1 = v;
        if (t.affine) { du = fix(t.dax[0] * 65536.0f); dv = fix(t.dax[1] * 65536.0f); u1 = u + du * 16; v1 = v + dv * 16; }
        else if (n > 16) {
            iw += dw16; a0 += da16; a1 += db16;
            w = 65536.0f / iw;
            u1 = fix(a0 * w); v1 = fix(a1 * w);
            du = (u1 - u) >> 4; dv = (v1 - v) >> 4;
        }
        else if (m > 1) {                                           /* up to the last pixel, not beyond */
            float l = (float)(m - 1), r = s_recip[m - 1];
            w = 65536.0f / (iw + t.dwx * l);
            u1 = fix((a0 + t.dax[0] * l) * w); v1 = fix((a1 + t.dax[1] * l) * w);
            du = fix((float)(u1 - u) * r); dv = fix((float)(v1 - v) * r);
        }
        else du = dv = 0;
        n -= m;
        uint32_t uu = k.su(u), vv = k.sv(v), dus = k.su(du), dvs = k.sv(dv);
        do {
            if (!ZT || (z >> 16) <= *zp) {
                uint32_t c;
                bool pass = texel<FMT>(s, px, ((vv >> vs) & vm) | ((uu >> 16) & um), &c);
                if (!AT || pass) {
                    *cp = (uint16_t)c;
                    if (ZW) *zp = (uint16_t)(z >> 16);
                }
            }
            cp++; zp++;
            z += dz;
            uu = (uu | ugap) + dus; vv = (vv | vgap) + dvs;
        } while (--m);
        u = u1; v = v1;
    }
}

/* No texture, one colour. */
template<bool ZT, bool ZW>
M3G_HOT static void spanFlat(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float, const float *, uint32_t z)
{
    const uint32_t dz = (z >= 0xFFFF0000u) ? 0 : (uint32_t)fix(t.dzx);
    const uint16_t c = (uint16_t)s.lut[0];
    if (!ZT && !ZW) { while (n--) *cp++ = c; return; }
    do {
        if (!ZT || (z >> 16) <= *zp) { *cp = c; if (ZW) *zp = (uint16_t)(z >> 16); }
        cp++; zp++; z += dz;
    } while (--n);
}

/* bg + (fg - bg) * a / 32 for two colours in pix_val() form */
static inline uint32_t mix(uint32_t bg, uint32_t fg, uint32_t a)
{
    bg = (bg | bg << 16) & 0x07E0F81F;
    fg = (fg | fg << 16) & 0x07E0F81F;
    bg = (bg + (((fg - bg) * a + 0x02008010) >> 5)) & 0x07E0F81F;
    return (bg | bg >> 16) & 0xFFFF;
}

/* A translucent texture over what is there (TEX_PAL8, TEX_565A: 565 colour and 5-bit alpha in one word). */
template<int FMT, bool ZT, bool ZW>
static void spanBlend(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float iw, const float *at, uint32_t z)
{
    const void *px = s.tex[0].px;
    const Walk k(s.tex[0]);
    const uint32_t um = k.um, vm = k.vm, vs = k.vs, ugap = k.ugap, vgap = k.vgap;
    const uint32_t dz = (uint32_t)fix(t.dzx);
    float a0 = at[0], a1 = at[1], w = t.affine ? 65536.0f : 65536.0f / iw;
    int32_t u = fix(a0 * w), v = fix(a1 * w);
    while (n > 0) {
        int m = n > 16 ? 16 : n, far = n > 16 ? 16 : m - 1;
        int32_t u1 = u, v1 = v, du = 0, dv = 0;
        if (far > 0) {
            float l = (float)far, r = s_recip[far], w1 = t.affine ? 65536.0f : 65536.0f / (iw + t.dwx * l);
            u1 = fix((a0 + t.dax[0] * l) * w1); v1 = fix((a1 + t.dax[1] * l) * w1);
            du = fix((float)(u1 - u) * r); dv = fix((float)(v1 - v) * r);
        }
        n -= m;
        iw += t.dwx * 16; a0 += t.dax[0] * 16; a1 += t.dax[1] * 16;
        uint32_t uu = k.su(u), vv = k.sv(v), dus = k.su(du), dvs = k.sv(dv);
        do {
            if (!ZT || (z >> 16) <= *zp) {
                uint32_t e;
                if (texel<FMT>(s, px, ((vv >> vs) & vm) | ((uu >> 16) & um), &e)) {
                    uint32_t av = (e >> 16) & 63;
                    if (av == 32) *cp = (uint16_t)e;
                    else if (av) *cp = pix_from_val(mix(pix_val(*cp), pix_val((uint16_t)e), av));
                    if (ZW) *zp = (uint16_t)(z >> 16);
                }
            }
            cp++; zp++;
            z += dz;
            uu = (uu | ugap) + dus; vv = (vv | vgap) + dvs;
        } while (--m);
        u = u1; v = v1;
    }
}

/* Vertex colours and / or a texture, with alpha test, alpha blending and fog: what most 3D games draw with. Works
 * on 565 colours with 5-bit alpha; FMT = -1: no texture. */
template<int FMT, bool MOD, bool FOG>
static void spanGen(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float iw, const float *at, uint32_t z)
{
    const bool TEX = FMT >= 0, COL = !TEX || MOD;
    const Texture &tx = s.tex[0];
    const void *px = TEX ? tx.px : NULL;
    const Walk k(TEX ? tx : s.tex[0]);
    const bool clamp = TEX && (tx.clampS || tx.clampT), zt = s.zTest, zw = s.zWrite, blend = s.blend == BLEND_ALPHA;
    const uint32_t dz = (uint32_t)fix(t.dzx);
    const uint32_t fogC = FOG ? pix_val(pix_mem(s.fogColor)) : 0, cAlpha = s.constColor >> 24;
    const bool texAlpha = tx.cls == CLS_LA || tx.cls == CLS_RGBA;
    const int32_t wm = TEX ? (1 << tx.ws) - 1 : 0, hm = TEX ? (1 << tx.hs) - 1 : 0;
    /* interpolated: u, v | r, g, b, a | fog */
    float a[7], g[7];
    int32_t cur[7], next[7], step[7];
    const bool varying = s.color;
    const int from = TEX ? 0 : 2, to = FOG ? 7 : COL ? 6 : 2;
    for (int q = 0; q < 2; q++) { a[q] = TEX ? at[q] : 0; g[q] = TEX ? t.dax[q] : 0; }
    for (int q = 0; q < 5; q++) { a[2 + q] = at[4 + q]; g[2 + q] = t.dcx[q]; }
    float w = t.affine ? 65536.0f : 65536.0f / iw;
    auto value = [&](int q, float x, float w1) -> int32_t {
        if (q >= 2 && q < 6) {
            if (!varying) return (int32_t)(((s.constColor >> (q == 2 ? 16 : q == 3 ? 8 : q == 4 ? 0 : 24)) & 255) << 16);
            int32_t v = fix(x * w1);
            return v < 0 ? 0 : v > 0xFFFFFF ? 0xFFFFFF : v;
        }
        int32_t v = fix(x * w1);
        return q < 2 ? v : v < 0 ? 0 : v > 0xFFFFFF ? 0xFFFFFF : v;
    };
    for (int q = from; q < to; q++) { cur[q] = value(q, a[q], w); step[q] = 0; }
    while (n > 0) {
        int m = n > 16 ? 16 : n, far = n > 16 ? 16 : m - 1;
        if (far > 0) {
            float l = (float)far, r = s_recip[far];
            float w1 = t.affine ? 65536.0f : 65536.0f / (iw + t.dwx * l);
            for (int q = from; q < to; q++) {
                next[q] = value(q, a[q] + g[q] * l, w1);
                step[q] = far == 16 ? (int32_t)(((int64_t)next[q] - cur[q]) >> 4) : fix(((float)next[q] - (float)cur[q]) * r);
            }
        }
        uint32_t uu = 0, vv = 0, dus = 0, dvs = 0;
        if (TEX && !clamp) { uu = k.su(cur[0]); vv = k.sv(cur[1]); dus = k.su(step[0]); dvs = k.sv(step[1]); }
        int32_t cu = cur[0], cv = cur[1];
        uint32_t r = COL ? (uint32_t)cur[2] : 0, gr = COL ? (uint32_t)cur[3] : 0, b = COL ? (uint32_t)cur[4] : 0, al = COL ? (uint32_t)cur[5] : 0;
        uint32_t f = FOG ? (uint32_t)cur[6] : 0;
        for (int i = 0; i < m; i++) {
            if (!zt || (z >> 16) <= zp[i]) {
                uint32_t c = 0, av = 32;
                bool pass = true;
                if (TEX) {
                    uint32_t ti;
                    if (!clamp) ti = ((vv >> k.vs) & k.vm) | ((uu >> 16) & k.um);
                    else {
                        int32_t x = cu >> 16, y = cv >> 16;
                        x = tx.clampS ? (x < 0 ? 0 : x > wm ? wm : x) : (x & wm);
                        y = tx.clampT ? (y < 0 ? 0 : y > hm ? hm : y) : (y & hm);
                        ti = texelIndex(tx, (uint32_t)x, (uint32_t)y);
                    }
                    if (FMT == TEX_8888) {
                        uint32_t e = ((const uint32_t *)px)[ti], ea = texAlpha ? e >> 24 : 255;
                        if (COL) ea = (ea * ((al >> 16) + 1)) >> 8; else if (!texAlpha) ea = cAlpha;
                        pass = ea >= s.alphaThr;
                        av = (ea + 4) >> 3;
                        c = pix_val(pix_mem(e));
                    }
                    else {
                        pass = texel<FMT>(s, px, ti, &c);
                        if (FMT == TEX_PAL8 || FMT == TEX_565A) av = (c >> 16) & 63;
                        else if (!texAlpha) av = (cAlpha + 4) >> 3;
                        c = pix_val((uint16_t)c);
                        if (COL && blend) av = (av * ((al >> 16) + 1)) >> 8;
                    }
                }
                else { av = ((al >> 16) + 4) >> 3; pass = (al >> 16) >= s.alphaThr; }
                if (pass) {
                    if (TEX && COL) {
                        uint32_t R = r >> 16, G = gr >> 16, B = b >> 16;        /* 0..255 -> times (x + 1) / 256 */
                        c = (((c >> 11) * (R + 1) + 127) >> 8) << 11 | ((((c >> 5) & 63) * (G + 1) + 127) >> 8) << 5 | (((c & 31) * (B + 1) + 127) >> 8);
                    }
                    else if (COL) c = (r >> 19) << 11 | (gr >> 18) << 5 | b >> 19;
                    if (FOG) c = mix(fogC, c, (f >> 19) + (f >> 23));
                    if (blend && av < 32) c = mix(pix_val(cp[i]), c, av);
                    cp[i] = pix_from_val(c);
                    if (zw) zp[i] = (uint16_t)(z >> 16);
                }
            }
            z += dz;
            if (TEX) {
                if (!clamp) { uu = (uu | k.ugap) + dus; vv = (vv | k.vgap) + dvs; }
                else { cu += step[0]; cv += step[1]; }
            }
            if (COL) { r += (uint32_t)step[2]; gr += (uint32_t)step[3]; b += (uint32_t)step[4]; al += (uint32_t)step[5]; }
            if (FOG) f += (uint32_t)step[6];
        }
        n -= m; cp += m; zp += m;
        if (n > 0) {
            iw += t.dwx * 16;
            for (int q = from; q < to; q++) { a[q] += g[q] * 16; cur[q] = next[q]; }
        }
    }
}

static inline uint32_t mul8(uint32_t a, uint32_t b) { uint32_t t = a * b + 128; return (t + (t >> 8)) >> 8; }

static uint32_t fetch(const Texture &t, int32_t u, int32_t v)
{
    int32_t x = u >> 16, y = v >> 16, wm = (1 << t.ws) - 1, hm = (1 << t.hs) - 1;
    x = t.clampS ? (x < 0 ? 0 : x > wm ? wm : x) : (x & wm);
    y = t.clampT ? (y < 0 ? 0 : y > hm ? hm : y) : (y & hm);
    uint32_t i = texelIndex(t, (uint32_t)x, (uint32_t)y);
    switch (t.fmt) {
        case TEX_565A: { uint32_t e = ((const uint32_t *)t.px)[i]; return pix_rgb((uint16_t)e) | (e & 0xFF000000u); }
        case TEX_565K: { uint16_t p = ((const uint16_t *)t.px)[i]; return p == t.key ? 0 : pix_rgb(p) | 0xFF000000u; }
        case TEX_PAL8: { uint32_t p = ((const uint8_t *)t.px)[i]; return p < (uint32_t)t.palSize ? t.pal[p] : 0xFF000000u; }
        case TEX_565: return pix_rgb(((const uint16_t *)t.px)[i]) | 0xFF000000u;
        default: return ((const uint32_t *)t.px)[i];
    }
}

/* OpenGL ES style texture functions: fragment colour f, texel t (both ARGB). */
static uint32_t combine(const Texture &tx, uint32_t f, uint32_t t)
{
    uint32_t fa = f >> 24, fr = (f >> 16) & 255, fg = (f >> 8) & 255, fb = f & 255;
    uint32_t ta = t >> 24, tr = (t >> 16) & 255, tg = (t >> 8) & 255, tb = t & 255;
    bool hasA = tx.cls == CLS_A || tx.cls == CLS_LA || tx.cls == CLS_RGBA, hasC = tx.cls != CLS_A;
    if (!hasA) ta = 255;
    switch (tx.func) {
        case FUNC_REPLACE:
            return (hasA ? ta : fa) << 24 | (hasC ? (t & 0xFFFFFF) : (f & 0xFFFFFF));
        case FUNC_DECAL:
            if (tx.cls == CLS_RGBA) {
                fr = mul8(fr, 255 - ta) + mul8(tr, ta); fg = mul8(fg, 255 - ta) + mul8(tg, ta); fb = mul8(fb, 255 - ta) + mul8(tb, ta);
            }
            else if (hasC) { fr = tr; fg = tg; fb = tb; }
            break;
        case FUNC_BLEND:
            if (hasC) {
                uint32_t cr = (tx.color >> 16) & 255, cg = (tx.color >> 8) & 255, cb = tx.color & 255;
                fr = mul8(fr, 255 - tr) + mul8(cr, tr); fg = mul8(fg, 255 - tg) + mul8(cg, tg); fb = mul8(fb, 255 - tb) + mul8(cb, tb);
            }
            fa = mul8(fa, ta);
            break;
        case FUNC_ADD:
            if (hasC) { fr += tr; fg += tg; fb += tb; if (fr > 255) fr = 255; if (fg > 255) fg = 255; if (fb > 255) fb = 255; }
            fa = mul8(fa, ta);
            break;
        default:
            if (hasC) { fr = mul8(fr, tr); fg = mul8(fg, tg); fb = mul8(fb, tb); }
            fa = mul8(fa, ta);
            break;
    }
    return fa << 24 | fr << 16 | fg << 8 | fb;
}

static uint16_t blendPixel(uint8_t mode, uint16_t dst, uint32_t c)
{
    uint32_t a = c >> 24;
    if (mode == BLEND_REPLACE || (mode == BLEND_ALPHA && a == 255)) return pix_mem(c);
    uint32_t d = pix_rgb(dst), dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
    uint32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    switch (mode) {
        case BLEND_ALPHA: r = mul8(r, a) + mul8(dr, 255 - a); g = mul8(g, a) + mul8(dg, 255 - a); b = mul8(b, a) + mul8(db, 255 - a); break;
        case BLEND_ADD: r = mul8(r, a) + dr; g = mul8(g, a) + dg; b = mul8(b, a) + db; break;
        case BLEND_MODULATE: r = mul8(r, dr); g = mul8(g, dg); b = mul8(b, db); break;
        default: r = 2 * r * dr / 255; g = 2 * g * dg / 255; b = 2 * b * db / 255; break;
    }
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return pix_mem(r << 16 | g << 8 | b);
}

/* Everything else: pieces of up to 16 pixels, exact at both ends, linear in between. */
static void spanAny(const Tri &t, const Shade &s, uint16_t *cp, uint16_t *zp, int n, float iw, const float *at, uint32_t z)
{
    const uint32_t dz = (uint32_t)fix(t.dzx);
    const int nt = 2 * s.nTex, from = (s.color || s.fog) ? 9 : nt;      /* at[]: texture coordinates, colours at 4 */
    float a[9], g[9];
    int32_t cur[9] = {}, step[9] = {};
    for (int k = 0; k < from; k++) { a[k] = at[k]; g[k] = k < 4 ? t.dax[k] : t.dcx[k - 4]; }
    float w = t.affine ? 65536.0f : 65536.0f / iw;
    for (int k = 0; k < from; k++) if (k < nt || k >= 4) cur[k] = fix(a[k] * w);
    while (n > 0) {
        int k = n > 16 ? 16 : n;
        int32_t next[9] = {};
        int far = n > 16 ? 16 : k - 1;                                  /* not beyond the last pixel */
        if (far > 0) {
            float m = (float)far, r = s_recip[far];
            float w1 = t.affine ? 65536.0f : 65536.0f / (iw + t.dwx * m);
            for (int q = 0; q < from; q++) if (q < nt || q >= 4) {
                next[q] = fix((a[q] + g[q] * m) * w1);
                step[q] = fix((float)next[q] * r - (float)cur[q] * r);
            }
        }
        int32_t x[9];
        for (int q = 0; q < from; q++) x[q] = cur[q];
        for (int i = 0; i < k; i++, z += dz) {
            if (!s.zTest || (z >> 16) <= zp[i]) {
                uint32_t col = s.constColor;
                if (s.color) {
                    int32_t v4[4];
                    for (int q = 0; q < 4; q++) { v4[q] = (x[4 + q] + 0x8000) >> 16; if (v4[q] < 0) v4[q] = 0; else if (v4[q] > 255) v4[q] = 255; }
                    col = (uint32_t)v4[3] << 24 | (uint32_t)v4[0] << 16 | (uint32_t)v4[1] << 8 | (uint32_t)v4[2];
                }
                for (int q = 0; q < s.nTex; q++) col = combine(s.tex[q], col, fetch(s.tex[q], x[2 * q], x[2 * q + 1]));
                if ((col >> 24) >= s.alphaThr) {
                    if (s.fog) {
                        int32_t f = (x[8] + 0x8000) >> 16;
                        f = f < 0 ? 0 : f > 255 ? 255 : f;
                        uint32_t h = 255 - (uint32_t)f, fc = s.fogColor;
                        col = (col & 0xFF000000u) | (mul8((col >> 16) & 255, (uint32_t)f) + mul8((fc >> 16) & 255, h)) << 16 |
                              (mul8((col >> 8) & 255, (uint32_t)f) + mul8((fc >> 8) & 255, h)) << 8 | (mul8(col & 255, (uint32_t)f) + mul8(fc & 255, h));
                    }
                    if (s.cWrite) cp[i] = blendPixel(s.blend, cp[i], col);
                    if (s.zWrite) zp[i] = (uint16_t)(z >> 16);
                }
            }
            for (int q = 0; q < from; q++) x[q] = (int32_t)((uint32_t)x[q] + (uint32_t)step[q]);
        }
        n -= k; cp += k; zp += k;
        if (n > 0) {
            iw += t.dwx * 16;
            for (int q = 0; q < from; q++) { a[q] += g[q] * 16; cur[q] = next[q]; }
        }
    }
}

/* Scanlines [from, to) of a triangle that has been set up. */
struct Core { uint16_t *tile; uint32_t tileSize; uint32_t spans, pixels, slow; };
static Core s_core[2];

M3G_HOT static void raster(Core &core, const Tri &t, const Shade &s, int from, int to, SpanFn span)
{
    int ya = t.y0 < from ? from : t.y0, yb = t.y2 > to ? to : t.y2;
    for (int part = 0; part < 2; part++) {
        int y = part ? t.y1 : t.y0, end = part ? t.y2 : t.y1;
        if (y < ya) y = ya;
        if (end > yb) end = yb;
        if (y >= end) continue;
        /* (unsigned: the step beyond the last line may wrap around) */
        uint32_t dxl = (uint32_t)t.dxl, dxs = (uint32_t)(part ? t.dxs1 : t.dxs0);
        uint32_t xl = (uint32_t)t.xl + dxl * (uint32_t)(y - t.y0);
        uint32_t xs = part ? (uint32_t)t.xs1 + dxs * (uint32_t)(y - t.y1) : (uint32_t)t.xs0 + dxs * (uint32_t)(y - t.y0);
        uint32_t xa = t.midLeft ? xs : xl, da = t.midLeft ? dxs : dxl;
        uint32_t xb = t.midLeft ? xl : xs, db = t.midLeft ? dxl : dxs;
        for (; y < end; y++, xa += da, xb += db) {
            int x0 = (int32_t)(xa + 0x7FFF) >> 16, x1 = (int32_t)(xb + 0x7FFF) >> 16;     /* first pixel whose centre is not left of the edge */
            if (x0 < s_cx0) x0 = s_cx0;
            if (x1 > s_cx1) x1 = s_cx1;
            if (x0 >= x1) continue;
            float fx = (float)x0, fy = (float)y;
            float at[9];
            float iw = t.iw + t.dwx * fx + t.dwy * fy;
            for (int k = 0; k < s.nAttr; k++) at[k] = t.a[k] + t.dax[k] * fx + t.day[k] * fy;
            if (s.color || s.fog) for (int k = 0; k < 5; k++) at[4 + k] = t.c[k] + t.dcx[k] * fx + t.dcy[k] * fy;
            if (span != s.span) {                   /* late: only where the depth is still 65535 */
                core.spans++;
                core.pixels += (uint32_t)(x1 - x0);
                span(t, s, s_color + y * s_w + x0, core.tile + (y - from) * s_w + x0, x1 - x0, iw, at, 0xFFFF0000u);
                continue;
            }
            float z = t.z + t.dzx * fx + t.dzy * fy;
            /* (the plane's rounding error must not wrap around at the ends of the span) */
            float ze = z + t.dzx * (float)(x1 - x0 - 1);
            uint32_t zi = (z < 0 || ze < 0) ? 0 : (uint32_t)z;
            if (z < 0 || ze < 0 || z > 4294900000.0f || ze > 4294900000.0f) zi = (z < 65536) ? (t.dzx < 0 ? (uint32_t)(-t.dzx * (float)(x1 - x0)) : 0)
                                                                                           : (z > 4294900000.0f ? 4294900000u : (uint32_t)z);
            core.spans++;
            core.pixels += (uint32_t)(x1 - x0);
            if (span == spanAny) core.slow += (uint32_t)(x1 - x0);
            span(t, s, s_color + y * s_w + x0, core.tile + (y - from) * s_w + x0, x1 - x0, iw, at, zi);
        }
    }
}

static uint32_t argb(const float *c)
{
    uint32_t v[4];
    for (int k = 0; k < 4; k++) v[k] = c[k] <= 0 ? 0 : c[k] >= 255 ? 255 : (uint32_t)(c[k] + 0.5f);
    return v[3] << 24 | v[0] << 16 | v[1] << 8 | v[2];
}

/* Window coordinates are snapped to 1/16 pixel: triangles that share an edge then share it exactly. */
static int setup(const Shade &s, const Draw &d, const Vtx *a, const Vtx *b, const Vtx *c, bool back, Tri *t)
{
    const Vtx *p[3] = { a, b, c };
    int X[3], Y[3];
    for (int k = 0; k < 3; k++) { X[k] = ifloor(p[k]->sx * 16 + 0.5f); Y[k] = ifloor(p[k]->sy * 16 + 0.5f); }
    int64_t area = (int64_t)(X[1] - X[0]) * (Y[2] - Y[0]) - (int64_t)(X[2] - X[0]) * (Y[1] - Y[0]);
    if (area == 0) return 0;
    int i0 = 0, i1 = 1, i2 = 2, q;
#define SWAP(m, n) (q = m, m = n, n = q)
    if (Y[i0] > Y[i1]) SWAP(i0, i1);
    if (Y[i1] > Y[i2]) SWAP(i1, i2);
    if (Y[i0] > Y[i1]) SWAP(i0, i1);
#undef SWAP
    /* scanline y has its centre at 16 y + 8: the first one not above a vertex */
    t->y0 = (int16_t)((Y[i0] + 7) >> 4); t->y1 = (int16_t)((Y[i1] + 7) >> 4); t->y2 = (int16_t)((Y[i2] + 7) >> 4);
    if (t->y0 >= t->y2) return 0;
    if (t->y2 <= s_cy0 || t->y0 >= s_cy1) return 0;
    {
        int lo = X[0] < X[1] ? X[0] : X[1], hi = X[0] > X[1] ? X[0] : X[1];
        if (X[2] < lo) lo = X[2];
        if (X[2] > hi) hi = X[2];
        if (((lo + 7) >> 4) >= s_cx1 || ((hi + 7) >> 4) <= s_cx0 || ((lo + 7) >> 4) == ((hi + 7) >> 4)) return 0;
    }
    auto edge = [&](int m, int n, int y, int32_t *x, int32_t *dx) {
        int dy = Y[n] - Y[m];
        if (dy == 0) { *x = X[m] * 4096; *dx = 0; return; }
        int64_t k = (int64_t)(X[n] - X[m]) * 65536 / dy;            /* per pixel line, 16.16 */
        *dx = (int32_t)k;
        *x = X[m] * 4096 + (int32_t)((k * (16 * y + 8 - Y[m])) >> 4);
    };
    edge(i0, i2, t->y0, &t->xl, &t->dxl);
    edge(i0, i1, t->y0, &t->xs0, &t->dxs0);
    edge(i1, i2, t->y1, &t->xs1, &t->dxs1);
    int64_t side = (int64_t)(X[i1] - X[i0]) * (Y[i2] - Y[i0]) - (int64_t)(X[i2] - X[i0]) * (Y[i1] - Y[i0]);
    t->midLeft = side < 0;

    /* planes through the three vertices, in pixels */
    float x0 = X[0] / 16.0f, y0 = Y[0] / 16.0f;
    float e1x = (X[1] - X[0]) / 16.0f, e1y = (Y[1] - Y[0]) / 16.0f, e2x = (X[2] - X[0]) / 16.0f, e2y = (Y[2] - Y[0]) / 16.0f;
    float inv = 256.0f / (float)area;
    float ox = 0.5f - x0, oy = 0.5f - y0;                           /* pixel centre (0, 0) relative to vertex 0 */
    auto plane = [&](float v0, float v1, float v2, float *v, float *dx, float *dy) {
        float d1 = v1 - v0, d2 = v2 - v0;
        *dx = (d1 * e2y - d2 * e1y) * inv;
        *dy = (d2 * e1x - d1 * e2x) * inv;
        *v = v0 + *dx * ox + *dy * oy;
    };
    const float Z = 65534.0f * 65536.0f;                            /* (65535 = nothing has been drawn there, see drawBands) */
    plane(a->sz * Z, b->sz * Z, c->sz * Z, &t->z, &t->dzx, &t->dzy);
    if (d.depthFactor != 0 || d.depthUnits != 0) {
        float mx = fabsf(t->dzx) > fabsf(t->dzy) ? fabsf(t->dzx) : fabsf(t->dzy);
        t->z += d.depthFactor * mx + d.depthUnits * 65536.0f;
    }
    t->affine = true;
    float w[3] = { 1, 1, 1 };
    if (s.nAttr || s.color || s.fog) {
        float lo = a->iw < b->iw ? a->iw : b->iw, hi = a->iw > b->iw ? a->iw : b->iw;
        if (c->iw < lo) lo = c->iw;
        if (c->iw > hi) hi = c->iw;
        t->affine = hi - lo < lo * 0.002f;
        if (t->affine) { t->iw = 1; t->dwx = t->dwy = 0; }
        else { w[0] = a->iw; w[1] = b->iw; w[2] = c->iw; plane(w[0], w[1], w[2], &t->iw, &t->dwx, &t->dwy); }
        for (int k = 0; k < s.nTex; k++) {
            const Texture &tx = s.tex[k];
            float su = (float)(1 << tx.ws), sv = (float)(1 << tx.hs);
            /* repeating textures: move the coordinates near 0, 16.16 must not overflow */
            float bu = tx.clampS ? 0 : (float)ifloor(a->u[k]), bv = tx.clampT ? 0 : (float)ifloor(a->v[k]);
            plane((a->u[k] - bu) * su * w[0], (b->u[k] - bu) * su * w[1], (c->u[k] - bu) * su * w[2], &t->a[2 * k], &t->dax[2 * k], &t->day[2 * k]);
            plane((a->v[k] - bv) * sv * w[0], (b->v[k] - bv) * sv * w[1], (c->v[k] - bv) * sv * w[2], &t->a[2 * k + 1], &t->dax[2 * k + 1], &t->day[2 * k + 1]);
        }
    }
    else { t->iw = 1; t->dwx = t->dwy = 0; }
    if (s.color || s.fog) {
        const float *ca = back ? a->c2 : a->c, *cb = back ? b->c2 : b->c, *cc = back ? c->c2 : c->c;
        if (d.flat) ca = cb = cc;
        if (!s.color) memset(t->c, 0, sizeof t->c), memset(t->dcx, 0, sizeof t->dcx), memset(t->dcy, 0, sizeof t->dcy);
        else for (int k = 0; k < 4; k++) plane(ca[k] * w[0], cb[k] * w[1], cc[k] * w[2], &t->c[k], &t->dcx[k], &t->dcy[k]);
        plane(a->fog * 255 * w[0], b->fog * 255 * w[1], c->fog * 255 * w[2], &t->c[4], &t->dcx[4], &t->dcy[4]);
    }
    return 1;
}

static void pickSpan(Shade &s)
{
    static const SpanFn TEX[5][8] = {
#define ROW(F) { spanTex<F, false, false, false>, spanTex<F, true, false, false>, spanTex<F, false, true, false>, spanTex<F, true, true, false>, \
                 spanTex<F, false, false, true>, spanTex<F, true, false, true>, spanTex<F, false, true, true>, spanTex<F, true, true, true> }
        ROW(TEX_PAL8), ROW(TEX_565), ROW(TEX_8888), ROW(TEX_565K), ROW(TEX_565A)
#undef ROW
    };
    static const SpanFn BLEND[2][4] = {
#define ROW(F) { spanBlend<F, false, false>, spanBlend<F, true, false>, spanBlend<F, false, true>, spanBlend<F, true, true> }
        ROW(TEX_PAL8), ROW(TEX_565A)
#undef ROW
    };
    static const SpanFn FLAT[4] = { spanFlat<false, false>, spanFlat<true, false>, spanFlat<false, true>, spanFlat<true, true> };
    static const SpanFn GEN[6][2][2] = {                            /* [format + 1][colours][fog] */
#define ROW(F) { { spanGen<F, false, false>, spanGen<F, false, true> }, { spanGen<F, true, false>, spanGen<F, true, true> } }
        ROW(-1), ROW(TEX_PAL8), ROW(TEX_565), ROW(TEX_8888), ROW(TEX_565K), ROW(TEX_565A)
#undef ROW
    };
    int zi = (s.zTest ? 1 : 0) | (s.zWrite ? 2 : 0);
    const uint32_t cc = s.constColor;
    s.span = spanAny;
    s.late = NULL;
    if (!s.cWrite) return;
    if (s.blend != BLEND_REPLACE && s.blend != BLEND_ALPHA) return;
    if (s.nTex == 0) {
        bool solid = s.blend == BLEND_REPLACE || (!s.color && (cc >> 24) == 255);
        if (solid) s.blend = BLEND_REPLACE;
        if (!s.color && !s.fog && solid && (cc >> 24) >= s.alphaThr) { s.span = FLAT[zi]; if (zi == 0) s.late = FLAT[1]; }
        else s.span = GEN[0][1][s.fog];
        return;
    }
    Texture &t = s.tex[0];
    if (s.nTex != 1 || t.cls == CLS_A || !walkable(t)) return;
    if (t.func != FUNC_REPLACE && t.func != FUNC_MODULATE && !(t.func == FUNC_DECAL && t.cls == CLS_RGB)) return;
    const bool texAlpha = t.cls == CLS_LA || t.cls == CLS_RGBA, mod = t.func == FUNC_MODULATE;
    /* a texture that is either transparent or opaque, and the alpha test drops the transparent texels */
    if (s.blend == BLEND_ALPHA && !s.color && texAlpha && t.binary && (s.alphaThr > 0 || !s.zWrite) && (!mod || (cc >> 24) == 255)) {
        s.blend = BLEND_REPLACE;
        if (s.alphaThr == 0) s.alphaThr = 1;
    }
    if (s.blend == BLEND_ALPHA && !texAlpha && !s.color && (cc >> 24) == 255) s.blend = BLEND_REPLACE;
    const bool tint = mod && (s.color || (t.fmt != TEX_PAL8 && cc != 0xFFFFFFFFu));
    if (t.fmt == TEX_565K && s.alphaThr == 0 && s.blend == BLEND_REPLACE) return;      /* (the colour of transparent texels shows) */
    if (t.fmt == TEX_565K && s.blend == BLEND_ALPHA && s.zWrite && s.alphaThr == 0) return;
    if (!texAlpha && (s.alphaThr > 0 || s.blend == BLEND_ALPHA) && s.color) return;    /* alpha from the vertices only */
    if (!texAlpha && !s.color && (cc >> 24) < s.alphaThr) return;
    s.needLut = t.fmt == TEX_PAL8;
    if (s.blend == BLEND_REPLACE && !tint && !s.fog && !t.clampS && !t.clampT) {
        bool at = t.fmt == TEX_565K || (s.alphaThr != 0 && texAlpha);
        s.span = TEX[t.fmt][zi | (at ? 4 : 0)];
        if (zi == 0 && !at) s.late = TEX[t.fmt][1];
        return;
    }
    if (s.blend == BLEND_ALPHA && !tint && !s.fog && !t.clampS && !t.clampT && (t.fmt == TEX_PAL8 || t.fmt == TEX_565A)) {
        s.span = BLEND[t.fmt == TEX_565A][zi];
        return;
    }
    if (s.alphaThr > 0 && s.color && mod && texAlpha && t.fmt != TEX_8888) return;     /* the test would need texel alpha * vertex alpha */
    s.span = GEN[t.fmt + 1][tint][s.fog];
}

static bool sameTex(const Texture &a, const Texture &b)
{
    return a.px == b.px && a.pal == b.pal && a.palSize == b.palSize && a.fmt == b.fmt && a.cls == b.cls && a.ws == b.ws && a.hs == b.hs &&
           a.tiled == b.tiled && a.binary == b.binary && a.key == b.key && a.clampS == b.clampS && a.clampT == b.clampT && a.func == b.func && a.color == b.color;
}

static bool buffers(void)
{
    if (s_list && s_pool && s_shades) return true;
    if (!s_list) s_list = (Entry *)heap_caps_malloc(sizeof(Entry) * MAX_TRIS, MALLOC_CAP_SPIRAM);
    if (!s_pool) s_pool = (uint8_t *)heap_caps_malloc(POOL_SIZE, MALLOC_CAP_SPIRAM);
    if (!s_shades) s_shades = (Shade *)heap_caps_malloc(sizeof(Shade) * MAX_SHADES, MALLOC_CAP_SPIRAM);
    return s_list && s_pool && s_shades;
}

static bool beginShade(const Draw &d, uint32_t constColor, bool color)
{
    if (s_recip[1] == 0) for (int k = 1; k <= 32; k++) s_recip[k] = 1.0f / (float)k;
    if (!buffers()) return false;
    static Shade n;
    n.nTex = d.nTex;
    for (int k = 0; k < d.nTex; k++) n.tex[k] = d.tex[k];
    n.nAttr = 2 * d.nTex;
    n.persp = d.persp;
    n.color = color;
    n.fog = d.fog != FOG_NONE;
    n.zTest = d.depthTest && s_depthOn; n.zWrite = d.depthWrite && s_depthOn;
    n.cWrite = d.colorWrite;
    n.blend = d.blend; n.alphaThr = d.alphaThr;
    n.constColor = constColor; n.fogColor = n.fog ? d.fogColor : 0;
    n.needLut = false;
    if (!n.cWrite && !n.zWrite) return false;
    pickSpan(n);
    if (!s_depthOn) n.late = NULL;
    n.solid = n.zTest && n.zWrite && n.cWrite && n.blend == BLEND_REPLACE;
    /* one that this frame had already? */
    for (int k = s_nShades - 1; k >= 0 && k >= s_nShades - 24; k--) {
        Shade &o = s_shades[k];
        if (o.span != n.span || o.nTex != n.nTex || o.color != n.color || o.fog != n.fog || o.zTest != n.zTest || o.zWrite != n.zWrite ||
            o.cWrite != n.cWrite || o.blend != n.blend || o.alphaThr != n.alphaThr || o.solid != n.solid || o.constColor != n.constColor || o.fogColor != n.fogColor) continue;
        bool same = true;
        for (int q = 0; q < n.nTex; q++) if (!sameTex(o.tex[q], n.tex[q])) same = false;
        if (same) { s_cur = &o; return true; }
    }
    if (s_nShades == MAX_SHADES) flush(false);
    Shade &o = s_shades[s_nShades++];
    memcpy((void *)&o, &n, offsetof(Shade, lut));
    if (n.needLut) {
        const Texture &t = o.tex[0];
        /* colours that vary are not in the table */
        uint32_t cc = n.color ? 0xFFFFFFFFu : constColor;
        for (int k = 0; k < 256; k++) {
            uint32_t c = combine(t, cc, k < t.palSize ? t.pal[k] : 0xFF000000u);
            o.lut[k] = pix_mem(c) | (((c >> 24) + 4) >> 3) << 16 | ((c >> 24) < n.alphaThr ? 0x80000000u : 0);
        }
    }
    else o.lut[0] = pix_mem(constColor);
    s_cur = &o;
    return true;
}

/* ---- drawing what was stored ------------------------------------------------------------------- */
static bool pending(void) { return s_nTris != 0; }

static int s_bandH, s_bands;
static bool s_last;
static std::atomic<int> s_nextBand;

/* Backgrounds (drawn first, without depth) would mostly be painted over: the entries [0, s_bgEnd) are such
 * triangles (and depth clears), the following ones up to s_solidEnd are solid. Those are drawn first, and then
 * the background where nothing is yet. */
static uint32_t s_bgEnd, s_solidEnd;

static void findBackground(void)
{
    uint32_t i = 0, tris = 0;
    for (; i < s_nTris; i++) {
        const Entry &e = s_list[i];
        if (e.at & MARK) continue;
        if (!((const Tri *)(s_pool + e.at))->shade->late) break;
        tris++;
    }
    s_bgEnd = i;
    if (tris == 0 || (s_depthOn && s_saved)) { s_bgEnd = s_solidEnd = 0; return; }
    for (; i < s_nTris; i++) if ((s_list[i].at & MARK) || !((const Tri *)(s_pool + s_list[i].at))->shade->solid) break;
    s_solidEnd = i;
}

static void drawEntries(Core &core, uint32_t from, uint32_t to, int y0, int y1, bool late)
{
    for (uint32_t i = from; i < to; i++) {
        const Entry &e = s_list[i];
        if (e.y0 >= y1 || e.y2 <= y0) continue;
        if (e.at & MARK) {
            if (late) continue;                 /* (nothing has been written before it) */
            int m0 = e.y0 > y0 ? e.y0 : y0, m1 = e.y2 < y1 ? e.y2 : y1, x0 = s_marks[e.at & ~MARK].x0, x1 = s_marks[e.at & ~MARK].x1;
            for (int y = m0; y < m1; y++) memset(core.tile + (y - y0) * s_w + x0, 0xFF, (size_t)(x1 - x0) * 2);
            continue;
        }
        const Tri &t = *(const Tri *)(s_pool + e.at);
        raster(core, t, *t.shade, y0, y1, late ? t.shade->late : t.shade->span);
    }
}

static void drawBands(int which)
{
    Core &core = s_core[which];
    for (;;) {
        int b = s_nextBand.fetch_add(1);
        if (b >= s_bands) break;
        int y0 = s_cy0 + b * s_bandH, y1 = y0 + s_bandH;
        if (y1 > s_cy1) y1 = s_cy1;
        const int n = (y1 - y0) * s_w;
        bool keep = s_depthOn && s_saved;
        if (keep) memcpy(core.tile, s_depthAll + y0 * s_w, (size_t)n * 2);
        else memset(core.tile, 0xFF, (size_t)n * 2);
        int cy0 = s_clear.y0 > y0 ? s_clear.y0 : y0, cy1 = s_clear.y1 < y1 ? s_clear.y1 : y1;
        for (int y = cy0; y < cy1; y++) {
            if (s_clear.color) fill16(s_color + y * s_w + s_clear.x0, s_clear.x1 - s_clear.x0, pix_mem(s_clear.rgb));
            if (s_clear.depth && keep) memset(core.tile + (y - y0) * s_w + s_clear.x0, 0xFF, (size_t)(s_clear.x1 - s_clear.x0) * 2);
        }
        if (s_bgEnd) {
            drawEntries(core, s_bgEnd, s_solidEnd, y0, y1, false);
            drawEntries(core, 0, s_bgEnd, y0, y1, true);
            drawEntries(core, s_solidEnd, s_nTris, y0, y1, false);
        }
        else drawEntries(core, 0, s_nTris, y0, y1, false);
        if (!s_last && s_depthOn && s_depthAll) memcpy(s_depthAll + y0 * s_w, core.tile, (size_t)n * 2);
    }
}

static void flush(bool last)
{
    if (s_color == NULL || (s_nTris == 0 && !s_clear.color && !s_clear.depth)) { s_nTris = s_poolAt = 0; s_nShades = s_nMarks = 0; return; }
    if (s_cx0 < s_cx1 && s_cy0 < s_cy1) {
        s_bandH = 8192 / s_w;
        if (s_bandH > 16) s_bandH = 16;
        if (s_bandH < 1) s_bandH = 1;
        s_bands = (s_cy1 - s_cy0 + s_bandH - 1) / s_bandH;
        s_last = last;
        if (!last && s_depthOn && s_depthAllSize < (uint32_t)(s_w * s_h)) {
            if (s_depthAll) heap_caps_free(s_depthAll);
            s_depthAll = (uint16_t *)heap_caps_malloc((size_t)(s_w * s_h) * 2, MALLOC_CAP_SPIRAM);
            s_depthAllSize = s_depthAll ? (uint32_t)(s_w * s_h) : 0;
        }
        bool two = parallel != NULL;
        for (int k = 0; k < (two ? 2 : 1); k++) {
            uint32_t need = (uint32_t)(s_w * s_bandH) * 2;
            if (s_core[k].tileSize < need) {
                if (s_core[k].tile) heap_caps_free(s_core[k].tile);
                s_core[k].tile = (uint16_t *)heap_caps_aligned_alloc(64, (need + 63) & ~63u, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                if (!s_core[k].tile) s_core[k].tile = (uint16_t *)heap_caps_aligned_alloc(64, (need + 63) & ~63u, MALLOC_CAP_SPIRAM);
                s_core[k].tileSize = s_core[k].tile ? need : 0;
                if (!s_core[k].tile) { if (k) two = false; else { s_nTris = s_poolAt = 0; s_nShades = s_nMarks = 0; return; } }
            }
            s_core[k].spans = s_core[k].pixels = s_core[k].slow = 0;
        }
        findBackground();
        s_nextBand = 0;
        if (two) parallel(drawBands); else drawBands(0);
        for (int k = 0; k < (two ? 2 : 1); k++) { stats.spans += s_core[k].spans; stats.pixels += s_core[k].pixels; stats.slow += s_core[k].slow; }
        if (!last) s_saved = s_depthAll != NULL;
    }
    s_clear.color = s_clear.depth = false;
    s_nTris = s_poolAt = 0;
    s_nShades = s_nMarks = 0;
}

void finish(void) { flush(true); s_saved = false; }
void sync(void) { flush(false); }

/* ---- vertices ---------------------------------------------------------------------------------- */
enum { P_NEAR = 1, P_FAR = 2, P_LEFT = 4, P_RIGHT = 8, P_TOP = 16, P_BOTTOM = 32 };
static float s_guard;                   /* triangles are clipped at |x|, |y| > guard * w only (the scanlines are clipped anyway) */

static inline void codes(Vtx *v)
{
    float w = v->w, g = w * s_guard;
    uint8_t r = 0, c = 0;
    if (v->z < -w) { r |= P_NEAR; c |= P_NEAR; }
    if (v->z > w) { r |= P_FAR; c |= P_FAR; }
    if (v->x < -w) { r |= P_LEFT; if (v->x < -g) c |= P_LEFT; }
    if (v->x > w) { r |= P_RIGHT; if (v->x > g) c |= P_RIGHT; }
    if (v->y < -w) { r |= P_BOTTOM; if (v->y < -g) c |= P_BOTTOM; }
    if (v->y > w) { r |= P_TOP; if (v->y > g) c |= P_TOP; }
    if (w <= 0) c |= P_NEAR;
    v->rej = r; v->clip = c;
}

static inline void project(Vtx *v)
{
    float iw = 1.0f / v->w;
    v->iw = iw;
    v->sx = s_vx + v->x * iw * s_vw;
    v->sy = s_vy - v->y * iw * s_vh;
    float z = v->z * iw * s_zScale + s_zBias;
    v->sz = z < 0 ? 0 : z > 1 ? 1 : z;
}

#define FAST_VERTS 160
static Vtx *s_verts;                    /* of the current draw call */
static Vtx *s_fast, *s_big;             /* most meshes are small: internal RAM */
static int s_cap;

static bool reserve(int n)
{
    if (n <= FAST_VERTS) {
        if (!s_fast) s_fast = (Vtx *)heap_caps_malloc(sizeof(Vtx) * FAST_VERTS, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (s_fast) { s_verts = s_fast; return true; }
    }
    if (n > s_cap) {
        if (s_big) heap_caps_free(s_big);
        s_cap = 0;
        n = (n + 127) & ~127;
        s_big = (Vtx *)heap_caps_malloc(sizeof(Vtx) * (size_t)n, MALLOC_CAP_SPIRAM);
        if (s_big) s_cap = n;
    }
    s_verts = s_big;
    return s_big != NULL;
}

static void light(const Draw &d, const float *pe, const float *n, const float *vc, float *out)
{
    float ar = ((d.ambient >> 16) & 255), ag = ((d.ambient >> 8) & 255), ab = (d.ambient & 255);
    float dr = ((d.diffuse >> 16) & 255), dg = ((d.diffuse >> 8) & 255), db = (d.diffuse & 255), da = (d.diffuse >> 24);
    if (d.track) { ar = dr = vc[0]; ag = dg = vc[1]; ab = db = vc[2]; da = vc[3]; }
    float r = (d.emissive >> 16) & 255, g = (d.emissive >> 8) & 255, b = d.emissive & 255;
    float sr = (d.specular >> 16) & 255, sg = (d.specular >> 8) & 255, sb = d.specular & 255;
    bool spec = (d.specular & 0xFFFFFF) != 0;
    for (int k = 0; k < d.nLights; k++) {
        const Light &l = d.lights[k];
        if (l.type == LIGHT_AMBIENT) { r += ar * l.r; g += ag * l.g; b += ab * l.b; continue; }
        float L[3] = { l.dir[0], l.dir[1], l.dir[2] }, f = 1;
        if (l.type != LIGHT_DIRECTIONAL) {
            for (int q = 0; q < 3; q++) L[q] = l.pos[q] - pe[q];
            float d2 = L[0] * L[0] + L[1] * L[1] + L[2] * L[2], dist = sqrtf(d2);
            if (dist > 0) { float i = 1 / dist; L[0] *= i; L[1] *= i; L[2] *= i; }
            float att = l.att[0] + l.att[1] * dist + l.att[2] * d2;
            f = att > 0 ? 1 / att : 1;
            if (l.type == LIGHT_SPOT) {
                float cs = -(L[0] * l.dir[0] + L[1] * l.dir[1] + L[2] * l.dir[2]);
                if (cs < l.spotCos) continue;
                if (l.spotExp > 0) f *= powf(cs, l.spotExp);
            }
        }
        float nl = n[0] * L[0] + n[1] * L[1] + n[2] * L[2];
        if (nl <= 0) continue;
        float k1 = nl * f;
        r += dr * l.r * k1; g += dg * l.g * k1; b += db * l.b * k1;
        if (spec) {
            float H[3] = { L[0], L[1], L[2] + 1 };
            if (d.localView) {
                float m = sqrtf(pe[0] * pe[0] + pe[1] * pe[1] + pe[2] * pe[2]);
                float i = m > 0 ? -1 / m : 0;
                for (int q = 0; q < 3; q++) H[q] = L[q] + pe[q] * i;
            }
            float m = sqrtf(H[0] * H[0] + H[1] * H[1] + H[2] * H[2]);
            float nh = m > 0 ? (n[0] * H[0] + n[1] * H[1] + n[2] * H[2]) / m : 0;
            if (nh > 0) { float k2 = f * (d.shininess > 0 ? powf(nh, d.shininess) : 1); r += sr * l.r * k2; g += sg * l.g * k2; b += sb * l.b * k2; }
        }
    }
    out[0] = r > 255 ? 255 : r; out[1] = g > 255 ? 255 : g; out[2] = b > 255 ? 255 : b;
    out[3] = da * d.alpha;
}

template<typename T> static inline void get3(const void *p, int i, float *o)
{
    const T *q = (const T *)p + 3 * i;
    o[0] = q[0]; o[1] = q[1]; o[2] = q[2];
}
static inline void pos3(const Draw &d, int i, float *o)
{
    if (d.posSize == 2) get3<int16_t>(d.pos, i, o);
    else if (d.posSize == 1) get3<int8_t>(d.pos, i, o);
    else get3<float>(d.pos, i, o);
}

/* Positions of the vertices [lo, hi] -> s_verts[0 ...]. */
template<typename T> static void positions(const Draw &d, const float *mvp, int lo, int hi)
{
    const float m0 = mvp[0], m1 = mvp[1], m2 = mvp[2], m3 = mvp[3], m4 = mvp[4], m5 = mvp[5], m6 = mvp[6], m7 = mvp[7];
    const float m8 = mvp[8], m9 = mvp[9], m10 = mvp[10], m11 = mvp[11], m12 = mvp[12], m13 = mvp[13], m14 = mvp[14], m15 = mvp[15];
    const T *q = (const T *)d.pos + 3 * lo;
    Vtx *v = s_verts;
    for (int i = lo; i <= hi; i++, q += 3, v++) {
        float x = q[0], y = q[1], z = q[2];
        v->x = m0 * x + m1 * y + m2 * z + m3;
        v->y = m4 * x + m5 * y + m6 * z + m7;
        v->z = m8 * x + m9 * y + m10 * z + m11;
        v->w = m12 * x + m13 * y + m14 * z + m15;
        codes(v);
        v->projected = v->complete = false;
    }
}

/* Everything that is interpolated over a triangle. */
static bool s_needColor;
static void complete(const Draw &d, Vtx *v, int i)
{
    v->complete = true;
    for (int k = 0; k < d.nTex; k++) {
        const Texture &t = d.tex[k];
        float a, b, c = 0;
        if (t.tcSize == 1) {
            const int8_t *q = (const int8_t *)t.tc + t.tcComps * i;
            a = q[0]; b = q[1]; if (t.tcComps == 3) c = q[2];
        }
        else {
            const int16_t *q = (const int16_t *)t.tc + t.tcComps * i;
            a = q[0]; b = q[1]; if (t.tcComps == 3) c = q[2];
        }
        v->u[k] = t.m[0] * a + t.m[1] * b + t.m[2] * c + t.m[3];
        v->v[k] = t.m[4] * a + t.m[5] * b + t.m[6] * c + t.m[7];
    }
    float pe[3] = { 0, 0, 0 };
    if ((d.lit && s_needColor) || d.fog != FOG_NONE) {
        const float *mv = d.modelview;
        float p[3];
        pos3(d, i, p);
        for (int k = 0; k < 3; k++) pe[k] = mv[4 * k] * p[0] + mv[4 * k + 1] * p[1] + mv[4 * k + 2] * p[2] + mv[4 * k + 3];
    }
    if (s_needColor) {
        float vc[4] = { (float)((d.defColor >> 16) & 255), (float)((d.defColor >> 8) & 255), (float)(d.defColor & 255), (float)(d.defColor >> 24) };
        if (d.col) {
            const uint8_t *q = d.col + d.colComps * i;
            vc[0] = q[0]; vc[1] = q[1]; vc[2] = q[2]; vc[3] = d.colComps == 4 ? q[3] : 255;
        }
        if (d.lit) {
            float n[3] = { 0, 0, 0 }, e[3];
            if (d.nrm) { if (d.nrmSize == 1) get3<int8_t>(d.nrm, i, n); else if (d.nrmSize == 2) get3<int16_t>(d.nrm, i, n); else get3<float>(d.nrm, i, n); }
            for (int k = 0; k < 3; k++) e[k] = d.normalMat[3 * k] * n[0] + d.normalMat[3 * k + 1] * n[1] + d.normalMat[3 * k + 2] * n[2];
            float m = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
            if (m > 0) { m = 1 / m; e[0] *= m; e[1] *= m; e[2] *= m; }
            light(d, pe, e, vc, v->c);
            if (d.twoSided) { e[0] = -e[0]; e[1] = -e[1]; e[2] = -e[2]; light(d, pe, e, vc, v->c2); }
        }
        else { v->c[0] = vc[0]; v->c[1] = vc[1]; v->c[2] = vc[2]; v->c[3] = vc[3] * d.alpha; }
    }
    if (d.fog == FOG_LINEAR) {
        float k = d.fogFar - d.fogNear;
        v->fog = k != 0 ? (d.fogFar + pe[2]) / k : (-pe[2] > d.fogFar ? 0.0f : 1.0f);
        v->fog = v->fog < 0 ? 0 : v->fog > 1 ? 1 : v->fog;
    }
    else if (d.fog == FOG_EXP) { float e = expf(d.fogDensity * pe[2]); v->fog = e > 1 ? 1 : e; }
    else v->fog = 1;
}

static void lerp(Vtx *o, const Vtx *a, const Vtx *b, float t, int nTex, bool color, bool two)
{
#define L(f) o->f = a->f + (b->f - a->f) * t
    L(x); L(y); L(z); L(w); L(fog);
    for (int k = 0; k < nTex; k++) { L(u[k]); L(v[k]); }
    if (color) for (int k = 0; k < 4; k++) { L(c[k]); if (two) L(c2[k]); }
#undef L
}

static float dist(const Vtx *v, int plane)
{
    switch (plane) {
        case P_NEAR: return v->z + v->w;
        case P_FAR: return v->w - v->z;
        case P_LEFT: return v->x + s_guard * v->w;
        case P_RIGHT: return s_guard * v->w - v->x;
        case P_BOTTOM: return v->y + s_guard * v->w;
        default: return s_guard * v->w - v->y;
    }
}

static bool s_color_, s_two;

/* Cull, set up and draw one triangle in window space. `flip`: odd triangle of a strip. */
static bool facing(const Draw &d, const Vtx *a, const Vtx *b, const Vtx *c, bool flip, bool *front)
{
    float area = (b->sx - a->sx) * (c->sy - a->sy) - (c->sx - a->sx) * (b->sy - a->sy);       /* > 0: clockwise on the screen */
    *front = ((area > 0) != flip) == d.cw;
    return !(*front ? d.cullFront : d.cullBack);
}

static int store(const Draw &d, const Vtx *a, const Vtx *b, const Vtx *c, bool front)
{
    if (s_nTris == MAX_TRIS || s_poolAt + sizeof(Tri) > POOL_SIZE) {
        static Shade keep;
        memcpy((void *)&keep, (void *)s_cur, sizeof keep);          /* (the one in use is still needed) */
        flush(false);
        memcpy((void *)&s_shades[0], (void *)&keep, sizeof keep);
        s_nShades = 1;
        s_cur = &s_shades[0];
    }
    Tri *t = (Tri *)(s_pool + s_poolAt);
    if (!setup(*s_cur, d, a, b, c, s_two && !front, t)) return 0;
    t->shade = s_cur;
    s_list[s_nTris].y0 = t->y0; s_list[s_nTris].y2 = t->y2; s_list[s_nTris].at = s_poolAt;
    s_nTris++;
    s_poolAt += (uint32_t)(((s_cur->color || s_cur->fog) ? sizeof(Tri) : offsetof(Tri, c)) + 7) & ~7u;
    return 1;
}

static int emit(const Draw &d, const Vtx *a, const Vtx *b, const Vtx *c, bool flip)
{
    bool front;
    return facing(d, a, b, c, flip, &front) ? store(d, a, b, c, front) : 0;
}

static int clipped(const Draw &d, const Vtx *a, const Vtx *b, const Vtx *c, bool flip)
{
    Vtx A[10], B[10], *in = A, *out = B;
    in[0] = *a; in[1] = *b; in[2] = *c;
    int n = 3;
    uint8_t planes = a->clip | b->clip | c->clip;
    for (int p = 1; p <= 32 && n >= 3; p <<= 1) {
        if (!(planes & p)) continue;
        int m = 0;
        for (int i = 0; i < n; i++) {
            const Vtx *u = &in[i], *v = &in[i + 1 < n ? i + 1 : 0];
            float du = dist(u, p), dv = dist(v, p);
            if (du >= 0) out[m++] = *u;
            /* always from the inside to the outside: both triangles at an edge get the same point */
            if (du >= 0 && dv < 0) lerp(&out[m++], u, v, du / (du - dv), d.nTex, s_color_, s_two);
            else if (du < 0 && dv >= 0) lerp(&out[m++], v, u, dv / (dv - du), d.nTex, s_color_, s_two);
        }
        n = m;
        Vtx *t = in; in = out; out = t;
    }
    if (n < 3) return 0;
    for (int i = 0; i < n; i++) {
        if (in[i].w <= 0) return 0;
        project(&in[i]);
        if (d.flat) { memcpy(in[i].c, c->c, sizeof c->c); memcpy(in[i].c2, c->c2, sizeof c->c2); }
    }
    int r = 0;
    for (int i = 1; i + 1 < n; i++) r += emit(d, &in[0], &in[i], &in[i + 1], flip);
    return r;
}

/* Is the box completely outside one of the frustum's planes? */
static bool outside(const float *bb, const float *m)
{
    unsigned all = 63;
    for (int k = 0; k < 8 && all; k++) {
        float x = bb[k & 1 ? 3 : 0], y = bb[k & 2 ? 4 : 1], z = bb[k & 4 ? 5 : 2];
        float X = m[0] * x + m[1] * y + m[2] * z + m[3], Y = m[4] * x + m[5] * y + m[6] * z + m[7];
        float Z = m[8] * x + m[9] * y + m[10] * z + m[11], W = m[12] * x + m[13] * y + m[14] * z + m[15];
        unsigned r = 0;
        if (Z < -W) r |= 1;
        if (Z > W) r |= 2;
        if (X < -W) r |= 4;
        if (X > W) r |= 8;
        if (Y < -W) r |= 16;
        if (Y > W) r |= 32;
        all &= r;
    }
    return all != 0;
}

int draw(const Draw &d)
{
    if (s_color == NULL || s_cx0 >= s_cx1 || s_cy0 >= s_cy1) return 0;
    if (d.cullFront && d.cullBack) return 0;
    float mvp[16];
    mul(mvp, d.proj, d.modelview);
    if (d.bbox && outside(d.bbox, mvp)) return 0;
    int lo = d.minIdx, hi = d.maxIdx;
    if (lo < 0 || hi >= d.nVerts || lo > hi || !reserve(hi - lo + 1)) return 0;
    /* one colour for everything? */
    bool color = d.lit || d.col != NULL;
    float dc[4] = { (float)((d.defColor >> 16) & 255), (float)((d.defColor >> 8) & 255), (float)(d.defColor & 255), (float)(d.defColor >> 24) * d.alpha };
    uint32_t cc = argb(dc);
    /* REPLACE by an opaque picture: whatever the vertex colours are, nothing of them is left (alpha is, for RGB and L) */
    if (color && d.nTex == 1 && d.tex[0].func == FUNC_REPLACE && (d.tex[0].cls == CLS_RGBA || d.tex[0].cls == CLS_LA)) color = false;
    if (color && d.nTex == 1 && d.tex[0].func == FUNC_REPLACE && d.tex[0].cls != CLS_A && d.blend == BLEND_REPLACE && d.alphaThr == 0) color = false;
    if (!beginShade(d, cc, color)) return 0;
    s_color_ = color; s_two = color && d.lit && d.twoSided;
    float big = s_vw > s_vh ? s_vw : s_vh;
    s_guard = big > 0 ? 900.0f / big : 1;                           /* keeps window coordinates within +-1024 or so */
    if (s_guard < 1) s_guard = 1;
    if (s_guard > 16) s_guard = 16;
    s_needColor = color;
    if (d.posSize == 2) positions<int16_t>(d, mvp, lo, hi);
    else if (d.posSize == 1) positions<int8_t>(d, mvp, lo, hi);
    else positions<float>(d, mvp, lo, hi);
    stats.draws++;
    stats.verts += (uint32_t)(hi - lo + 1);
    int at = 0, count = 0;
    for (int k = 0; k < d.nStrips; k++) {
        int n = d.strips[k];
        Vtx *v0 = NULL, *v1 = NULL;
        for (int i = 0; i < n; i++, at++) {
            int ix = d.idx ? d.idx[at] : d.first + at;
            Vtx *v2 = &s_verts[ix - lo];
            if (i >= 2 && !(v0->rej & v1->rej & v2->rej) && v0 != v1 && v1 != v2 && v0 != v2) {
                const bool flip = (i & 1) != 0;
                Vtx *t[3] = { v0, v1, v2 };
                if (v0->clip | v1->clip | v2->clip) {
                    for (int q = 0; q < 3; q++) if (!t[q]->complete) complete(d, t[q], lo + (int)(t[q] - s_verts));
                    count += clipped(d, v0, v1, v2, flip);
                }
                else {
                    for (int q = 0; q < 3; q++) if (!t[q]->projected) { project(t[q]); t[q]->projected = true; }
                    bool front;
                    if (facing(d, v0, v1, v2, flip, &front)) {
                        for (int q = 0; q < 3; q++) if (!t[q]->complete) complete(d, t[q], lo + (int)(t[q] - s_verts));
                        count += store(d, v0, v1, v2, front);
                    }
                }
            }
            v0 = v1; v1 = v2;
        }
    }
    stats.tris += (uint32_t)count;
    return count;
}

void rect(const Draw &d, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1)
{
    if (s_color == NULL || s_cx0 >= s_cx1 || s_cy0 >= s_cy1) return;
    if (!beginShade(d, d.defColor, false)) return;
    s_color_ = s_two = false;
    Vtx q[4];
    memset(q, 0, sizeof q);
    const Texture &t = d.tex[0];
    float iu = 1.0f / (float)(1 << t.ws), iv = 1.0f / (float)(1 << t.hs);
    for (int k = 0; k < 4; k++) {
        q[k].sx = (k & 1) ? x1 : x0; q[k].sy = (k & 2) ? y1 : y0; q[k].sz = z; q[k].iw = 1; q[k].w = 1; q[k].fog = 1;
        q[k].u[0] = ((k & 1) ? u1 : u0) * iu; q[k].v[0] = ((k & 2) ? v1 : v0) * iv;
        if (d.fog == FOG_LINEAR || d.fog == FOG_EXP) q[k].fog = d.fogDensity;       /* (the caller's fog factor) */
    }
    Draw e = d;
    e.cullFront = e.cullBack = false;
    emit(e, &q[0], &q[1], &q[2], false);
    emit(e, &q[2], &q[1], &q[3], false);
}

}
