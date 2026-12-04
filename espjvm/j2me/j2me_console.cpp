/*
 * Serial console control — see j2me_console.h for the command list.
 * Runs in the USB-Serial-JTAG receive task (commands) plus a small key-script task.
 */
#include "m3g_core.h"
#include "j2me_replay.h"
#include "j2me_console.h"
#include "flint_jit.h"
#include "j2me_cprof.h"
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
#include "flint_method_info.h"
#include "flint_class_loader.h"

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

int j2me_console_key(void) { return j2me_replay_on() ? j2me_replay_key() : s_key; }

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
static void out_line(const char *s) { out_blocking(s, (uint32_t)strlen(s)); }

static const uint8_t *volatile s_fb;
static volatile int s_fbW, s_fbH;

static uint8_t *volatile s_shotBuf;                /* !shot waits for the next presented frame ... */
static volatile int s_shotDone;

/* Called by the board's LCD native for every frame it presents, on the game's thread: the frame is
 * complete here, so this is where a screenshot is taken. */
void j2me_console_set_fb(const uint8_t *fb, int w, int h)
{
    s_fb = fb; s_fbW = w; s_fbH = h;
    j2me_replay_frame(fb, w, h);
    uint8_t *buf = s_shotBuf;
    if (buf) { memcpy(buf, fb, (size_t)w * h * 2); s_shotBuf = NULL; s_shotDone = 1; }
}

static void command(char *line);

