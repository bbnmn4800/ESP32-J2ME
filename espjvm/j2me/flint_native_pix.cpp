#include "flint_native_pix.h"
#include "flint_array_object.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "flint.h"
#include "flint_vmstats.h"
#include "pix565.h"
#ifdef PIX_PIE
#include "pix_pie.h"
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#endif

/* ARGB8888 -> image pixels (+ 4-bit alpha plane). */
jvoid NativePix_Pack(FNIEnv *env, jobject srcObj, jint off, jint scan, jint w, jint h, jobject dstObj, jbool alpha)
{
    (void)env;
    if (!srcObj || !dstObj || w <= 0 || h <= 0) return;
    const uint32_t *src = (const uint32_t *)((jintArray)srcObj)->getData();
    uint32_t srcLen = ((jintArray)srcObj)->getLength();
    uint8_t *dst = (uint8_t *)((jbyteArray)dstObj)->getData();
    uint32_t n = (uint32_t)(w * h), dstLen = ((jbyteArray)dstObj)->getLength();
    if (off < 0 || (uint32_t)(off + (h - 1) * scan + w) > srcLen) return;
    if (dstLen < n * 2 + (alpha ? (n + 1) / 2 : 0)) return;
    uint16_t *out = (uint16_t *)dst;
    uint8_t *ap = dst + n * 2;
    if (alpha) memset(ap, 0, (n + 1) / 2);
    uint32_t i = 0;
    for (int y = 0; y < h; y++) {
        const uint32_t *row = src + off + y * scan;
        for (int x = 0; x < w; x++, i++) {
            uint32_t p = row[x];
            out[i] = pix_mem(p);
            if (alpha) ap[i >> 1] |= (uint8_t)((p >> 28) << ((i & 1) * 4));
        }
    }
}

jvoid NativePix_Unpack(FNIEnv *env, jobject srcObj, jint imgW, jint imgH, jbool alpha,
                       jint x, jint y, jint w, jint h, jobject dstObj, jint off, jint scan)
{
    (void)env;
    if (!srcObj || !dstObj || w <= 0 || h <= 0) return;
    if (x < 0 || y < 0 || x + w > imgW || y + h > imgH) return;
    const uint8_t *data = (const uint8_t *)((jbyteArray)srcObj)->getData();
    const uint16_t *src = (const uint16_t *)data;
    const uint8_t *ap = alpha ? data + imgW * imgH * 2 : NULL;
    int32_t *dst = (int32_t *)((jintArray)dstObj)->getData();
    uint32_t dstLen = ((jintArray)dstObj)->getLength();
    if (off < 0 || (uint32_t)(off + (h - 1) * scan + w) > dstLen) return;
    for (int r = 0; r < h; r++) {
        uint32_t si = (uint32_t)((y + r) * imgW + x);
        int32_t *d = dst + off + r * scan;
        for (int c = 0; c < w; c++, si++) {
            uint32_t a = ap ? ((ap[si >> 1] >> ((si & 1) * 4)) & 0x0F) * 17 : 0xFF;
            d[c] = (int32_t)(a << 24 | pix_rgb(src[si]));
        }
    }
}

/* Region (sx,sy,sw,sh) of an image -> new image bytes `dst` with MIDP Sprite transform t
 * (same pixel mapping as lcdui.Image.transformed). dst must hold dw*dh*2 (+ alpha plane). */
jvoid NativePix_Transform(FNIEnv *env, jobject srcObj, jint imgW, jint imgH, jbool alpha,
                          jint sx, jint sy, jint sw, jint sh, jint t, jobject dstObj)
{
    (void)env;
    if (!srcObj || !dstObj || sw <= 0 || sh <= 0) return;
    if (sx < 0 || sy < 0 || sx + sw > imgW || sy + sh > imgH) return;
    const uint8_t *src = (const uint8_t *)((jbyteArray)srcObj)->getData();
    const uint8_t *sap = alpha ? src + imgW * imgH * 2 : NULL;
    uint8_t *dst = (uint8_t *)((jbyteArray)dstObj)->getData();
    uint32_t n = (uint32_t)(sw * sh);
    if (((jbyteArray)dstObj)->getLength() < n * 2 + (alpha ? (n + 1) / 2 : 0)) return;
    bool swap = (t == 4 || t == 5 || t == 6 || t == 7);
    int dw = swap ? sh : sw;
    uint8_t *dap = dst + n * 2;
    if (alpha) memset(dap, 0, (n + 1) / 2);
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int tx, ty;
            switch (t) {
                case 2:  tx = sw - 1 - x; ty = y; break;
                case 1:  tx = x;          ty = sh - 1 - y; break;
                case 3:  tx = sw - 1 - x; ty = sh - 1 - y; break;
                case 5:  tx = sh - 1 - y; ty = x; break;
                case 6:  tx = y;          ty = sw - 1 - x; break;
                case 7:  tx = sh - 1 - y; ty = sw - 1 - x; break;
                case 4:  tx = y;          ty = x; break;
                default: tx = x;          ty = y; break;
            }
            uint32_t si = (uint32_t)((sy + y) * imgW + sx + x);
            uint32_t di = (uint32_t)(ty * dw + tx);
            dst[2 * di] = src[2 * si];
            dst[2 * di + 1] = src[2 * si + 1];
            if (alpha) {
                uint8_t a = (sap[si >> 1] >> ((si & 1) * 4)) & 0x0F;
                dap[di >> 1] |= (uint8_t)(a << ((di & 1) * 4));
            }
        }
    }
}

/* ------------------------------------------------------------------------------------------ */
/* Clip rect = intersection of the Graphics clip and the buffer.                               */
typedef struct { int x0, y0, x1, y1; } Clip;   /* inclusive-exclusive */

static inline bool make_clip(Clip *c, int bufW, int bufH, int cx, int cy, int cw, int ch)
{
    c->x0 = cx < 0 ? 0 : cx;
    c->y0 = cy < 0 ? 0 : cy;
    c->x1 = cx + cw > bufW ? bufW : cx + cw;
    c->y1 = cy + ch > bufH ? bufH : cy + ch;
    return c->x0 < c->x1 && c->y0 < c->y1;
}

