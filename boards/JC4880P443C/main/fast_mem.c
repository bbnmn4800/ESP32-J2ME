/*
 * memcpy / memmove / memset.
 *
 * The ROM's versions work byte by byte (3.5 cycles per byte, even within internal RAM), and everything
 * that moves pixels, arrays, strings, file data or frames goes through them. ESP-IDF's replacement
 * (CONFIG_LIBC_OPTIMIZED_MISALIGNED_ACCESS) relies on misaligned accesses and does not boot on this chip
 * revision. These work in words and never access memory misaligned. Hooked in with --wrap.
 */
#include <stddef.h>
#include <stdint.h>

#include "esp_attr.h"

#define PLAIN __attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))

void *__wrap_memcpy(void *restrict dst, const void *restrict src, size_t n);
void *__wrap_memmove(void *dst, const void *src, size_t n);
void *__wrap_memset(void *dst, int c, size_t n);

/* Ascending copy; also right for overlapping blocks with dst < src: every word is read before it is written. */
static inline __attribute__((always_inline)) void copy_up(uint8_t *d, const uint8_t *s, size_t n)
{
    if (n >= 12) {
        while ((uintptr_t)d & 3) { *d++ = *s++; n--; }
        uint32_t *dw = (uint32_t *)d;
        uint32_t off = (uintptr_t)s & 3;
        if (off == 0) {
            const uint32_t *sw = (const uint32_t *)s;
            while (n >= 32) {
                uint32_t a = sw[0], b = sw[1], c = sw[2], e = sw[3], f = sw[4], g = sw[5], h = sw[6], i = sw[7];
                sw += 8; n -= 32;
                dw[0] = a; dw[1] = b; dw[2] = c; dw[3] = e; dw[4] = f; dw[5] = g; dw[6] = h; dw[7] = i;
                dw += 8;
            }
            while (n >= 4) { *dw++ = *sw++; n -= 4; }
            s = (const uint8_t *)sw;
        } else {
            /* whole words of the source, shifted together (reads only words that hold bytes to be copied) */
            const uint32_t *sw = (const uint32_t *)(s - off);
            uint32_t r = off * 8, l = 32 - r, w = *sw++;
            while (n >= 16 + 4) {
                uint32_t a = sw[0], b = sw[1], c = sw[2], e = sw[3];
                sw += 4; n -= 16;
                dw[0] = (w >> r) | (a << l);
                dw[1] = (a >> r) | (b << l);
                dw[2] = (b >> r) | (c << l);
                dw[3] = (c >> r) | (e << l);
                w = e;
                dw += 4;
            }
            while (n >= 8) {
                uint32_t a = *sw++;
                *dw++ = (w >> r) | (a << l);
                w = a;
                n -= 4;
            }
            s = (const uint8_t *)sw - 4 + off;
        }
        d = (uint8_t *)dw;
    }
    while (n--) *d++ = *s++;
}

IRAM_ATTR PLAIN void *__wrap_memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    copy_up(dst, src, n);
    return dst;
}

IRAM_ATTR PLAIN void *__wrap_memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d <= s || d >= s + n) {
        /* (dst close below src: the shifted loop reads up to 4 words ahead, never behind what it wrote) */
        copy_up(d, s, n);
        return dst;
    }
    d += n; s += n;                                         /* descending */
    if (n >= 12 && (((uintptr_t)d ^ (uintptr_t)s) & 3) == 0) {
        while ((uintptr_t)d & 3) { *--d = *--s; n--; }
        uint32_t *dw = (uint32_t *)d;
        const uint32_t *sw = (const uint32_t *)s;
        while (n >= 16) {
            uint32_t a = sw[-1], b = sw[-2], c = sw[-3], e = sw[-4];
            sw -= 4; n -= 16;
            dw[-1] = a; dw[-2] = b; dw[-3] = c; dw[-4] = e;
            dw -= 4;
        }
        while (n >= 4) { *--dw = *--sw; n -= 4; }
        d = (uint8_t *)dw; s = (const uint8_t *)sw;
    } else if (n >= 12) {
        while ((uintptr_t)d & 3) { *--d = *--s; n--; }
        uint32_t *dw = (uint32_t *)d;
        uint32_t off = (uintptr_t)s & 3;
        const uint32_t *sw = (const uint32_t *)(s - off);
        uint32_t r = off * 8, l = 32 - r, w = *sw;          /* holds the last `off` bytes of what is left */
        while (n >= 8) {
            uint32_t a = *--sw;
            *--dw = (a >> r) | (w << l);
            w = a;
            n -= 4;
        }
        d = (uint8_t *)dw; s = (const uint8_t *)sw + off;
    }
    while (n--) *--d = *--s;
    return dst;
}

IRAM_ATTR PLAIN void *__wrap_memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    uint32_t v = (uint8_t)c;
    if (n >= 12) {
        v |= v << 8;
        v |= v << 16;
        while ((uintptr_t)d & 3) { *d++ = (uint8_t)v; n--; }
        uint32_t *w = (uint32_t *)d;
        while (n >= 32) {
            w[0] = v; w[1] = v; w[2] = v; w[3] = v; w[4] = v; w[5] = v; w[6] = v; w[7] = v;
            w += 8; n -= 32;
        }
        while (n >= 4) { *w++ = v; n -= 4; }
        d = (uint8_t *)w;
    }
    while (n--) *d++ = (uint8_t)v;
    return dst;
}
