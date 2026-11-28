#include "flint_native_pix.h"
#include "flint_array_object.h"
#include <stdlib.h>
#include <string.h>
#include "flint_vmstats.h"

/* ARGB8888 -> Flint BGR-packed big-endian RGB565 (+ 4-bit alpha plane). */
jvoid NativePix_Pack(FNIEnv *env, jobject srcObj, jint off, jint scan, jint w, jint h, jobject dstObj, jbool alpha)
{
    (void)env;
    if (!srcObj || !dstObj || w <= 0 || h <= 0) return;
    const int32_t *src = (const int32_t *)((jintArray)srcObj)->getData();
    uint32_t srcLen = ((jintArray)srcObj)->getLength();
    uint8_t *dst = (uint8_t *)((jbyteArray)dstObj)->getData();
    uint32_t n = (uint32_t)(w * h), dstLen = ((jbyteArray)dstObj)->getLength();
    if (off < 0 || (uint32_t)(off + (h - 1) * scan + w) > srcLen) return;
    if (dstLen < n * 2 + (alpha ? (n + 1) / 2 : 0)) return;
    uint8_t *ap = dst + n * 2;
    if (alpha) memset(ap, 0, (n + 1) / 2);
    uint32_t i = 0;
    for (int y = 0; y < h; y++) {
        const int32_t *row = src + off + y * scan;
        for (int x = 0; x < w; x++, i++) {
            uint32_t p = (uint32_t)row[x];
            uint32_t v = ((p & 0xF8) << 8) | ((p >> 5) & 0x07E0) | ((p >> 19) & 0x1F);   /* B high, R low */
            dst[2 * i] = (uint8_t)(v >> 8);
            dst[2 * i + 1] = (uint8_t)v;
            if (alpha) ap[i >> 1] |= (uint8_t)(((p >> 28) & 0x0F) << ((i & 1) * 4));
        }
    }
}

static inline uint32_t argb_at(const uint8_t *src, const uint8_t *ap, uint32_t i)
{
    uint32_t v = ((uint32_t)src[2 * i] << 8) | src[2 * i + 1];
    uint32_t b5 = v >> 11, g6 = (v >> 5) & 0x3F, r5 = v & 0x1F;
    uint32_t a = 0xFF;
    if (ap) a = ((ap[i >> 1] >> ((i & 1) * 4)) & 0x0F) * 17;
    return (a << 24) | (((r5 << 3) | (r5 >> 2)) << 16) | (((g6 << 2) | (g6 >> 4)) << 8) | ((b5 << 3) | (b5 >> 2));
}