/* Fill n pixels with the stored halfword m, 32 bits at a time. */
static inline void fill16(uint8_t *p, int n, uint16_t m)
{
    uint32_t v = (uint32_t)m << 16 | m;
#ifdef PIX_PIE
    if (n >= 40) {
        while ((uintptr_t)p & 15) { *(uint16_t *)p = m; p += 2; n--; }
        while (n >= 8) {
            uint32_t blocks = (uint32_t)n / 8 < PIE_CHUNK ? (uint32_t)n / 8 : PIE_CHUNK, st = pie_begin();
            pie_fill16(p, &m, blocks);
            pie_end(st);
            p += 16 * blocks; n -= (int)(8 * blocks);
        }
    }
#endif
    if (((uintptr_t)p & 2) && n > 0) { *(uint16_t *)p = m; p += 2; n--; }
    uint32_t *w = (uint32_t *)p;
    while (n >= 16) {
        w[0] = v; w[1] = v; w[2] = v; w[3] = v; w[4] = v; w[5] = v; w[6] = v; w[7] = v;
        w += 8; n -= 16;
    }
    while (n >= 2) { *w++ = v; n -= 2; }
    if (n > 0) *(uint16_t *)w = m;
}

static inline void hspan(uint8_t *buf, int bufW, const Clip *c, int y, int xa, int xb, uint16_t m)
{
    if (y < c->y0 || y >= c->y1) return;
    if (xa < c->x0) xa = c->x0;
    if (xb >= c->x1) xb = c->x1 - 1;
    if (xa > xb) return;
    fill16(buf + 2 * (y * bufW + xa), xb - xa + 1, m);
}

/* Even-odd scanline fill sampled at pixel centres (same rule as the old Java version). On scanline y an
 * edge (xa,ya)-(xb,yb) crosses at xa + trunc((2y+1-2ya) * (xb-xa) / (2yb-2ya)); the quotient and
 * remainder are stepped from line to line instead of dividing (64 bits) for every edge and line. */
typedef struct {
    int y0, y1;                     /* scanlines [y0, y1) the edge crosses */
    int x, sgn;                     /* crossing = x + sgn * q */
    int q, r, den, dq, dr;
    bool down;                      /* the numerator grows / shrinks from line to line */
} Edge;

static void fill_poly(uint8_t *buf, int bufW, const Clip *c, const int *xs, const int *ys, int n, uint16_t m)
{
    int minY = ys[0], maxY = ys[0];
    for (int i = 1; i < n; i++) { if (ys[i] < minY) minY = ys[i]; if (ys[i] > maxY) maxY = ys[i]; }
    if (minY < c->y0) minY = c->y0;
    if (maxY > c->y1 - 1) maxY = c->y1 - 1;
    if (minY > maxY) return;
    Edge stackEdges[16];
    int stackCross[16];
    Edge *edges = stackEdges;
    int *cross = stackCross;
    if (n > 16) {
        edges = (Edge *)malloc((sizeof(Edge) + sizeof(int)) * (size_t)n);
        if (!edges) return;
        cross = (int *)(edges + n);
    }
    int ne = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1 == n) ? 0 : i + 1;
        int ya = ys[i], yb = ys[j];
        if (ya == yb) continue;
        int lo = ya < yb ? ya : yb, hi = ya < yb ? yb : ya;     /* crosses centre line y iff lo <= y < hi */
        int y0 = lo < minY ? minY : lo, y1 = hi > maxY + 1 ? maxY + 1 : hi;
        if (y0 >= y1) continue;
        Edge *e = &edges[ne++];
        e->y0 = y0; e->y1 = y1;
        e->x = xs[i];
        int dx = xs[j] - xs[i];
        e->sgn = dx < 0 ? -1 : 1;
        uint32_t adx = dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx;
        uint32_t den = 2u * (uint32_t)(hi - lo);
        e->down = ya < yb;
        uint32_t num = e->down ? (uint32_t)(2 * y0 + 1 - 2 * ya) : (uint32_t)(2 * ya - (2 * y0 + 1));
        uint64_t prod = (uint64_t)num * adx;
        e->den = (int)den;
        if (prod <= 0xFFFFFFFFu) { e->q = (int)((uint32_t)prod / den); e->r = (int)((uint32_t)prod % den); }
        else { e->q = (int)(prod / den); e->r = (int)(prod - (uint64_t)(uint32_t)e->q * den); }
        uint32_t step = 2u * adx;
        e->dq = (int)(step / den);
        e->dr = (int)(step % den);
    }
    for (int y = minY; y <= maxY; y++) {
        int k = 0;
        for (int i = 0; i < ne; i++) {
            Edge *e = &edges[i];
            if (y < e->y0 || y >= e->y1) continue;
            int v = e->x + (e->sgn < 0 ? -e->q : e->q);
            if (e->down) {
                e->q += e->dq; e->r += e->dr;
                if (e->r >= e->den) { e->r -= e->den; e->q++; }
            } else {
                e->q -= e->dq; e->r -= e->dr;
                if (e->r < 0) { e->r += e->den; e->q--; }
            }
            int b = k++ - 1;                            /* insertion sort */
            while (b >= 0 && cross[b] > v) { cross[b + 1] = cross[b]; b--; }
            cross[b + 1] = v;
        }
        for (int a = 0; a + 1 < k; a += 2) hspan(buf, bufW, c, y, cross[a], cross[a + 1], m);
    }
    if (edges != stackEdges) free(edges);
}

/* ---- drawing target: pixels + the Graphics state array (lcdui.Graphics.st) ------------------- */
enum { ST_W, ST_H, ST_CX, ST_CY, ST_CW, ST_CH, ST_TX, ST_TY, ST_COLOR, ST_DOTTED, ST_LEN };

typedef struct { uint8_t *buf; int w, tx, ty; uint16_t color; bool dotted; Clip c; } Target;

static inline bool target(Target *t, jobject bufObj, jobject stObj)
{
    if (!bufObj || !stObj) return false;
    const int32_t *st = (const int32_t *)((jintArray)stObj)->getData();
    t->w = st[ST_W];
    if ((uint32_t)(st[ST_W] * st[ST_H] * 2) > ((jbyteArray)bufObj)->getLength()) return false;
    t->buf = (uint8_t *)((jbyteArray)bufObj)->getData();
    t->tx = st[ST_TX]; t->ty = st[ST_TY]; t->color = pix_mem((uint32_t)st[ST_COLOR]); t->dotted = st[ST_DOTTED] != 0;
    return make_clip(&t->c, st[ST_W], st[ST_H], st[ST_CX], st[ST_CY], st[ST_CW], st[ST_CH]);
}

