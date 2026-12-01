#include "j2me_replay.h"
#include "flint_jit.h"
#include "flint_system_api.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <string.h>

extern int64_t (*flintTimeHook)(void);          /* flint_native_system.cpp: microseconds */

#define MAX_KEYS 48
static struct { int key; uint32_t from, to; } s_keys[MAX_KEYS];
static int s_nKeys;
static bool s_on;
static volatile uint32_t s_frame;               /* frames presented so far */
static uint32_t s_end, s_shotAt, s_calls, s_spin;
static uint32_t *s_crc;
static uint8_t *s_copy;
static bool s_haveShot;

/* 33 ms per frame. A program that waits for time to pass without drawing would wait forever, so the
 * clock also creeps forward when the thread that draws reads it very often within one frame. (Only that
 * thread: how often others run depends on the real time.) */
static TaskHandle_t s_task;
static int64_t now_us(void)
{
    if ((s_task == NULL || xTaskGetCurrentTaskHandle() == s_task) && ++s_calls > 100) s_spin++;
    return (100000 + (int64_t)s_frame * 33 + s_spin) * 1000;
}

void j2me_replay_start(const char *s)
{
    char *e;
    long jit = strtol(s, &e, 10);
    if (jit <= 0) FJit::enabled = false; else FJit::threshold = (uint16_t)(jit > 60000 ? 60000 : jit);
    s_end = (uint32_t)strtol(e, &e, 10);
    s_shotAt = (uint32_t)strtol(e, &e, 10);
    if (s_end > 20000) s_end = 20000;
    while (*e && s_nKeys < MAX_KEYS) {
        while (*e == ' ') e++;
        if (!*e) break;
        int key = (unsigned char)*e++;
        if (key == 'L') key = -6; else if (key == 'R') key = -7; else if (key == 'F') key = -5;
        if (*e != '@') break;
        uint32_t from = (uint32_t)strtol(e + 1, &e, 10), n = 4;
        if (*e == '+') n = (uint32_t)strtol(e + 1, &e, 10);
        s_keys[s_nKeys].key = key; s_keys[s_nKeys].from = from; s_keys[s_nKeys++].to = from + n;
    }
    s_crc = (uint32_t *)heap_caps_calloc(s_end + 1, 4, MALLOC_CAP_SPIRAM);
    if (s_crc == NULL) return;
    s_on = true;
    flintTimeHook = now_us;
}

bool j2me_replay_on(void) { return s_on; }

void j2me_replay_frame(const uint8_t *fb, int w, int h)
{
    if (!s_on) return;
    s_task = xTaskGetCurrentTaskHandle();
    uint32_t n = (uint32_t)(w * h * 2);
    if (s_frame < s_end) s_crc[s_frame] = esp_rom_crc32_le(0, fb, n);
    if (s_frame == s_shotAt && s_shotAt != 0) {
        if (s_copy == NULL) s_copy = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
        if (s_copy != NULL) { memcpy(s_copy, fb, n); s_haveShot = true; }
    }
    if (s_frame == s_end) FlintAPI::System::consoleWrite((uint8_t *)"[replay] end\n", 13);
    s_calls = 0;
    s_frame++;
}

int j2me_replay_key(void)
{
    uint32_t f = s_frame;
    for (int k = 0; k < s_nKeys; k++) if (f >= s_keys[k].from && f < s_keys[k].to) return s_keys[k].key;
    return -1;
}

const uint8_t *j2me_replay_shot(void) { return s_haveShot ? s_copy : NULL; }

/* "#R <first frame> <sum of the line's bytes> <8 checksums in hex>" */
void j2me_replay_dump(void (*line)(const char *))
{
    static const char hex[] = "0123456789abcdef";
    uint32_t n = s_frame < s_end ? s_frame : s_end;
    for (uint32_t f = 0; s_on && f < n; f += 8) {
        char b[120], *p = b;
        memcpy(p, "#R ", 3); p += 3;
        for (int k = 12; k >= 0; k -= 4) *p++ = hex[(f >> k) & 15];
        unsigned sum = 0;
        char *body = p + 6;
        char *q = body;
        for (uint32_t i = f; i < f + 8 && i < n; i++) { *q++ = ' '; for (int k = 28; k >= 0; k -= 4) *q++ = hex[(s_crc[i] >> k) & 15]; }
        for (char *c = body; c < q; c++) sum += (unsigned char)*c;
        *p++ = ' ';
        for (int k = 12; k >= 0; k -= 4) *p++ = hex[(sum >> k) & 15];
        *p++ = ' ';
        *q++ = '\n'; *q = 0;
        line(b);
    }
    line("#REND\n");
}