jvoid NativePix_Unpack(FNIEnv *env, jobject srcObj, jint imgW, jint imgH, jbool alpha,
                       jint x, jint y, jint w, jint h, jobject dstObj, jint off, jint scan)
{
    (void)env;
    if (!srcObj || !dstObj || w <= 0 || h <= 0) return;
    if (x < 0 || y < 0 || x + w > imgW || y + h > imgH) return;
    const uint8_t *src = (const uint8_t *)((jbyteArray)srcObj)->getData();
    const uint8_t *ap = alpha ? src + imgW * imgH * 2 : NULL;
    int32_t *dst = (int32_t *)((jintArray)dstObj)->getData();
    uint32_t dstLen = ((jintArray)dstObj)->getLength();
    if (off < 0 || (uint32_t)(off + (h - 1) * scan + w) > dstLen) return;
    for (int r = 0; r < h; r++) {
        uint32_t si = (uint32_t)((y + r) * imgW + x);
        int32_t *d = dst + off + r * scan;
        for (int c = 0; c < w; c++) d[c] = (int32_t)argb_at(src, ap, si + c);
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

static inline void hspan(uint8_t *buf, int bufW, const Clip *c, int y, int xa, int xb, int c565)
{
    if (y < c->y0 || y >= c->y1) return;
    if (xa < c->x0) xa = c->x0;
    if (xb >= c->x1) xb = c->x1 - 1;
    if (xa > xb) return;
    uint8_t hi = (uint8_t)(c565 >> 8), lo = (uint8_t)c565;
    uint8_t *p = buf + 2 * (y * bufW + xa);
    for (int x = xa; x <= xb; x++) { *p++ = hi; *p++ = lo; }
}

/* Even-odd scanline fill sampled at pixel centres (same rule as the old Java version). */
static void fill_poly(uint8_t *buf, int bufW, const Clip *c, const int *xs, const int *ys, int n, int c565)
{
    int minY = ys[0], maxY = ys[0];
    for (int i = 1; i < n; i++) { if (ys[i] < minY) minY = ys[i]; if (ys[i] > maxY) maxY = ys[i]; }
    if (minY < c->y0) minY = c->y0;
    if (maxY > c->y1 - 1) maxY = c->y1 - 1;
    int stackCross[32];
    int *cross = n <= 32 ? stackCross : (int *)malloc(sizeof(int) * n);
    if (!cross) return;
    for (int y = minY; y <= maxY; y++) {
        int k = 0, sy2 = 2 * y + 1;
        for (int i = 0; i < n; i++) {
            int j = (i + 1 == n) ? 0 : i + 1;
            int ya = 2 * ys[i], yb = 2 * ys[j];
            if ((ya <= sy2 && yb > sy2) || (yb <= sy2 && ya > sy2)) {
                int xa = xs[i], xb = xs[j];
                cross[k++] = xa + (int)((int64_t)(sy2 - ya) * (xb - xa) / (yb - ya));
            }
        }
        for (int a = 1; a < k; a++) {
            int v = cross[a], b = a - 1;
            while (b >= 0 && cross[b] > v) { cross[b + 1] = cross[b]; b--; }
            cross[b + 1] = v;
        }
        for (int a = 0; a + 1 < k; a += 2) hspan(buf, bufW, c, y, cross[a], cross[a + 1], c565);
    }
    if (cross != stackCross) free(cross);
}

jvoid NativePix_FillPoly(FNIEnv *env, jobject bufObj, jint bufW, jint bufH, jint cx, jint cy, jint cw, jint ch,
                         jint tx, jint ty, jobject xsObj, jint xo, jobject ysObj, jint yo, jint n, jint c565)
{
    (void)env;
    if (!bufObj || !xsObj || !ysObj || n < 3) return;
    if ((uint32_t)(bufW * bufH * 2) > ((jbyteArray)bufObj)->getLength()) return;
    if (xo < 0 || yo < 0 || (uint32_t)(xo + n) > ((jintArray)xsObj)->getLength() || (uint32_t)(yo + n) > ((jintArray)ysObj)->getLength()) return;
    Clip c;
    if (!make_clip(&c, bufW, bufH, cx, cy, cw, ch)) return;
    const int32_t *xs = (const int32_t *)((jintArray)xsObj)->getData() + xo;
    const int32_t *ys = (const int32_t *)((jintArray)ysObj)->getData() + yo;
    int sx[32], sy[32];
    int *px = n <= 32 ? sx : (int *)malloc(sizeof(int) * n), *py = n <= 32 ? sy : (int *)malloc(sizeof(int) * n);
    if (!px || !py) { if (n > 32) { free(px); free(py); } return; }
    for (int i = 0; i < n; i++) { px[i] = xs[i] + tx; py[i] = ys[i] + ty; }
    fill_poly((uint8_t *)((jbyteArray)bufObj)->getData(), bufW, &c, px, py, n, c565);
    if (n > 32) { free(px); free(py); }
}

jvoid NativePix_FillTri(FNIEnv *env, jobject bufObj, jint bufW, jint bufH, jint cx, jint cy, jint cw, jint ch,
                        jint x1, jint y1, jint x2, jint y2, jint x3, jint y3, jint c565)
{
    (void)env;
    if (!bufObj || (uint32_t)(bufW * bufH * 2) > ((jbyteArray)bufObj)->getLength()) return;
    Clip c;
    if (!make_clip(&c, bufW, bufH, cx, cy, cw, ch)) return;
    int xs[3] = { x1, x2, x3 }, ys[3] = { y1, y2, y3 };
    fill_poly((uint8_t *)((jbyteArray)bufObj)->getData(), bufW, &c, xs, ys, 3, c565);
}

/* Region of a 565 / ARGB565 image -> target buffer at device (dx,dy), clipped, 4-bit alpha. */
jvoid NativePix_Blit(FNIEnv *env, jobject dstObj, jint dstW, jint dstH, jint cx, jint cy, jint cw, jint ch,
                     jobject srcObj, jint srcW, jint srcH, jbool alpha, jint sx, jint sy, jint sw, jint sh,
                     jint dx, jint dy)
{
    (void)env;
    if (!dstObj || !srcObj) return;
    if ((uint32_t)(dstW * dstH * 2) > ((jbyteArray)dstObj)->getLength()) return;
    VS_BEGIN(bl);
    uint32_t srcNeed = (uint32_t)(srcW * srcH * 2) + (alpha ? (uint32_t)(srcW * srcH + 1) / 2 : 0);
    if (srcNeed > ((jbyteArray)srcObj)->getLength()) return;
    /* source rect within the image */
    if (sx < 0) { dx -= sx; sw += sx; sx = 0; }
    if (sy < 0) { dy -= sy; sh += sy; sy = 0; }
    if (sx + sw > srcW) sw = srcW - sx;
    if (sy + sh > srcH) sh = srcH - sy;
    if (sw <= 0 || sh <= 0) return;
    Clip c;
    if (!make_clip(&c, dstW, dstH, cx, cy, cw, ch)) return;
    int x0 = dx < c.x0 ? c.x0 : dx, y0 = dy < c.y0 ? c.y0 : dy;
    int x1 = dx + sw > c.x1 ? c.x1 : dx + sw, y1 = dy + sh > c.y1 ? c.y1 : dy + sh;
    if (x0 >= x1 || y0 >= y1) { VS_END(VS_BLIT, bl); return; }
    VS_INC(VS_BLIT_PX, (uint32_t)((x1 - x0) * (y1 - y0)));
    if (alpha) VS_INC(VS_BLIT_ALPHA, 1);
    const uint8_t *src = (const uint8_t *)((jbyteArray)srcObj)->getData();
    const uint8_t *ap = alpha ? src + srcW * srcH * 2 : NULL;
    uint8_t *dst = (uint8_t *)((jbyteArray)dstObj)->getData();
    int n = x1 - x0;
    for (int y = y0; y < y1; y++) {
        uint32_t si = (uint32_t)((sy + y - dy) * srcW + sx + x0 - dx);
        uint8_t *d = dst + 2 * (y * dstW + x0);
        const uint8_t *s = src + 2 * si;
        if (!ap) { memcpy(d, s, (size_t)n * 2); VS_INC(VS_PX_COPY, n); continue; }
        /* Runs: copy opaque spans with memcpy, skip transparent ones (two pixels per alpha byte
         * when aligned), blend only the partially transparent pixels. */
        int i = 0;
        while (i < n) {
            uint32_t k = si + (uint32_t)i;
            if (!(k & 1) && i + 1 < n) {
                uint8_t ab = ap[k >> 1];
                if (ab == 0x00) { i += 2; VS_INC(VS_PX_SKIP, 2); continue; }
                if (ab == 0xFF) {
                    int j = i + 2;
                    while (j + 1 < n && ap[(si + (uint32_t)j) >> 1] == 0xFF) j += 2;
                    if (j < n && ((ap[(si + (uint32_t)j) >> 1] & 0x0F) == 0x0F)) j++;
                    memcpy(d + 2 * i, s + 2 * i, (size_t)(j - i) * 2);
                    VS_INC(VS_PX_RUN, j - i);
                    i = j;
                    continue;
                }
            }
            uint32_t a = (ap[k >> 1] >> ((k & 1) * 4)) & 0x0F;
            if (a == 15) { d[2 * i] = s[2 * i]; d[2 * i + 1] = s[2 * i + 1]; VS_INC(VS_PX_ONE, 1); }
            else if (!a) VS_INC(VS_PX_SKIP, 1);
            else {
                VS_INC(VS_PX_BLEND, 1);
                uint32_t fg = ((uint32_t)s[2 * i] << 8) | s[2 * i + 1], bg = ((uint32_t)d[2 * i] << 8) | d[2 * i + 1];
                fg = (fg | (fg << 16)) & 0x07E0F81F;
                bg = (bg | (bg << 16)) & 0x07E0F81F;
                bg += ((fg - bg) * a) >> 4;
                bg &= 0x07E0F81F;
                bg |= bg >> 16;
                d[2 * i] = (uint8_t)(bg >> 8); d[2 * i + 1] = (uint8_t)bg;
            }
            i++;
        }
    }
    VS_END(VS_BLIT, bl);
}