jvoid NativePix_FillPoly(FNIEnv *env, jobject bufObj, jobject stObj, jobject xsObj, jint xo, jobject ysObj, jint yo, jint n)
{
    (void)env;
    Target t;
    if (!xsObj || !ysObj || n < 3 || !target(&t, bufObj, stObj)) return;
    if (xo < 0 || yo < 0 || (uint32_t)(xo + n) > ((jintArray)xsObj)->getLength() || (uint32_t)(yo + n) > ((jintArray)ysObj)->getLength()) return;
    const int32_t *xs = (const int32_t *)((jintArray)xsObj)->getData() + xo;
    const int32_t *ys = (const int32_t *)((jintArray)ysObj)->getData() + yo;
    int sx[32], sy[32];
    int *px = n <= 32 ? sx : (int *)malloc(sizeof(int) * n), *py = n <= 32 ? sy : (int *)malloc(sizeof(int) * n);
    if (!px || !py) { if (n > 32) { free(px); free(py); } return; }
    for (int i = 0; i < n; i++) { px[i] = xs[i] + t.tx; py[i] = ys[i] + t.ty; }
    fill_poly(t.buf, t.w, &t.c, px, py, n, t.color);
    if (n > 32) { free(px); free(py); }
}

jvoid NativePix_FillTri(FNIEnv *env, jobject bufObj, jobject stObj, jint x1, jint y1, jint x2, jint y2, jint x3, jint y3)
{
    (void)env;
    Target t;
    if (!target(&t, bufObj, stObj)) return;
    int xs[3] = { x1 + t.tx, x2 + t.tx, x3 + t.tx }, ys[3] = { y1 + t.ty, y2 + t.ty, y3 + t.ty };
    fill_poly(t.buf, t.w, &t.c, xs, ys, 3, t.color);
}

/* n pixels; source and destination are 2-byte aligned */
static inline void copy16(uint8_t *d, const uint8_t *s, int n)
{
#ifdef PIX_PIE
    if (n >= 24) {
        while ((uintptr_t)d & 15) { *(uint16_t *)d = *(const uint16_t *)s; d += 2; s += 2; n--; }
        uint32_t keep = pie_keep(s, n);
        while ((uint32_t)n >= 8 * (keep + 1)) {
            uint32_t blocks = (uint32_t)n / 8 - keep < PIE_CHUNK ? (uint32_t)n / 8 - keep : PIE_CHUNK, st = pie_begin();
            pie_copy16(d, s, blocks);
            pie_end(st);
            d += 16 * blocks; s += 16 * blocks; n -= (int)(8 * blocks);
        }
    }
#else
    if (n >= 48) { memcpy(d, s, (size_t)n * 2); return; }
#endif
    if (((uintptr_t)d & 2) && n > 0) { *(uint16_t *)d = *(const uint16_t *)s; d += 2; s += 2; n--; }
    uint32_t *dw = (uint32_t *)d;
    if (!((uintptr_t)s & 2)) {
        const uint32_t *sw = (const uint32_t *)s;
        for (; n >= 8; n -= 8, dw += 4, sw += 4) { uint32_t a = sw[0], b = sw[1], c = sw[2], e = sw[3]; dw[0] = a; dw[1] = b; dw[2] = c; dw[3] = e; }
        for (; n >= 2; n -= 2) *dw++ = *sw++;
        s = (const uint8_t *)sw;
    } else if (n >= 4) {                    /* half a word apart: shift pairs together */
        const uint32_t *sw = (const uint32_t *)(s - 2);
        uint32_t cur = *sw++;
        for (; n >= 2; n -= 2) { uint32_t next = *sw++; *dw++ = (cur >> 16) | (next << 16); cur = next; }
        s = (const uint8_t *)sw - 2;
    }
    const uint16_t *sh = (const uint16_t *)s;
    uint16_t *dh = (uint16_t *)dw;
    while (n-- > 0) *dh++ = *sh++;
}

static inline uint32_t get2(const uint16_t *p) { return ((uintptr_t)p & 2) ? (uint32_t)p[1] << 16 | p[0] : *(const uint32_t *)p; }
static inline void put2(uint16_t *p, uint32_t v) { if ((uintptr_t)p & 2) { p[0] = (uint16_t)v; p[1] = (uint16_t)(v >> 16); } else *(uint32_t *)p = v; }

/* A run of pixels with the same alpha (1..14). */
static void blend_run(uint16_t *d, const uint16_t *s, int n, uint32_t a)
{
#ifdef PIX_PIE
    if (n >= 24) {
        static uint16_t s_k[16][40] __attribute__((aligned(16)));           /* per alpha: see pie_blend16 */
        uint16_t *k = s_k[a];
        if (k[0] == 0) for (int i = 7; i >= 0; i--) { k[32 + i] = 0x001F; k[24 + i] = 0x07E0; k[16 + i] = 0xF800; k[8 + i] = (uint16_t)(16 - a); k[i] = (uint16_t)a; }
        while ((uintptr_t)d & 15) { *d = pix_blend(*d, *s, a); d++; s++; n--; }
        uint32_t keep = pie_keep(s, n);
        while ((uint32_t)n >= 8 * (keep + 1)) {
            uint32_t blocks = (uint32_t)n / 8 - keep < PIE_CHUNK / 2 ? (uint32_t)n / 8 - keep : PIE_CHUNK / 2, st = pie_begin();
            pie_blend16(d, s, blocks, k);
            pie_end(st);
            d += 8 * blocks; s += 8 * blocks; n -= (int)(8 * blocks);
        }
    }
#endif
#ifdef PIX565_NATIVE
    if (((uintptr_t)d & 2) && n > 0) { *d = pix_blend(*d, *s, a); d++; s++; n--; }
    if (!((uintptr_t)s & 2)) for (; n >= 2; n -= 2, d += 2, s += 2) *(uint32_t *)d = pix_blend2(*(uint32_t *)d, *(const uint32_t *)s, a);
    else for (; n >= 2; n -= 2, d += 2, s += 2) *(uint32_t *)d = pix_blend2(*(uint32_t *)d, get2(s), a);
#endif
    for (; n > 0; n--, d++, s++) *d = pix_blend(*d, *s, a);
}