static void shot(void)
{
    const uint8_t *fb = s_fb;
    int w = s_fbW, h = s_fbH;
    if (!fb || w <= 0 || h <= 0) { out("[shot] no frame yet\n"); return; }
    uint32_t n = (uint32_t)(w * h * 2);
    uint8_t *copy = (uint8_t *)malloc(n);          /* consistent snapshot, the game keeps drawing */
    if (!copy) { out("[shot] out of memory\n"); return; }
    const uint8_t *kept = j2me_replay_shot();
    if (kept) memcpy(copy, kept, n);
    s_shotDone = kept != NULL;
    if (!kept) s_shotBuf = copy;
    for (int i = 0; i < 1500 && !s_shotDone; i++) vTaskDelay(pdMS_TO_TICKS(1));
    if (!s_shotDone) {                             /* ... unless the screen is not being redrawn */
        s_shotBuf = NULL;
        vTaskDelay(pdMS_TO_TICKS(5));
        memcpy(copy, fb, n);
    }
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[160];
    char *p = line;
    memcpy(p, "\n#SHOT ", 7); p += 7;
    p = put_int(p, w); *p++ = ' '; p = put_int(p, h); *p++ = ' '; p = put_int(p, (int)n); *p++ = ' ';
#ifdef PIX565_NATIVE
    *p++ = '1';
#else
    *p++ = '0';
#endif
    *p++ = '\n';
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

/* A game by part of its name (SD card root or /games) or by its full path. false (and a message the PC tools wait
 * for) if there is none. */
static bool find_game(const char *what, char *path, size_t cap)
{
    if (strchr(what, ':') || what[0] == '/') {
        if (strlen(what) + 1 > cap || finfo(what, NULL) != FILE_RESULT_OK) { out("[console] no .jar matching that path\n"); return false; }
        strcpy(path, what);
        return true;
    }
    const char *root = j2me_boot_sd_root();
    if (!root || !*root) { out("[console] no SD card\n"); return false; }
    char dir[16];
    size_t rl = strlen(root);
    memcpy(dir, root, rl - 1); dir[rl - 1] = 0;           /* "1:" */
    char games[24];
    memcpy(games, root, rl); memcpy(games + rl, "games", 6);
    if (find_jar(dir, what, path, cap) || find_jar(games, what, path, cap)) return true;
    out("[console] no .jar matching that name\n");
    return false;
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

/* ---- object inspector: !obj <pkg/Class> [field[.field...]] ---------------------------------- */
static char *put_str(char *p, char *end, const char *s) { while (*s && p < end) *p++ = *s++; return p; }

static void show_value(const FieldInfo *fi, FieldValue *v)
{
    char b[200], *p = b, *end = b + sizeof b - 2;
    p = put_str(p, end, "[obj]   "); p = put_str(p, end, fi->name); p = put_str(p, end, " "); p = put_str(p, end, fi->desc); p = put_str(p, end, " = ");
    char c = fi->desc[0];
    if (c == 'L' || c == '[') {
        JObject *o = v->getObj();
        if (!o) p = put_str(p, end, "null");
        else {
            p = put_str(p, end, o->getTypeName());
            if (o->isArray()) { p = put_str(p, end, " length "); p = put_int(p, (int)((JArray *)o)->getLength()); }
            else if (!strcmp(o->getTypeName(), "java/lang/String")) {
                JString *s = (JString *)o;
                p = put_str(p, end, " \"");
                for (uint32_t i = 0; i < s->getLength() && i < 60 && p < end; i++) *p++ = (char)s->getCharAt(i);
                p = put_str(p, end, "\"");
            }
        }
    }
    else p = put_int(p, v->getInt32());
    *p++ = '\n'; *p = 0;
    out(b);
}

static void inspect(const char *cls, char *path)
{
    Flint *f = j2me_boot_flint();
    ClassLoader *ld = f ? f->loadedClass(cls) : NULL;
    if (!ld || ld->getStaticInitStatus() == UNINITIALIZED) { out("[obj] class not loaded\n"); return; }
    JObject *o = NULL;
    for (char *name = path; name && *name; ) {
        char *dot = strchr(name, '.');
        if (dot) *dot++ = 0;
        FieldValue *v = o ? o->getField(NULL, name) : ld->getStaticField(NULL, name);
        if (!v) { out("[obj] no such field\n"); return; }
        o = v->getObj();
        if (!o || !f->isObject(o)) { out("[obj] null (or not an object)\n"); return; }
        name = dot;
    }
    if (!o) {
        for (uint16_t i = 0; i < ld->getFieldsCount(); i++) {
            FieldInfo *fi = ld->getFieldInfo(i);
            if (fi->accessFlag & FIELD_STATIC) show_value(fi, ld->getStaticField(NULL, fi->name));
        }
    }
    else if (o->isArray() && o->getTypeName()[1] != 'L' && o->getTypeName()[1] != '[') {
        JArray *a = (JArray *)o;
        char b[240], *p = put_str(b, b + 60, "[obj]   ");
        for (uint32_t i = 0; i < a->getLength() && i < 20; i++) {
            const void *d = a->getData();
            int sz = a->componentSize();
            p = put_int(p, sz == 1 ? ((const int8_t *)d)[i] : sz == 2 ? ((const int16_t *)d)[i] : sz == 4 ? ((const int32_t *)d)[i] : (int)((const int64_t *)d)[i]);
            *p++ = ' ';
        }
        *p++ = '\n'; *p = 0;
        out(b);
    }
    else if (o->isArray()) {
        char b[120];
        JArray *a = (JArray *)o;
        for (uint32_t i = 0; i < a->getLength() && i < 20; i++) {
            JObject *e = ((JObject **)a->getData())[i];
            char *p = put_str(b, b + 100, "[obj]   "); p = put_int(p, (int)i); p = put_str(p, b + 100, ": "); p = put_str(p, b + 100, e ? e->getTypeName() : "null");
            *p++ = '\n'; *p = 0;
            out(b);
        }
    }
    else {
        ClassLoader *l = o->getClassLoader();
        for (uint16_t i = 0; l && i < l->instCount; i++) if (l->instFields[i]) show_value(l->instFields[i], o->getFieldByIndex(i));
    }
}

/* ---- Java sampling profiler (!jprof start | stop) ------------------------------------------ */
#define JP_SLOTS 512
typedef struct { MethodInfo *m; uint32_t n; } JpSlot;
static JpSlot *s_jp;
static volatile bool s_jpRun;
static uint32_t s_jpTotal, s_jpWaiting;

static void jp_cb(MethodInfo *m, bool waiting, void *arg)
{
    (void)arg;
    if (waiting) { s_jpWaiting++; return; }
    if (m == NULL) return;
    uint32_t h = ((uint32_t)m >> 3) & (JP_SLOTS - 1);
    for (int i = 0; i < JP_SLOTS; i++) {
        JpSlot *e = &s_jp[(h + i) & (JP_SLOTS - 1)];
        if (e->m == m) { e->n++; break; }
        if (e->m == NULL) { e->m = m; e->n = 1; break; }
    }
    s_jpTotal++;
}

static void jp_task(void *arg)
{
    (void)arg;
    while (s_jpRun) {
        Flint *f = j2me_boot_flint();
        if (f) f->sampleThreads(jp_cb, NULL);
        vTaskDelay(1);
    }
    vTaskDelete(NULL);
}

static void jprof(const char *what)
{
    if (!strcmp(what, "start")) {
        if (s_jpRun) return;
        if (!s_jp) s_jp = (JpSlot *)heap_caps_malloc(JP_SLOTS * sizeof(JpSlot), MALLOC_CAP_INTERNAL);
        if (!s_jp) { out("[jprof] no memory\n"); return; }
        memset(s_jp, 0, JP_SLOTS * sizeof(JpSlot));
        s_jpTotal = s_jpWaiting = 0;
        s_jpRun = true;
        xTaskCreatePinnedToCore(jp_task, "jprof", 3072, NULL, 7, NULL, 0);
        out("[jprof] sampling started\n");
        return;
    }
    s_jpRun = false;
    vTaskDelay(pdMS_TO_TICKS(20));
    if (!s_jp || s_jpTotal == 0) { out("[jprof] no samples\n"); return; }
    char b[200];
    for (int k = 0; k < 25; k++) {                     /* top 25, selection by count */
        int best = -1;
        for (int i = 0; i < JP_SLOTS; i++) if (s_jp[i].m && s_jp[i].n && (best < 0 || s_jp[i].n > s_jp[best].n)) best = i;
        if (best < 0) break;
        MethodInfo *m = s_jp[best].m;
        char *p = b;
        const char *a = "[jprof] "; while (*a) *p++ = *a++;
        uint32_t pct10 = (uint32_t)((uint64_t)s_jp[best].n * 1000 / s_jpTotal);
        p = put_int(p, (int)(pct10 / 10)); *p++ = '.'; p = put_int(p, (int)(pct10 % 10)); *p++ = '%'; *p++ = ' ';
        a = m->loader->getName(); while (*a && p < b + 120) { *p++ = (*a == '/') ? '.' : *a; a++; }
        *p++ = '.';
        a = m->name; while (*a && p < b + 160) *p++ = *a++;
        a = m->desc; while (*a && p < b + 190) *p++ = *a++;
        *p++ = '\n'; *p = 0;
        out(b);
        s_jp[best].n = 0;
    }
    char t[80], *p = t;
    const char *a = "[jprof] samples "; while (*a) *p++ = *a++;
    p = put_int(p, (int)s_jpTotal);
    a = " (+ waiting "; while (*a) *p++ = *a++;
    p = put_int(p, (int)s_jpWaiting);
    *p++ = ')'; *p++ = '\n'; *p = 0;
    out(t);
}

#ifdef FLINT_OPSTAT
extern uint32_t g_opc[256];
extern uint16_t *g_oppair;
static void opstat(void)
{
    if (!g_oppair) {
        g_oppair = (uint16_t *)heap_caps_calloc(65536, 2, MALLOC_CAP_SPIRAM);
        memset(g_opc, 0, sizeof g_opc);
        out("[opstat] counting started\n");
        return;
    }
    uint64_t total = 0;
    for (int i = 0; i < 256; i++) total += g_opc[i];
    char b[96];
    for (int k = 0; k < 40; k++) {
        int best = -1;
        for (int i = 0; i < 256; i++) if (g_opc[i] && (best < 0 || g_opc[i] > g_opc[best])) best = i;
        if (best < 0) break;
        char *p = b; const char *a = "[opstat] op 0x"; while (*a) *p++ = *a++;
        *p++ = "0123456789ABCDEF"[best >> 4]; *p++ = "0123456789ABCDEF"[best & 15]; *p++ = ' ';
        p = put_int(p, (int)((uint64_t)g_opc[best] * 1000 / (total ? total : 1))); *p++ = '\n'; *p = 0;
        out(b);
        g_opc[best] = 0;
    }
    for (int k = 0; k < 40; k++) {
        int best = -1;
        for (int i = 0; i < 65536; i++) if (g_oppair[i] && (best < 0 || g_oppair[i] > g_oppair[best])) best = i;
        if (best < 0) break;
        char *p = b; const char *a = "[opstat] pair 0x"; while (*a) *p++ = *a++;
        int x = best >> 8, y = best & 255;
        *p++ = "0123456789ABCDEF"[x >> 4]; *p++ = "0123456789ABCDEF"[x & 15]; *p++ = ' '; *p++ = '0'; *p++ = 'x';
        *p++ = "0123456789ABCDEF"[y >> 4]; *p++ = "0123456789ABCDEF"[y & 15]; *p++ = ' ';
        p = put_int(p, (int)g_oppair[best]); *p++ = '\n'; *p = 0;
        out(b);
        g_oppair[best] = 0;
    }
    memset(g_oppair, 0, 65536 * 2);
    memset(g_opc, 0, sizeof g_opc);
}
#else
static void opstat(void) { out("[opstat] firmware built without FLINT_OPSTAT\n"); }
#endif

static void help(void)
{
    out("[console] commands: !launch <name|path>  !menu  !bench  !run <jar> <pkg/Class>  !tap <key> [ms]  !hold <key> <ms>\n"
        "[console]   !seq <key|key:ms|wMS>...  !shot  !prof <0|1|2>  !dump  !mem  !vmstat  !jprof start|stop\n"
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
#ifdef PIX_PIE
    else if (!strcmp(c, "pietest")) {
        extern uint32_t pix_pie_test(uint32_t *copyCycles10, uint32_t *blendCycles10);
        uint32_t cc, bc, bad = pix_pie_test(&cc, &bc);
        char b[96], *p = b;
        const char *a = "[pietest] wrong pixels "; while (*a) *p++ = *a++;
        p = put_int(p, (int)bad);
        a = ", cycles per 8 pixels x10: copy "; while (*a) *p++ = *a++;
        p = put_int(p, (int)cc);
        a = ", blend "; while (*a) *p++ = *a++;
        p = put_int(p, (int)bc);
        *p++ = '\n'; *p = 0;
        out(b);
    }
#endif
    else if (!strcmp(c, "obj") && argc > 1) inspect(argv[1], argc > 2 ? argv[2] : NULL);
    else if (!strcmp(c, "m3g")) {                  /* !m3g: what the 3D renderer did since the last time */
        m3g::Stats s = m3g::stats;
        memset(&m3g::stats, 0, sizeof m3g::stats);
        if (s.frames == 0) { out("[m3g] no frames\n"); return; }
        char b[240], *p = put_str(b, b + 200, "[m3g] frames ");
        auto n = [&](const char *name, uint32_t v) { p = put_str(p, b + 220, name); p = put_int(p, (int)v); };
        n("", s.frames); n(", us/frame ", (uint32_t)((uint64_t)s.cycles * 256 / s.frames / 360)); n(" worst ", s.worst / 360); n(" geometry ", (uint32_t)((uint64_t)s.draw * 256 / s.frames / 360));
        n(", draws ", s.draws / s.frames); n(", verts ", s.verts / s.frames); n(", tris ", s.tris / s.frames);
        n(", spans ", s.spans / s.frames); n(", pixels ", s.pixels / s.frames); n(" slow ", s.slow / s.frames);
        *p++ = '\n'; *p = 0;
        out(b);
    }
    else if (!strcmp(c, "fps") && argc > 1) {      /* !fps N: frame-rate limit of the running game (0 = none) */
        Flint *f = j2me_boot_flint();
        ClassLoader *ld = f ? f->loadedClass("board/Pace") : NULL;
        FieldValue *v = (ld && ld->getStaticInitStatus() != UNINITIALIZED) ? ld->getStaticField(NULL, "request") : NULL;
        if (v) v->setInt32(atoi(argv[1]));
        else out("[console] no game is running\n");
    }
    else if (!strcmp(c, "jprof")) jprof(argc > 1 ? argv[1] : "stop");
    else if (!strcmp(c, "opstat")) opstat();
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
    else if (!strcmp(c, "bench")) {                /* !bench [jit threshold, 0 = off] */
        char req[64] = "run:/lib/midp.jar|j2me/Bench";
        if (argc > 1 && strlen(argv[1]) < 8) { strcat(req, "|"); strcat(req, argv[1]); }
        j2me_boot_request(req);
    }
    else if (!strcmp(c, "jit")) {                  /* !jit [on|off]: statistics / switch */
        if (argc > 1 && !strcmp(argv[1], "on")) FJit::enabled = true;
        if (argc > 1 && !strcmp(argv[1], "off")) FJit::enabled = false;
        if (argc > 1 && !strcmp(argv[1], "map")) FJit::printMap(out_line);
        if (argc > 3 && !strcmp(argv[1], "hash")) FJit::filter((uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3]));   /* !jit hash lo hi */
        if (argc > 1 && !strcmp(argv[1], "skip")) FJit::skip(argc > 2 ? argv[2] : NULL);     /* !jit skip [text] */
        if (argc > 2 && !strcmp(argv[1], "code")) { FJit::printCode(argv[2], out_line); return; }
        FJit::printStats();
    }
    else if (!strcmp(c, "cprof")) {                /* !cprof start | stop | dump */
        const char *what = argc > 1 ? argv[1] : "";
        if (!strcmp(what, "start")) out(j2me_cprof_start() ? "[cprof] started\n" : "[cprof] not available\n");
        else if (!strcmp(what, "stop")) { j2me_cprof_stop(); out("[cprof] stopped\n"); }
        else for (int core = 0; core < 2; core++) {
            static const char hex[] = "0123456789abcdef";
            uint32_t n = j2me_cprof_count(core);
            const uint32_t *s = j2me_cprof_samples(core);
            char line[200];
            for (uint32_t i = 0; s && i < n; i += 16) {
                char *p = line;
                *p++ = '#'; *p++ = 'P'; *p++ = (char)('0' + core); *p++ = ' ';
                for (uint32_t k = i; k < n && k < i + 16; k++)
                    for (int b = 28; b >= 0; b -= 4) *p++ = hex[(s[k] >> b) & 15];
                *p++ = '\n';
                out_blocking(line, (uint32_t)(p - line));
            }
            if (core == 1) out("#PEND\n");
        }
    }
    else if (!strcmp(c, "gcstress")) {             /* !gcstress N: collect every N allocations (0 = normal) */
        Flint *f = j2me_boot_flint();
        if (f) f->setGcStress(argc > 1 ? (uint32_t)atoi(argv[1]) : 0);
        out("[console] gc stress set\n");
    }
    else if (!strcmp(c, "run")) {                  /* !run <jar on the device> <pkg/MainClass> */
        char req[FILE_NAME_BUFF_SIZE];
        size_t n = 0;
        if (argc < 3 || strlen(argv[1]) + strlen(argv[2]) + 16 > sizeof req) { out("[console] usage: !run <jar> <pkg/Class> [jit threshold, 0 = off]\n"); return; }
        for (const char *p = "run:"; *p; ) req[n++] = *p++;
        for (const char *p = argv[1]; *p; ) req[n++] = *p++;
        req[n++] = '|';
        for (const char *p = argv[2]; *p; ) req[n++] = *p++;
        for (int i = 3; i < argc && i < 5; i++) {      /* jit threshold, argument */
            if (n + strlen(argv[i]) + 2 > sizeof req) break;
            req[n++] = '|';
            for (const char *p = argv[i]; *p; ) req[n++] = *p++;
        }
        req[n] = 0;
        j2me_boot_request(req);
    }
    else if (!strcmp(c, "replay")) {               /* !replay <game> <jit threshold> <frames> <shot frame> key@frame+len ... | dump */
        if (argc > 1 && !strcmp(argv[1], "dump")) { j2me_replay_dump(out_line); return; }
        if (argc < 5) { out("[console] usage: !replay <game> <jit> <frames> <shot frame> [key@frame+len ...]\n"); return; }
        /* The game first: armed for a name that matched nothing, the replay used to hit the next game started from
         * the menu (fake clock, scripted keys). */
        char path[FILE_NAME_BUFF_SIZE];
        if (!find_game(argv[1], path, sizeof path)) return;
        char s[256], *p = s;
        for (int i = 2; i < argc && p + strlen(argv[i]) + 2 < s + sizeof s; i++) { memcpy(p, argv[i], strlen(argv[i])); p += strlen(argv[i]); *p++ = ' '; }
        *p = 0;
        nvs_handle_t h;
        if (nvs_open("j2me", NVS_READWRITE, &h) == ESP_OK) { nvs_set_str(h, "replay", s); nvs_commit(h); nvs_close(h); }
        out("[console] launching "); out(path); out("\n");
        j2me_boot_request(path);
    }
    else if (!strcmp(c, "launch")) {
        if (argc < 2) { out("[console] usage: !launch <name|path>\n"); return; }
        char path[FILE_NAME_BUFF_SIZE];
        if (!find_game(argv[1], path, sizeof path)) return;
        out("[console] launching "); out(path); out("\n");
        j2me_boot_request(path);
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
