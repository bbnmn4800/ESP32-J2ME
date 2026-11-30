/*
 * Cycle profiler: a timer interrupt on each core records the interrupted program counter. The samples go to
 * the PC (tools/dev/cprof.py), which maps them to C++ functions (ELF symbols) and to JIT-compiled Java
 * methods (!jit map). Cost while running: ~2000 interrupts/s per core, well under 1 %. RISC-V boards only.
 */
#include "j2me_cprof.h"

#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ARCH_RISCV

#include <string.h>
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"

#define WORDS       8                       /* per sample: pc, ra, then code addresses found on the stack */
#define MAX_SAMPLES 24000
#define PERIOD_US   487                     /* not a divisor of any tick, to avoid beating */

static uint32_t *s_buf[2];
static volatile uint32_t s_n[2];
static gptimer_handle_t s_timer[2];
static volatile bool s_run;

extern "C" int _instruction_reserved_start, _instruction_reserved_end;

static bool IRAM_ATTR on_alarm(gptimer_handle_t t, const gptimer_alarm_event_data_t *e, void *arg)
{
    (void)t; (void)e;
    int core = (int)(intptr_t)arg;
    uint32_t n = s_n[core];
    if (s_run && n < MAX_SAMPLES) {
        uint32_t *o = &s_buf[core][n * WORDS];
        /* rtos_int_enter() saved the interrupted context on the task's stack and that address in the TCB */
        const uint32_t *frame = *(const uint32_t *const *)xTaskGetCurrentTaskHandleForCore(core);   /* RvExcFrame */
        o[0] = frame[0];                    /* mepc */
        o[1] = frame[1];                    /* ra */
        const uint32_t *sp = (const uint32_t *)frame[2];
        int k = 2;
        for (int i = 0; i < 96 && k < WORDS && ((uint32_t)sp & 3) == 0; i++) {
            uint32_t v = sp[i];
            if ((v >= (uint32_t)&_instruction_reserved_start && v < (uint32_t)&_instruction_reserved_end) || (v >= 0x4FF00000 && v < 0x4FF10000)) o[k++] = v;
        }
        while (k < WORDS) o[k++] = 0;
        s_n[core] = n + 1;
    }
    return false;
}

static void arm_task(void *arg)             /* runs pinned: the interrupt is allocated on this core */
{
    int core = (int)(intptr_t)arg;
    gptimer_config_t cfg = {};
    cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    cfg.direction = GPTIMER_COUNT_UP;
    cfg.resolution_hz = 1000000;
    cfg.intr_priority = 3;
    if (gptimer_new_timer(&cfg, &s_timer[core]) == ESP_OK) {
        gptimer_event_callbacks_t cbs = {};
        cbs.on_alarm = on_alarm;
        gptimer_register_event_callbacks(s_timer[core], &cbs, (void *)(intptr_t)core);
        gptimer_alarm_config_t al = {};
        al.alarm_count = PERIOD_US;
        al.flags.auto_reload_on_alarm = true;
        gptimer_set_alarm_action(s_timer[core], &al);
        gptimer_enable(s_timer[core]);
        gptimer_start(s_timer[core]);
    }
    vTaskDelete(NULL);
}

bool j2me_cprof_start(void)
{
    for (int c = 0; c < 2; c++) {
        if (!s_buf[c]) s_buf[c] = (uint32_t *)heap_caps_malloc(MAX_SAMPLES * WORDS * 4, MALLOC_CAP_SPIRAM);
        if (!s_buf[c]) return false;
        s_n[c] = 0;
    }
    s_run = true;
    for (int c = 0; c < 2; c++)
        if (!s_timer[c]) xTaskCreatePinnedToCore(arm_task, "cprof", 4096, (void *)(intptr_t)c, 5, NULL, c);
    return true;
}

void j2me_cprof_stop(void)
{
    s_run = false;
    vTaskDelay(pdMS_TO_TICKS(5));
    for (int c = 0; c < 2; c++) if (s_timer[c]) {
        gptimer_stop(s_timer[c]);
        gptimer_disable(s_timer[c]);
        gptimer_del_timer(s_timer[c]);
        s_timer[c] = NULL;
    }
}

uint32_t j2me_cprof_count(int core) { return s_n[core] * WORDS; }       /* words */
const uint32_t *j2me_cprof_samples(int core) { return s_buf[core]; }

#else

bool j2me_cprof_start(void) { return false; }
void j2me_cprof_stop(void) { }
uint32_t j2me_cprof_count(int core) { (void)core; return 0; }
const uint32_t *j2me_cprof_samples(int core) { (void)core; return 0; }

#endif