/* ---- opacity runs ----
 * Drawing from the 4-bit alpha plane means looking at every nibble. Instead, the first time an image with
 * alpha is drawn its rows are described by runs: spans[y] = index of the first run of row y, and a run =
 * length | kind << 16 with kind 0 = transparent, 15 = opaque, 1..14 = that alpha throughout, 16 = mixed
 * (look at the plane). Runs of a row add up to the width. */
#define SPAN_MIXED 16u
static inline uint32_t nib(const uint8_t *ap, uint32_t k) { return (ap[k >> 1] >> ((k & 1) * 4)) & 0x0F; }

static uint32_t encode_spans(const uint8_t *ap, int w, int h, uint32_t *out)
{
    uint32_t at = (uint32_t)h;
    for (int y = 0; y < h; y++) {
        uint32_t k = (uint32_t)y * w;
        if (out) out[y] = at;
        uint32_t mixed = 0;                                 /* length of the mixed run in progress */
        for (int x = 0; x < w; ) {
            uint32_t a = nib(ap, k + x);
            int e = x + 1;
            while (e < w && e - x < 0xFFFF && nib(ap, k + e) == a) e++;
            uint32_t n = (uint32_t)(e - x);
            x = e;
            if (a != 0 && a != 15 && n < 8) { mixed += n; continue; }       /* short translucent runs are drawn together */
            if (mixed) { if (out) out[at] = mixed | SPAN_MIXED << 16; at++; mixed = 0; }
            if (out) out[at] = n | a << 16;
            at++;
        }
        if (mixed) { if (out) out[at] = mixed | SPAN_MIXED << 16; at++; }
    }
    return at;
}

jobject NativePix_Spans(FNIEnv *env, jobject srcObj, jint w, jint h)
{
    if (!srcObj || w <= 0 || h <= 0 || w > 0xFFFF ||
        (uint32_t)(w * h * 2) + (uint32_t)(w * h + 1) / 2 > ((jbyteArray)srcObj)->getLength()) return NULL;
    const uint8_t *ap = (const uint8_t *)((jbyteArray)srcObj)->getData() + w * h * 2;
    uint32_t n = encode_spans(ap, w, h, NULL);
    jintArray r = env->newIntArray(n);
    if (r) encode_spans(ap, w, h, (uint32_t *)r->getData());
    return r;
}

/* n pixels of a row, starting at its column x: forwards, or (mirror) written from d downwards. */
static void draw_spans(uint16_t *d, const uint16_t *row, const uint32_t *sp, const uint8_t *ap, uint32_t k, int x, int n)
{
    int len;
    while (x >= (len = (int)(*sp & 0xFFFF))) { x -= len; row += len; k += (uint32_t)len; sp++; }
    row += x; k += (uint32_t)x;
    for (len -= x; ; len = (int)(*++sp & 0xFFFF)) {
        uint32_t a = *sp >> 16;
        if (len > n) len = n;
        if (a == 15) copy16((uint8_t *)d, (const uint8_t *)row, len);
        else if (a == SPAN_MIXED) {
            for (int i = 0; i < len; i++) {
                uint32_t v = nib(ap, k + (uint32_t)i);
                if (v) d[i] = pix_blend(d[i], row[i], v);               /* (0 cannot happen here, nor 15) */
            }
        }
        else if (a) blend_run(d, row, len, a);
        n -= len;
        if (n <= 0) return;
        d += len; row += len; k += (uint32_t)len;
    }
}

static void draw_spans_mirrored(uint16_t *d, const uint16_t *row, const uint32_t *sp, const uint8_t *ap, uint32_t k, int x, int n)
{
    int len;
    while (x >= (len = (int)(*sp & 0xFFFF))) { x -= len; row += len; k += (uint32_t)len; sp++; }
    row += x; k += (uint32_t)x;
    for (len -= x; ; len = (int)(*++sp & 0xFFFF)) {
        uint32_t a = *sp >> 16;
        if (len > n) len = n;
        if (a == 15) for (int i = 0; i < len; i++) *(d - i) = row[i];
        else if (a == SPAN_MIXED) {
            for (int i = 0; i < len; i++) {
                uint32_t v = nib(ap, k + (uint32_t)i);
                if (v) *(d - i) = pix_blend(*(d - i), row[i], v);
            }
        }
        else if (a) for (int i = 0; i < len; i++) *(d - i) = pix_blend(*(d - i), row[i], a);
        n -= len;
        if (n <= 0) return;
        d -= len; row += len; k += (uint32_t)len;
    }
}

/* Transformed region: the pixel painted at (tx, ty) comes from source index origin + tx * ux + ty * uy. */
static void xf_steps(int xf, int srcW, int sw, int sh, int *org, int *ux, int *uy)
{
    switch (xf) {
        case 0:  *org = 0;                          *ux = 1;     *uy = srcW;  break;
        case 1:  *org = (sh - 1) * srcW;            *ux = 1;     *uy = -srcW; break;   /* flip vertical */
        case 2:  *org = sw - 1;                     *ux = -1;    *uy = srcW;  break;   /* mirror */
        case 3:  *org = (sh - 1) * srcW + sw - 1;   *ux = -1;    *uy = -srcW; break;   /* 180 */
        case 4:  *org = 0;                          *ux = srcW;  *uy = 1;     break;   /* transpose */
        case 5:  *org = (sh - 1) * srcW;            *ux = -srcW; *uy = 1;     break;   /* 90 */
        case 6:  *org = sw - 1;                     *ux = srcW;  *uy = -1;    break;   /* 270 */
        default: *org = (sh - 1) * srcW + sw - 1;   *ux = -srcW; *uy = -1;    break;   /* 7: anti-transpose */
    }
}

