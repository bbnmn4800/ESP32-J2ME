/*
 * Serial console control — see j2me_console.h for the command list.
 * Runs in the USB-Serial-JTAG receive task (commands) plus a small key-script task.
 */
#include "j2me_console.h"
#include "j2me_boot.h"

#include <stdlib.h>
#include <string.h>

#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_cpu.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include "flint.h"
#include "flint_system_api.h"
#include "flint_vmstats.h"

using namespace FlintAPI::IO;

static void out(const char *s) { FlintAPI::System::consoleWrite((uint8_t *)s, (uint32_t)strlen(s)); }

/* Blocking write (console task only): screenshots must not be dropped. */
static void out_blocking(const char *s, uint32_t n)
{
    while (n) {
        int w = usb_serial_jtag_write_bytes(s, n, pdMS_TO_TICKS(200));
        if (w <= 0) return;                         /* host not reading: give up */
        s += w; n -= (uint32_t)w;
    }
}

static char *put_int(char *p, int v)
{
    char t[12]; int n = 0; unsigned u = v < 0 ? (unsigned)-v : (unsigned)v;
    if (v < 0) *p++ = '-';
    do { t[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (n) *p++ = t[--n];
    return p;
}

/* ------------------------------------------------------------------------------------------ */
/* Key injection                                                                               */
typedef struct { int key; int holdMs; int gapMs; } Step;     /* key == 0x7FFF: wait only */

static volatile int s_key = -1;
static QueueHandle_t s_steps;

int j2me_console_key(void) { return s_key; }

static void key_task(void *arg)
{
    (void)arg;
    Step st;
    for (;;) {
        if (xQueueReceive(s_steps, &st, portMAX_DELAY) != pdTRUE) continue;
        if (st.key != 0x7FFF) {
            s_key = st.key;
            vTaskDelay(pdMS_TO_TICKS(st.holdMs > 0 ? st.holdMs : 1));
            s_key = -1;
        }
        if (st.gapMs > 0) vTaskDelay(pdMS_TO_TICKS(st.gapMs));
    }
}

static void enqueue(int key, int hold, int gap)
{
    if (!s_steps) {
        s_steps = xQueueCreate(64, sizeof(Step));
        xTaskCreatePinnedToCore(key_task, "j2me_keys", 3072, NULL, 4, NULL, 1);
    }
    Step st = { key, hold, gap };
    xQueueSend(s_steps, &st, 0);
}

static int parse_key(const char *t)
{
    if (!t || !*t) return -1000;
    if (!strcasecmp(t, "up")) return '2';
    if (!strcasecmp(t, "down")) return '8';
    if (!strcasecmp(t, "left")) return '4';
    if (!strcasecmp(t, "right")) return '6';
    if (!strcasecmp(t, "fire") || !strcasecmp(t, "ok")) return '5';
    if (!strcasecmp(t, "L") || !strcasecmp(t, "SL")) return -6;
    if (!strcasecmp(t, "R") || !strcasecmp(t, "SR")) return -7;
    if (!strcasecmp(t, "F")) return -5;
    if (t[1] == 0 && ((t[0] >= '0' && t[0] <= '9') || t[0] == '*' || t[0] == '#')) return t[0];
    if (t[0] == '-' || (t[0] >= '0' && t[0] <= '9')) return atoi(t);   /* raw key code */
    return -1000;
}

/* ------------------------------------------------------------------------------------------ */
/* Screenshot                                                                                  */
static const uint8_t *volatile s_fb;
static volatile int s_fbW, s_fbH;

void j2me_console_set_fb(const uint8_t *fb, int w, int h) { s_fb = fb; s_fbW = w; s_fbH = h; }

static void shot(void)
{
    const uint8_t *fb = s_fb;
    int w = s_fbW, h = s_fbH;
    if (!fb || w <= 0 || h <= 0) { out("[shot] no frame yet\n"); return; }
    uint32_t n = (uint32_t)(w * h * 2);
    uint8_t *copy = (uint8_t *)malloc(n);          /* consistent snapshot, the game keeps drawing */
    if (!copy) { out("[shot] out of memory\n"); return; }
    memcpy(copy, fb, n);
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[160];
    char *p = line;
    memcpy(p, "\n#SHOT ", 7); p += 7;
    p = put_int(p, w); *p++ = ' '; p = put_int(p, h); *p++ = ' '; p = put_int(p, (int)n); *p++ = '\n';
    out_blocking(line, (uint32_t)(p - line));
    /* lines: "#S <seq> <sum16> <base64 of 96 bytes>" */
    int seq = 0;
    for (uint32_t off = 0; off < n; off += 96, seq++) {
        uint32_t len = n - off < 96 ? n - off : 96;
        const uint8_t *s = copy + off;
        unsigned sum = 0;
        for (uint32_t i = 0; i < len; i++) sum += s[i];
        p = line;
        *p++ = '#'; *p++ = 'S'; *p++ = ' ';
        p = put_int(p, seq); *p++ = ' '; p = put_int(p, (int)(sum & 0xFFFF)); *p++ = ' ';
        for (uint32_t i = 0; i < len; i += 3) {
            uint32_t v = (uint32_t)s[i] << 16;
            if (i + 1 < len) v |= (uint32_t)s[i + 1] << 8;
            if (i + 2 < len) v |= s[i + 2];
            *p++ = b64[(v >> 18) & 63];
            *p++ = b64[(v >> 12) & 63];
            *p++ = i + 1 < len ? b64[(v >> 6) & 63] : '=';
            *p++ = i + 2 < len ? b64[v & 63] : '=';
        }
        *p++ = '\n';
        out_blocking(line, (uint32_t)(p - line));
    }
    out_blocking("#SHOTEND\n", 9);
    free(copy);
}

/* ------------------------------------------------------------------------------------------ */
/* Profiler level (persisted, so it survives the restart into a game)                          */
static int s_prof = -1;

int j2me_console_prof_level(void)
{
    if (s_prof < 0) {
        nvs_handle_t h;
        int8_t v = 0;
        if (nvs_open("j2me", NVS_READONLY, &h) == ESP_OK) { nvs_get_i8(h, "prof", &v); nvs_close(h); }
        s_prof = v;
    }
    return s_prof;
}

static void set_prof(int v)
{
    s_prof = v;
    nvs_handle_t h;
    if (nvs_open("j2me", NVS_READWRITE, &h) == ESP_OK) { nvs_set_i8(h, "prof", (int8_t)v); nvs_commit(h); nvs_close(h); }
}

/* ------------------------------------------------------------------------------------------ */
/* Game lookup for !launch <name>                                                              */
static bool icontains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++)
        if (strncasecmp(hay, needle, n) == 0) return true;
    return false;
}

