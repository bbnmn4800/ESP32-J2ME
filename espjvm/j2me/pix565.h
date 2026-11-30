#ifndef PIX565_H
#define PIX565_H

#include <stdint.h>

/* Pixel format of every image and screen buffer in memory, one 16-bit halfword per pixel.
 *   PIX565_NATIVE (boards whose panel takes it, e.g. the P4's DPI panel): RGB565, CPU byte order.
 *   otherwise: big-endian BGR565, what the ESP32-S3 board's panel takes.
 * "mem" = the halfword as stored; "val" = in a form where the three colour fields are contiguous
 * (R or B in the high bits, G in the middle), as blending needs. */
#ifdef PIX565_NATIVE
static inline uint16_t pix_mem(uint32_t rgb) { return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F)); }
static inline uint32_t pix_val(uint16_t mem) { return mem; }
static inline uint16_t pix_from_val(uint32_t val) { return (uint16_t)val; }
static inline uint32_t pix_rgb(uint16_t mem)
{
    uint32_t r = mem >> 11, g = (mem >> 5) & 0x3F, b = mem & 0x1F;
    return (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
}
#else
static inline uint16_t pix_swap(uint32_t v) { return (uint16_t)((v << 8) | ((v >> 8) & 0xFF)); }
static inline uint16_t pix_mem(uint32_t rgb) { return pix_swap(((rgb & 0xF8) << 8) | ((rgb >> 5) & 0x07E0) | ((rgb >> 19) & 0x1F)); }
static inline uint32_t pix_val(uint16_t mem) { return pix_swap(mem); }
static inline uint16_t pix_from_val(uint32_t val) { return pix_swap(val); }
static inline uint32_t pix_rgb(uint16_t mem)
{
    uint32_t v = pix_swap(mem), b = v >> 11, g = (v >> 5) & 0x3F, r = v & 0x1F;
    return (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
}
#endif

/* bg + (fg - bg) * a / 16, a = 1..14 */
static inline uint16_t pix_blend(uint16_t bgMem, uint16_t fgMem, uint32_t a)
{
    uint32_t fg = pix_val(fgMem), bg = pix_val(bgMem);
    fg = (fg | (fg << 16)) & 0x07E0F81F;
    bg = (bg | (bg << 16)) & 0x07E0F81F;
    bg += ((fg - bg) * a) >> 4;
    bg &= 0x07E0F81F;
    return pix_from_val(bg | (bg >> 16));
}

#ifdef PIX565_NATIVE
/* The same for two pixels in one word: the six colour fields are split over two words with gaps. */
static inline uint32_t pix_blend2(uint32_t bg, uint32_t fg, uint32_t a)
{
    uint32_t b0 = bg & 0x07E0F81F, b1 = (bg >> 5) & 0x07C0F83F;
    uint32_t f0 = fg & 0x07E0F81F, f1 = (fg >> 5) & 0x07C0F83F;
    b0 = (b0 + (((f0 - b0) * a) >> 4)) & 0x07E0F81F;
    b1 = (b1 + (((f1 - b1) * a) >> 4)) & 0x07C0F83F;
    return b0 | (b1 << 5);
}
#endif

#endif