/* Sprite collisions: params = { image w, h, alpha?, region x, y, w, h, transform, area x, y } for a and b, area w, h */
jbool NativePix_Overlap(FNIEnv *env, jobject a, jobject b, jobject params)
{
    (void)env;
    if (!a || !b || !params || ((jintArray)params)->getLength() < 22) return false;
    const int32_t *p = (const int32_t *)((jintArray)params)->getData();
    const uint8_t *ap[2];
    int k0[2], ux[2], uy[2];
    for (int i = 0; i < 2; i++) {
        const int32_t *q = p + 10 * i;
        jbyteArray data = (jbyteArray)(i ? b : a);
        int W = q[0], H = q[1], x = q[3], y = q[4], w = q[5], h = q[6], xf = q[7];
        if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > W || y + h > H || xf < 0 || xf > 7) return false;
        int pw = xf >= 4 ? h : w, ph = xf >= 4 ? w : h;                 /* as painted */
        if (q[8] < 0 || q[9] < 0 || q[8] + p[20] > pw || q[9] + p[21] > ph) return false;
        if (q[2] && (uint32_t)(W * H * 2) + (uint32_t)(W * H + 1) / 2 > data->getLength()) return false;
        ap[i] = q[2] ? (const uint8_t *)data->getData() + W * H * 2 : NULL;
        int org;
        xf_steps(xf, W, w, h, &org, &ux[i], &uy[i]);
        k0[i] = y * W + x + org + q[8] * ux[i] + q[9] * uy[i];
    }
    for (int y = 0; y < p[21]; y++) {
        int ka = k0[0] + y * uy[0], kb = k0[1] + y * uy[1];
        for (int x = 0; x < p[20]; x++, ka += ux[0], kb += ux[1])
            if ((!ap[0] || nib(ap[0], (uint32_t)ka)) && (!ap[1] || nib(ap[1], (uint32_t)kb))) return true;
    }
    return false;
}

/* Image region -> target with MIDP transform and anchor (all in one native: drawImage, drawRegion). */
jvoid NativePix_DrawRegion(FNIEnv *env, jobject bufObj, jobject stObj, jobject srcObj, jobject spansObj, jint srcW, jint srcH,
                           jint sx, jint sy, jint sw, jint sh, jint xf, jint dx, jint dy, jint anchor)
{
    (void)env;
    Target t;
    if (!srcObj || sw <= 0 || sh <= 0 || !target(&t, bufObj, stObj)) return;
    if (sx < 0 || sy < 0 || sx + sw > srcW || sy + sh > srcH) return;
    bool alpha = spansObj != NULL;
    uint32_t need = (uint32_t)(srcW * srcH * 2) + (alpha ? (uint32_t)(srcW * srcH + 1) / 2 : 0);
    if (need > ((jbyteArray)srcObj)->getLength()) return;
    if (alpha && ((jintArray)spansObj)->getLength() < (uint32_t)srcH) return;
    VS_BEGIN(bl);
    int w = xf >= 4 ? sh : sw, h = xf >= 4 ? sw : sh;                   /* 4..7 swap the axes */
    if (anchor & 8) dx -= w; else if (anchor & 1) dx -= w / 2;           /* RIGHT, HCENTER */
    if (anchor & 32) dy -= h; else if (anchor & 2) dy -= h / 2;          /* BOTTOM, VCENTER */
    dx += t.tx; dy += t.ty;
    int x0 = dx < t.c.x0 ? t.c.x0 : dx, y0 = dy < t.c.y0 ? t.c.y0 : dy;
    int x1 = dx + w > t.c.x1 ? t.c.x1 : dx + w, y1 = dy + h > t.c.y1 ? t.c.y1 : dy + h;
    if (x0 >= x1 || y0 >= y1) { VS_END(VS_BLIT, bl); return; }
    int n = x1 - x0;
    VS_INC(VS_BLIT_PX, (uint32_t)(n * (y1 - y0)));
    const uint8_t *src = (const uint8_t *)((jbyteArray)srcObj)->getData();
    const uint8_t *ap = alpha ? src + srcW * srcH * 2 : NULL;
    const uint32_t *spans = alpha ? (const uint32_t *)((jintArray)spansObj)->getData() : NULL;
    if (xf < 4 && (alpha || xf < 2)) {                                  /* rows stay rows */
        bool mirror = xf >= 2;
        for (int y = y0; y < y1; y++) {
            int r = sy + (xf & 1 ? sh - 1 - (y - dy) : y - dy);         /* 1 = flip, 3 = flip + mirror */
            uint32_t k = (uint32_t)(r * srcW);
            const uint16_t *row = (const uint16_t *)src + k;
            uint16_t *d = (uint16_t *)t.buf + y * t.w;
            if (!alpha) copy16((uint8_t *)(d + x0), (const uint8_t *)(row + sx + x0 - dx), n);
            else if (!mirror) draw_spans(d + x0, row, spans + spans[r], ap, k, sx + x0 - dx, n);
            else draw_spans_mirrored(d + x1 - 1, row, spans + spans[r], ap, k, sx + sw - 1 - (x1 - 1 - dx), n);
        }
        VS_END(VS_BLIT, bl);
        return;
    }
    int org, ux, uy;
    xf_steps(xf, srcW, sw, sh, &org, &ux, &uy);
    org += sy * srcW + sx;
    const uint16_t *px = (const uint16_t *)src;
    for (int y = y0; y < y1; y++) {
        int k = org + (x0 - dx) * ux + (y - dy) * uy;
        uint16_t *d = (uint16_t *)t.buf + y * t.w + x0, *e = d + n;
        if (!ap) for (; d < e; d++, k += ux) *d = px[k];
        else for (; d < e; d++, k += ux) {
            uint32_t a = nib(ap, (uint32_t)k);
            if (a == 0) continue;
            *d = (a == 15) ? px[k] : pix_blend(*d, px[k], a);
        }
    }
    VS_END(VS_BLIT, bl);
}

/* Graphics.drawRGB: ARGB ints straight into the target. */
jvoid NativePix_DrawRGB(FNIEnv *env, jobject bufObj, jobject stObj, jobject rgbObj, jint off, jint scan, jint dx, jint dy, jint w, jint h, jbool alpha)
{
    (void)env;
    Target t;
    if (!rgbObj || w <= 0 || h <= 0 || !target(&t, bufObj, stObj)) return;
    int64_t last = (int64_t)off + (int64_t)(h - 1) * scan;
    int64_t lo = last < off ? last : off, hi = last < off ? off : last;
    if (lo < 0 || hi + w > (int64_t)((jintArray)rgbObj)->getLength()) return;
    const uint32_t *rgb = (const uint32_t *)((jintArray)rgbObj)->getData();
    dx += t.tx; dy += t.ty;
    int x0 = dx < t.c.x0 ? t.c.x0 : dx, y0 = dy < t.c.y0 ? t.c.y0 : dy;
    int x1 = dx + w > t.c.x1 ? t.c.x1 : dx + w, y1 = dy + h > t.c.y1 ? t.c.y1 : dy + h;
    for (int y = y0; y < y1; y++) {
        const uint32_t *s = rgb + off + (y - dy) * scan + (x0 - dx);
        uint16_t *d = (uint16_t *)t.buf + y * t.w + x0;
        if (!alpha) { for (int x = x0; x < x1; x++) *d++ = pix_mem(*s++); continue; }
        for (int x = x0; x < x1; x++, s++, d++) {
            uint32_t p = *s, a = p >> 28;
            if (a == 15) *d = pix_mem(p);
            else if (a) *d = pix_blend(*d, pix_mem(p), a);
        }
    }
}

