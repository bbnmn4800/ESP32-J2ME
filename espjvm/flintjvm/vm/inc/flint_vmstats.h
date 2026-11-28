#ifndef __FLINT_VMSTATS_H
#define __FLINT_VMSTATS_H

/* Lightweight VM counters (calls + CPU cycles) for performance work. Printed and reset with
 * vmstats_print() (serial console "!vmstat", or board.Sys.vmstat() from Java).
 * Cost: one cycle-counter read at each end of an instrumented section. */

#include <stdint.h>
#include "esp_cpu.h"

enum {
    VS_NEWOBJ, VS_NEWARR, VS_MALLOC, VS_FREE, VS_INITFIELDS, VS_GC, VS_GC_FREED,
    VS_FINDMETHOD, VS_FINDLOADER, VS_FINDCLASS, VS_LOCKOBJ, VS_NATIVE, VS_INVOKE_VIRT_MISS,
    VS_BLIT, VS_BLIT_PX, VS_BLIT_ALPHA, VS_PX_COPY, VS_PX_RUN, VS_PX_SKIP, VS_PX_BLEND, VS_PX_ONE,
    VS_COUNT
};

extern uint32_t g_vsCount[VS_COUNT];
extern uint64_t g_vsCycles[VS_COUNT];

static inline uint32_t vs_now(void) { return (uint32_t)esp_cpu_get_cycle_count(); }

#define VS_BEGIN(name)  uint32_t __vs_##name = vs_now()
#define VS_END(id, name) do { g_vsCycles[id] += vs_now() - __vs_##name; g_vsCount[id]++; } while(0)
#define VS_INC(id, n)   (g_vsCount[id] += (n))

void vmstats_print(const char *label);

#endif /* __FLINT_VMSTATS_H */