static bool find_jar(const char *dir, const char *needle, char *out, size_t cap)
{
    DirHandle d = opendir(dir);
    if (!d) return false;
    FileInfo fi;
    bool found = false;
    while (!found && readdir(d, &fi) == FILE_RESULT_OK && fi.name[0]) {
        size_t l = strlen(fi.name);
        if (l > 4 && strcasecmp(fi.name + l - 4, ".jar") == 0 && icontains(fi.name, needle)) {
            size_t dl = strlen(dir);
            if (dl + 1 + l + 1 <= cap) {
                memcpy(out, dir, dl);
                out[dl] = '/';
                memcpy(out + dl + 1, fi.name, l + 1);
                found = true;
            }
        }
    }
    closedir(d);
    return found;
}

/* ------------------------------------------------------------------------------------------ */
/* Raw copy throughput, to tell memory-bound from loop-bound blits. */
static void blitbench(void)
{
    const int W = 240, H = 320, SW = 64, SH = 64;
    for (int mode = 0; mode < 4; mode++) {
        uint32_t dcap = (mode & 1) ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM;
        uint32_t scap = (mode & 2) ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM;
        uint8_t *dst = (uint8_t *)heap_caps_malloc(W * H * 2, dcap | MALLOC_CAP_8BIT);
        uint8_t *src = (uint8_t *)heap_caps_malloc(SW * SH * 2, scap | MALLOC_CAP_8BIT);
        if (!dst || !src) { out("[blitbench] alloc failed\n"); free(dst); free(src); return; }
        memset(src, 0x5A, SW * SH * 2);
        uint32_t t0 = (uint32_t)esp_cpu_get_cycle_count();
        for (int k = 0; k < 200; k++) {
            int dx = (k * 37) % (W - SW), dy = (k * 53) % (H - SH);
            for (int y = 0; y < SH; y++) memcpy(dst + 2 * ((dy + y) * W + dx), src + 2 * y * SW, SW * 2);
        }
        uint32_t c1 = (uint32_t)esp_cpu_get_cycle_count() - t0;
        /* byte-wise copy loop (what a naive per-pixel loop costs) */
        t0 = (uint32_t)esp_cpu_get_cycle_count();
        for (int k = 0; k < 200; k++) {
            int dx = (k * 37) % (W - SW), dy = (k * 53) % (H - SH);
            for (int y = 0; y < SH; y++) {
                uint8_t *d = dst + 2 * ((dy + y) * W + dx); const uint8_t *q = src + 2 * y * SW;
                for (int x = 0; x < SW * 2; x++) d[x] = q[x];
            }
        }
        uint32_t c2 = (uint32_t)esp_cpu_get_cycle_count() - t0;
        /* alpha blend loop (same math as the native blit, alpha 8/15) */
        t0 = (uint32_t)esp_cpu_get_cycle_count();
        for (int k = 0; k < 200; k++) {
            int dx = (k * 37) % (W - SW), dy = (k * 53) % (H - SH);
            for (int y = 0; y < SH; y++) {
                uint8_t *d = dst + 2 * ((dy + y) * W + dx); const uint8_t *q = src + 2 * y * SW;
                for (int x = 0; x < SW; x++) {
                    uint32_t fg = ((uint32_t)q[2 * x] << 8) | q[2 * x + 1], bg = ((uint32_t)d[2 * x] << 8) | d[2 * x + 1];
                    fg = (fg | (fg << 16)) & 0x07E0F81F;
                    bg = (bg | (bg << 16)) & 0x07E0F81F;
                    bg += ((fg - bg) * 8) >> 4;
                    bg &= 0x07E0F81F;
                    bg |= bg >> 16;
                    d[2 * x] = (uint8_t)(bg >> 8); d[2 * x + 1] = (uint8_t)bg;
                }
            }
        }
        uint32_t c3 = (uint32_t)esp_cpu_get_cycle_count() - t0;
        char b[160], *p = b;
        const char *a = "[blitbench] dst "; while (*a) *p++ = *a++;
        a = (mode & 1) ? "IRAM" : "PSRAM"; while (*a) *p++ = *a++;
        a = " src "; while (*a) *p++ = *a++;
        a = (mode & 2) ? "IRAM" : "PSRAM"; while (*a) *p++ = *a++;
        a = ": memcpy cyc/px x10 = "; while (*a) *p++ = *a++;
        p = put_int(p, (int)((uint64_t)c1 * 10 / (200 * SW * SH)));
        a = ", byte loop cyc/px x10 = "; while (*a) *p++ = *a++;
        p = put_int(p, (int)((uint64_t)c2 * 10 / (200 * SW * SH)));
        a = ", blend x10 = "; while (*a) *p++ = *a++;
        p = put_int(p, (int)((uint64_t)c3 * 10 / (200 * SW * SH)));
        *p++ = '\n'; *p = 0;
        out(b);
        heap_caps_free(dst); heap_caps_free(src);
    }
}