/* Nokia 16-bit pixels: format 4444 / 1555 (with alpha), 444 / 555 / 565 (opaque). */
jvoid NativePix_DrawShorts(FNIEnv *env, jobject bufObj, jobject stObj, jobject pxObj, jint off, jint scan, jint dx, jint dy, jint w, jint h,
                           jint format, jbool alpha)
{
    (void)env;
    Target t;
    if (!pxObj || w <= 0 || h <= 0 || !target(&t, bufObj, stObj)) return;
    int64_t last = (int64_t)off + (int64_t)(h - 1) * scan;
    int64_t lo = last < off ? last : off, hi = last < off ? off : last;
    if (lo < 0 || hi + w > (int64_t)((jshortArray)pxObj)->getLength()) return;
    const uint16_t *px = (const uint16_t *)((jshortArray)pxObj)->getData();
    dx += t.tx; dy += t.ty;
    int x0 = dx < t.c.x0 ? t.c.x0 : dx, y0 = dy < t.c.y0 ? t.c.y0 : dy;
    int x1 = dx + w > t.c.x1 ? t.c.x1 : dx + w, y1 = dy + h > t.c.y1 ? t.c.y1 : dy + h;
    for (int y = y0; y < y1; y++) {
        const uint16_t *s = px + off + (y - dy) * scan + (x0 - dx);
        uint16_t *d = (uint16_t *)t.buf + y * t.w + x0, *e = d + (x1 - x0);
        if (x0 >= x1) return;
        switch (format) {
            case 4444:
                for (; d < e; d++) {
                    uint32_t p = *s++, a = alpha ? p >> 12 : 15;
                    if (a == 0) continue;
                    uint16_t m = pix_mem(((p >> 8 & 15) * 0x110000) | ((p >> 4 & 15) * 0x1100) | ((p & 15) * 0x11));
                    *d = (a == 15) ? m : pix_blend(*d, m, a);
                }
                break;
            case 444:
                for (; d < e; d++) { uint32_t p = *s++; *d = pix_mem(((p >> 8 & 15) * 0x110000) | ((p >> 4 & 15) * 0x1100) | ((p & 15) * 0x11)); }
                break;
            case 1555: case 555:
                for (; d < e; d++) {
                    uint32_t p = *s++;
                    if (format == 555 || !alpha || (p & 0x8000)) *d = pix_mem((p & 0x7C00) << 9 | (p & 0x3E0) << 6 | (p & 0x1F) << 3);
                }
                break;
            default:
#ifdef PIX565_NATIVE
                copy16((uint8_t *)d, (const uint8_t *)s, x1 - x0);
#else
                for (; d < e; d++) { uint32_t p = *s++; *d = pix_mem((p & 0xF800) << 8 | (p & 0x7E0) << 5 | (p & 0x1F) << 3); }
#endif
                break;
        }
    }
}

/* ---- text: the .fnt files in files/fonts (tools/make_fonts.py) ---- */
typedef struct { uint32_t cp; uint8_t w, h; int8_t y; uint8_t bits[]; } Glyph;

static const Glyph *glyph(const uint8_t *font, uint32_t c)
{
    const uint32_t *hdr = (const uint32_t *)font;
    uint32_t count = hdr[0] & 0xFFFF;
    uint32_t guess = c - 0x20;                          /* ASCII comes first and is complete */
    if (guess < 0x5F && guess < count) {
        const Glyph *g = (const Glyph *)(font + hdr[1 + guess]);
        if (g->cp == c) return g;
    }
    int l = 0, r = (int)count - 1;
    while (l <= r) {
        int m = (l + r) >> 1;
        const Glyph *g = (const Glyph *)(font + hdr[1 + m]);
        if (g->cp == c) return g;
        if (g->cp < c) l = m + 1; else r = m - 1;
    }
    return NULL;
}

static inline int std_width(const uint8_t *font)
{
    const Glyph *g = glyph(font, 'a');
    return g && g->w ? g->w : (int)(*(const uint32_t *)font >> 24) / 2;
}

jint NativePix_TextWidth(FNIEnv *env, jobject fontObj, jobject strObj, jint off, jint len)
{
    (void)env;
    if (!fontObj || !strObj) return 0;
    const uint8_t *font = (const uint8_t *)((jbyteArray)fontObj)->getData();
    JString *s = (JString *)strObj;
    int w = 0, sw = -1;
    for (int i = off; i < off + len; i++) {
        uint32_t c = s->getCharAt((uint32_t)i);
        const Glyph *g = glyph(font, c);
        if (g) w += g->w + 1;
        else { if (sw < 0) sw = std_width(font); w += sw + 1; }
    }
    return w;
}

jvoid NativePix_DrawText(FNIEnv *env, jobject bufObj, jobject stObj, jobject fontObj, jobject strObj, jint x, jint y)
{
    (void)env;
    Target t;
    if (!fontObj || !strObj || !target(&t, bufObj, stObj)) return;
    const uint8_t *font = (const uint8_t *)((jbyteArray)fontObj)->getData();
    JString *s = (JString *)strObj;
    int n = (int)s->getLength(), sw = -1;
    x += t.tx; y += t.ty;
    uint16_t v = t.color;
    for (int i = 0; i < n && x < t.c.x1; i++) {
        const Glyph *g = glyph(font, s->getCharAt((uint32_t)i));
        if (!g) { if (sw < 0) sw = std_width(font); x += sw + 1; continue; }
        int bit = 0;
        for (int r = 0; r < g->h; r++, bit += g->w) {
            int py = y + g->y + r;
            if (py < t.c.y0 || py >= t.c.y1) continue;
            uint16_t *row = (uint16_t *)(t.buf + 2 * py * t.w);
            for (int q = 0; q < g->w; q++) {
                int b = bit + q, px = x + q;
                if ((g->bits[b >> 3] >> (b & 7) & 1) && px >= t.c.x0 && px < t.c.x1) row[px] = v;
            }
        }
        x += g->w + 1;
    }
}

