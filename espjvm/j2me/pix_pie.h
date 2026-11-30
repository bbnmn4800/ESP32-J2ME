#pragma once
/*
 * The vector unit for short bursts. Interrupts are off meanwhile (a run of 240 pixels takes about 2 us), so
 * nothing else can get at its registers; no other code in this firmware uses the unit. (If some library
 * ever does, through FreeRTOS's lazy context switch, these must save and restore the registers.)
 */
#include <stdint.h>

#include "riscv/rv_utils.h"

#ifdef __cplusplus
extern "C" {
#endif
void pie_copy16(void *dst, const void *src, uint32_t blocks);
void pie_blend16(uint16_t *dst, const uint16_t *src, uint32_t blocks, const uint16_t *k);
void pie_fill16(void *dst, const uint16_t *pixel, uint32_t blocks);
#define PIE_CHUNK 64u       /* blocks per interrupts-off section */
#ifdef __cplusplus
}
#endif

/* The loops read up to 16 bytes past the last block of the source. That is harmless (nothing is done with them)
 * unless there is no memory any more: near the end of a megabyte, where a region could end, one block is
 * kept back. */
static inline uint32_t pie_keep(const void *src, int pixels)
{
    return (((uint32_t)src + 2 * (uint32_t)pixels) & 0xFFFFF) >= 0xFFFC0 ? 1 : 0;
}

static inline uint32_t pie_begin(void)
{
    uint32_t old;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(old) : : "memory");
    rv_utils_enable_pie();
    return old;
}

static inline void pie_end(uint32_t old)
{
    rv_utils_disable_pie();
    if (old & 8) __asm__ volatile("csrsi mstatus, 8" : : : "memory");
}
