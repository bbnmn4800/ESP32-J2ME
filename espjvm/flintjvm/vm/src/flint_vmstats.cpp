#include <string.h>
#include "flint_vmstats.h"
#include "flint_system_api.h"

uint32_t g_vsCount[VS_COUNT];
uint64_t g_vsCycles[VS_COUNT];

static const char *const NAMES[VS_COUNT] = {
    "newObject", "newArray", "malloc", "free", "initFields", "gc", "gcFreed",
    "findMethod", "findLoader", "findClass", "lockObject", "nativeCall", "virtMiss",
    "blit", "blitPx", "blitAlphaImgs", "pxOpaqueImg", "pxRunCopy", "pxSkip", "pxBlend", "pxSingle",
};

static char *put(char *p, const char *s) { while(*s) *p++ = *s++; return p; }
static char *num(char *p, uint64_t v) {
    char t[24]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while(v);
    while(n) *p++ = t[--n];
    return p;
}

/* "[vm] <label> newObject 50000x 812us(avg 16.2) | ..." — cycles shown as microseconds @360 MHz */
void vmstats_print(const char *label) {
    char b[640];
    char *p = put(b, "[vm] ");
    p = put(p, label ? label : "");
    for(int i = 0; i < VS_COUNT; i++) {
        if(g_vsCount[i] == 0) continue;
        if(p > b + sizeof(b) - 80) break;
        p = put(p, " | "); p = put(p, NAMES[i]); p = put(p, " "); p = num(p, g_vsCount[i]); p = put(p, "x");
        if(g_vsCycles[i]) {
            uint64_t us = g_vsCycles[i] / 360;
            p = put(p, " "); p = num(p, us); p = put(p, "us");
            uint64_t avg10 = g_vsCycles[i] * 10 / 360 / g_vsCount[i];
            p = put(p, "(avg "); p = num(p, avg10 / 10); p = put(p, "."); p = num(p, avg10 % 10); p = put(p, ")");
        }
        g_vsCount[i] = 0; g_vsCycles[i] = 0;
    }
    *p++ = '\n';
    FlintAPI::System::consoleWrite((uint8_t *)b, (uint32_t)(p - b));
}