/* ---- plain primitives ---- */
#define PIX_TARGET() \
    (void)env; \
    Target t; \
    if (!target(&t, bufObj, stObj)) return; \
    uint8_t *buf = t.buf; \
    const int bufW = t.w; \
    const uint16_t c565 = t.color; \
    const Clip c = t.c

static inline void rect(uint8_t *buf, int bufW, const Clip *c, int x, int y, int w, int h, uint16_t c565)
{
    int x0 = x < c->x0 ? c->x0 : x, y0 = y < c->y0 ? c->y0 : y;
    int x1 = x + w > c->x1 ? c->x1 : x + w, y1 = y + h > c->y1 ? c->y1 : y + h;
    if (x0 >= x1) return;
    uint8_t *p = buf + 2 * (y0 * bufW + x0);
    for (; y0 < y1; y0++, p += 2 * bufW) fill16(p, x1 - x0, c565);
}

static inline void dot(uint8_t *buf, int bufW, const Clip *c, int x, int y, uint16_t c565)
{
    if (x < c->x0 || x >= c->x1 || y < c->y0 || y >= c->y1) return;
    ((uint16_t *)buf)[y * bufW + x] = c565;
}

static void line(uint8_t *buf, int bufW, const Clip *c, int x1, int y1, int x2, int y2, uint16_t c565, bool dotted)
{
    if (!dotted && y1 == y2) { rect(buf, bufW, c, x1 < x2 ? x1 : x2, y1, abs(x2 - x1) + 1, 1, c565); return; }
    if (!dotted && x1 == x2) { rect(buf, bufW, c, x1, y1 < y2 ? y1 : y2, 1, abs(y2 - y1) + 1, c565); return; }
    int dx = abs(x2 - x1), dy = -abs(y2 - y1), sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1, err = dx + dy;
    if ((x1 < c->x0 && x2 < c->x0) || (x1 >= c->x1 && x2 >= c->x1) || (y1 < c->y0 && y2 < c->y0) || (y1 >= c->y1 && y2 >= c->y1)) return;
    for (int n = 0; ; n++) {
        if (!dotted || (n & 3) < 2) dot(buf, bufW, c, x1, y1, c565);
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x1 += sx; }
        if (e2 <= dx) { err += dx; y1 += sy; }
    }
}

jvoid NativePix_FillRect(FNIEnv *env, jobject bufObj, jobject stObj, jint x, jint y, jint w, jint h)
{
    PIX_TARGET();
    if (w > 0 && h > 0) rect(buf, bufW, &c, x + t.tx, y + t.ty, w, h, c565);
}

jvoid NativePix_DrawRect(FNIEnv *env, jobject bufObj, jobject stObj, jint x, jint y, jint w, jint h)
{
    PIX_TARGET();
    if (w < 0 || h < 0) return;
    x += t.tx; y += t.ty;
    if (t.dotted) {
        line(buf, bufW, &c, x, y, x + w, y, c565, true); line(buf, bufW, &c, x, y + h, x + w, y + h, c565, true);
        line(buf, bufW, &c, x, y, x, y + h, c565, true); line(buf, bufW, &c, x + w, y, x + w, y + h, c565, true);
        return;
    }
    rect(buf, bufW, &c, x, y, w + 1, 1, c565);
    rect(buf, bufW, &c, x, y + h, w + 1, 1, c565);
    rect(buf, bufW, &c, x, y, 1, h + 1, c565);
    rect(buf, bufW, &c, x + w, y, 1, h + 1, c565);
}

jvoid NativePix_DrawLine(FNIEnv *env, jobject bufObj, jobject stObj, jint x1, jint y1, jint x2, jint y2)
{
    PIX_TARGET();
    line(buf, bufW, &c, x1 + t.tx, y1 + t.ty, x2 + t.tx, y2 + t.ty, c565, t.dotted);
}

/* MIDP angles are relative to the bounding box (45 degrees points at its corner). */
jvoid NativePix_FillArc(FNIEnv *env, jobject bufObj, jobject stObj, jint x, jint y, jint w, jint h, jint start, jint arc)
{
    PIX_TARGET();
    if (w <= 0 || h <= 0 || arc == 0) return;
    x += t.tx; y += t.ty;
    bool full = arc >= 360 || arc <= -360;
    int a0 = start, ext = arc;
    if (ext < 0) { a0 += ext; ext = -ext; }
    float s0 = (float)a0 * 0.017453293f, s1 = (float)(a0 + ext) * 0.017453293f;
    float sx = cosf(s0), sy = sinf(s0), ex = cosf(s1), ey = sinf(s1);
    int y0 = y < c.y0 ? c.y0 : y, y1 = y + h > c.y1 ? c.y1 : y + h;
    for (int py = y0; py < y1; py++) {
        float ny = (float)(2 * y + h - 2 * py - 1) / (float)h;          /* -1 .. 1, up */
        float half = 1.0f - ny * ny;
        if (half <= 0) continue;
        half = sqrtf(half) * (float)w * 0.5f;
        float mid = (float)x + (float)w * 0.5f;
        int xa = (int)floorf(mid - half + 0.5f), xb = (int)ceilf(mid + half - 0.5f) - 1;
        if (xb < xa) continue;
        if (full) { hspan(buf, bufW, &c, py, xa, xb, c565); continue; }
        if (xa < c.x0) xa = c.x0;
        if (xb >= c.x1) xb = c.x1 - 1;
        int from = -1;
        for (int px = xa; px <= xb + 1; px++) {
            bool in = false;
            if (px <= xb) {
                float nx = (float)(2 * px + 1 - 2 * x - w) / (float)w;
                float cs = sx * ny - sy * nx, ce = nx * ey - ny * ex;   /* cross(start, p), cross(p, end) */
                in = ext <= 180 ? (cs >= 0 && ce >= 0) : !(cs < 0 && ce < 0);
            }
            if (in && from < 0) from = px;
            if (!in && from >= 0) { hspan(buf, bufW, &c, py, from, px - 1, c565); from = -1; }
        }
    }
}