static void help(void)
{
    out("[console] commands: !launch <name|path>  !menu  !bench  !tap <key> [ms]  !hold <key> <ms>\n"
        "[console]   !seq <key|key:ms|wMS>...  !shot  !prof <0|1|2>  !dump  !mem  !vmstat\n"
        "[console]   keys: 0-9 * # L R F up down left right fire\n");
}

static void command(char *line)
{
    char *argv[24];
    int argc = 0;
    for (char *t = strtok(line, " \t\r"); t && argc < 24; t = strtok(NULL, " \t\r")) argv[argc++] = t;
    if (argc == 0) return;
    const char *c = argv[0] + 1;                  /* skip '!' */

    if (!strcmp(c, "help")) help();
    else if (!strcmp(c, "tap") || !strcmp(c, "hold")) {
        int k = argc > 1 ? parse_key(argv[1]) : -1000;
        int ms = argc > 2 ? atoi(argv[2]) : 200;
        if (k == -1000) { out("[console] bad key\n"); return; }
        enqueue(k, ms, 150);
        out("[console] ok\n");
    }
    else if (!strcmp(c, "seq")) {
        for (int i = 1; i < argc; i++) {
            char *t = argv[i];
            if ((t[0] == 'w' || t[0] == 'W') && t[1] >= '0' && t[1] <= '9') { enqueue(0x7FFF, 0, atoi(t + 1)); continue; }
            int ms = 200;
            char *colon = strchr(t, ':');
            if (colon) { *colon = 0; ms = atoi(colon + 1); }
            int k = parse_key(t);
            if (k == -1000) { out("[console] bad key in seq\n"); return; }
            enqueue(k, ms, 200);
        }
        out("[console] ok\n");
    }
    else if (!strcmp(c, "shot")) shot();
    else if (!strcmp(c, "prof")) {
        int v = argc > 1 ? atoi(argv[1]) : 1;
        set_prof(v < 0 ? 0 : v > 2 ? 2 : v);
        out("[console] prof level set\n");
    }
    else if (!strcmp(c, "vmstat")) vmstats_print("console");
    else if (!strcmp(c, "blitbench")) blitbench();
    else if (!strcmp(c, "dump")) { Flint *f = j2me_boot_flint(); if (f) f->dumpThreads(); }
    else if (!strcmp(c, "mem")) {
        char b[160], *p = b;
        const char *a = "[mem] internal free ";
        while (*a) *p++ = *a++;
        p = put_int(p, (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        a = " (largest "; while (*a) *p++ = *a++;
        p = put_int(p, (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        a = "), psram free "; while (*a) *p++ = *a++;
        p = put_int(p, (int)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        *p++ = '\n'; *p = 0;
        out(b);
    }
    else if (!strcmp(c, "menu")) j2me_boot_request(NULL);
    else if (!strcmp(c, "bench")) j2me_boot_request("bench");
    else if (!strcmp(c, "launch")) {
        if (argc < 2) { out("[console] usage: !launch <name|path>\n"); return; }
        const char *what = argv[1];
        char path[FILE_NAME_BUFF_SIZE];
        if (strchr(what, ':') || what[0] == '/') { j2me_boot_request(what); return; }
        const char *root = j2me_boot_sd_root();
        if (!root || !*root) { out("[console] no SD card\n"); return; }
        char dir[16];
        size_t rl = strlen(root);
        memcpy(dir, root, rl - 1); dir[rl - 1] = 0;           /* "1:" */
        char games[24];
        memcpy(games, root, rl); memcpy(games + rl, "games", 6);
        if (find_jar(dir, what, path, sizeof path) || find_jar(games, what, path, sizeof path)) {
            out("[console] launching "); out(path); out("\n");
            j2me_boot_request(path);
        } else out("[console] no .jar matching that name\n");
    }
    else { out("[console] unknown command (try !help)\n"); }
}

void j2me_console_feed(const uint8_t *data, uint32_t len)
{
    static char line[256];
    static uint32_t n;
    for (uint32_t i = 0; i < len; i++) {
        char ch = (char)data[i];
        if (ch == '\n' || ch == '\r') {
            line[n] = 0;
            if (n > 1 && line[0] == '!') command(line);
            n = 0;
        } else if (n < sizeof line - 1) line[n++] = ch;
    }
}