static void arc_outline(uint8_t *buf, int bufW, const Clip *c, int x, int y, int w, int h, int start, int arc, uint16_t c565)
{
    if (arc > 360) arc = 360;
    if (arc < -360) arc = -360;
    float rx = (float)w * 0.5f, ry = (float)h * 0.5f, mx = (float)x + rx, my = (float)y + ry;
    int n = (int)((float)(w + h) * 2.0f * (float)abs(arc) / 360.0f) + 1;
    for (int i = 0; i <= n; i++) {
        float a = ((float)start + (float)arc * (float)i / (float)n) * 0.017453293f;
        dot(buf, bufW, c, (int)floorf(mx + rx * cosf(a) + 0.5f), (int)floorf(my - ry * sinf(a) + 0.5f), c565);
    }
}

jvoid NativePix_DrawArc(FNIEnv *env, jobject bufObj, jobject stObj, jint x, jint y, jint w, jint h, jint start, jint arc)
{
    PIX_TARGET();
    if (w < 0 || h < 0 || arc == 0) return;
    x += t.tx; y += t.ty;
    arc_outline(buf, bufW, &c, x, y, w, h, start, arc, c565);
}

jvoid NativePix_RoundRect(FNIEnv *env, jobject bufObj, jobject stObj, jint x, jint y, jint w, jint h, jint aw, jint ah, jbool fill)
{
    PIX_TARGET();
    if (w < 0 || h < 0 || (fill && (w == 0 || h == 0))) return;
    x += t.tx; y += t.ty;
    if (aw < 0) aw = -aw;
    if (ah < 0) ah = -ah;
    if (aw > w) aw = w;
    if (ah > h) ah = h;
    if (!fill) {
        line(buf, bufW, &c, x + aw / 2, y, x + w - aw / 2, y, c565, false);
        line(buf, bufW, &c, x + aw / 2, y + h, x + w - aw / 2, y + h, c565, false);
        line(buf, bufW, &c, x, y + ah / 2, x, y + h - ah / 2, c565, false);
        line(buf, bufW, &c, x + w, y + ah / 2, x + w, y + h - ah / 2, c565, false);
        if (aw && ah) {
            arc_outline(buf, bufW, &c, x, y, aw, ah, 90, 90, c565);
            arc_outline(buf, bufW, &c, x + w - aw, y, aw, ah, 0, 90, c565);
            arc_outline(buf, bufW, &c, x, y + h - ah, aw, ah, 180, 90, c565);
            arc_outline(buf, bufW, &c, x + w - aw, y + h - ah, aw, ah, 270, 90, c565);
        }
        return;
    }
    float rx = (float)aw * 0.5f, ry = (float)ah * 0.5f;
    for (int j = 0; j < h; j++) {
        float d = 0;                                    /* distance into the corner zone, pixel centre */
        if ((float)j + 0.5f < ry) d = ry - ((float)j + 0.5f);
        else if ((float)j + 0.5f > (float)h - ry) d = (float)j + 0.5f - ((float)h - ry);
        int in = 0;
        if (d > 0 && ry > 0) { float k = 1.0f - (d * d) / (ry * ry); in = (int)(rx - rx * sqrtf(k > 0 ? k : 0) + 0.5f); }
        hspan(buf, bufW, &c, y + j, x + in, x + w - 1 - in, c565);
    }
}

/* The screen buffer: drawn into all the time, so in internal RAM when there is room (PSRAM is several
 * times slower for scattered writes). */
jobject NativePix_NewScreen(FNIEnv *env, jint bytes)
{
    FExec *exec = (FExec *)env;
    Flint *flint = exec->getFlint();
    JObject *o = flint->newArray(exec, flint->getByteArrayClass(exec), (uint32_t)bytes, Flint::ALLOC_FAST);
    if (o != NULL) o->clearData();
    return o;
}

#ifdef PIX_PIE
/* !pietest: the vector loops against the scalar ones. Returns the number of differences; cycles per block of 8. */
uint32_t pix_pie_test(uint32_t *copyCycles10, uint32_t *blendCycles10)
{
    static uint16_t k[8 * 5] __attribute__((aligned(16)));
    uint16_t *src = (uint16_t *)heap_caps_aligned_alloc(16, 2048, MALLOC_CAP_INTERNAL), *dst = (uint16_t *)heap_caps_aligned_alloc(16, 2048, MALLOC_CAP_INTERNAL);
    uint32_t bad = 0, seed = 1;
    auto rnd = [&]() { seed = seed * 1103515245 + 12345; return (uint16_t)(seed >> 13); };
    for (int it = 0; it < 4000; it++) {
        uint32_t a = 1 + rnd() % 14, off = rnd() % 8, blocks = 1 + rnd() % 30;
        for (int i = 0; i < 8; i++) { k[i] = (uint16_t)a; k[8 + i] = (uint16_t)(16 - a); k[16 + i] = 0xF800; k[24 + i] = 0x07E0; k[32 + i] = 0x001F; }
        for (int i = 0; i < 300; i++) { src[i] = rnd(); dst[i] = rnd(); }
        uint16_t want[240];
        bool blend = it & 1;
        for (uint32_t i = 0; i < blocks * 8; i++) want[i] = blend ? pix_blend(dst[i], src[off + i], a) : src[off + i];
        uint32_t s = pie_begin();
        if (blend) pie_blend16(dst, src + off, blocks, k); else pie_copy16(dst, src + off, blocks);
        pie_end(s);
        for (uint32_t i = 0; i < blocks * 8; i++) if (dst[i] != want[i]) bad++;
    }
    uint32_t s = pie_begin();
    uint32_t t0 = (uint32_t)esp_cpu_get_cycle_count();
    for (int i = 0; i < 100; i++) pie_copy16(dst, src + 1, 30);
    uint32_t t1 = (uint32_t)esp_cpu_get_cycle_count();
    for (int i = 0; i < 100; i++) pie_blend16(dst, src + 1, 30, k);
    uint32_t t2 = (uint32_t)esp_cpu_get_cycle_count();
    pie_end(s);
    *copyCycles10 = (t1 - t0) / 300;
    *blendCycles10 = (t2 - t1) / 300;
    heap_caps_free(src); heap_caps_free(dst);
    return bad;
}
#endif
