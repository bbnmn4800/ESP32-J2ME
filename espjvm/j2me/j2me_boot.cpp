/*
 * J2ME player boot: SD card, launcher-vs-game selection and the board.Sys natives.
 *
 * Every game runs in a fresh VM: the launcher (j2me.Launcher, in midp.jar) stores the chosen
 * jar path in NVS and restarts the chip; on the next boot j2me_boot_select() consumes it and
 * runs the game's uncompressed cache jar with j2me.GameBoot as main class. Leaving a game
 * (MIDlet.notifyDestroyed, or holding the red soft key) restarts into the launcher again.
 */
#include "j2me_replay.h"
#include "j2me_boot.h"
#include "j2me_jar.h"
#include "j2me_console.h"
#include "flint_vmstats.h"
#include "flint_jit.h"
#include "flint_native_sys.h"

#include <stdlib.h>
#include <string.h>

#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "flint.h"
#include "flint_array_object.h"
#include "flint_java_string.h"
#include "flint_method_info.h"
#include "flint_class_loader.h"
#include "flint_system_api.h"

using namespace FlintAPI::IO;

#define BUILTIN_APP   "FlintApp.jar"
#define LAUNCHER_JAR  "/lib/midp.jar"
#define STAMP_VERSION "j2me-cache v1"

#ifndef J2ME_SD_HW
extern "C" bool board_sd_mount(int *pdrv) { (void)pdrv; return false; }
#endif

static char s_sdRoot[8];                                 /* "1:/" when a card is mounted */
static char s_gameJar[FILE_NAME_BUFF_SIZE];
static char s_program[FILE_NAME_BUFF_SIZE];
static char s_msg[160];
static char s_runArg[32];
static Flint *s_flint;

static void log(const char *s) { FlintAPI::System::consoleWrite((uint8_t *)s, (uint32_t)strlen(s)); }

static void cat(char *dst, size_t cap, const char *a, const char *b = NULL, const char *c = NULL)
{
    size_t n = 0;
    const char *parts[3] = { a, b, c };
    for (int i = 0; i < 3; i++)
        for (const char *p = parts[i]; p && *p && n + 1 < cap; p++) dst[n++] = *p;
    dst[n] = 0;
}

static const char *base_name(const char *path)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == ':') b = p + 1;
    return b;
}

/* ---- cache jar for a game: <sd>j2me/cache/<name>.jar + <name>.jar.id stamp ---- */
static bool cache_paths(const char *jar, char *cache, char *stamp)
{
    if (!s_sdRoot[0]) return false;
    cat(cache, FILE_NAME_BUFF_SIZE, s_sdRoot, "j2me/cache/", base_name(jar));
    cat(stamp, FILE_NAME_BUFF_SIZE, cache, ".id");
    return true;
}

static char *put_u64(char *p, uint64_t v)          /* no snprintf: this also runs on Java stacks */
{
    char t[24]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    return p;
}

static void make_stamp(const char *jar, char *out, size_t cap)
{
    FileInfo fi;
    memset(&fi, 0, sizeof fi);
    finfo(jar, &fi);
    char *p = out;
    for (const char *s = STAMP_VERSION " "; *s; ) *p++ = *s++;
    p = put_u64(p, fi.size); *p++ = ' ';
    p = put_u64(p, fi.time); *p++ = '\n'; *p = 0;
    (void)cap;                                        /* callers pass >= 96 bytes */
}

static bool cache_fresh(const char *jar, const char *cache, const char *stamp)
{
    if (finfo(cache, NULL) != FILE_RESULT_OK) return false;
    char want[96], have[96];
    make_stamp(jar, want, sizeof want);
    FileHandle fh = fopen(stamp, FILE_MODE_READ);
    if (!fh) return false;
    uint32_t br = 0;
    fread(fh, have, sizeof have - 1, &br);
    fclose(fh);
    have[br] = 0;
    return strcmp(want, have) == 0;
}

/* Repack if needed. Returns NULL on success, else a message (static buffer). */
static const char *prepare_game(const char *jar, char *cache)
{
    static char err[128];
    char stamp[FILE_NAME_BUFF_SIZE];
    if (finfo(jar, NULL) != FILE_RESULT_OK) { cat(err, sizeof err, "missing: ", jar); return err; }
    if (!cache_paths(jar, cache, stamp)) return "no SD card";
    if (cache_fresh(jar, cache, stamp)) return NULL;
    log("[j2me] unpacking "); log(jar); log("\n");
    if (!j2me_jar_repack(jar, cache, err, sizeof err)) { log("[j2me] repack FAILED: "); log(err); log("\n"); return err; }
    char st[96];
    make_stamp(jar, st, sizeof st);
    FileHandle fh = fopen(stamp, (FileMode)(FILE_MODE_WRITE | FILE_MODE_CREATE_ALWAYS));
    if (fh) { uint32_t bw; fwrite(fh, st, (uint32_t)strlen(st), &bw); fclose(fh); }
    return NULL;
}

/* ---- NVS launch request ---- */
static void nvs_put(const char *val)
{
    nvs_handle_t h;
    if (nvs_open("j2me", NVS_READWRITE, &h) != ESP_OK) return;
    if (val) nvs_set_str(h, "launch", val); else nvs_erase_key(h, "launch");
    nvs_commit(h);
    nvs_close(h);
}

static bool nvs_take(char *out, size_t cap)
{
    nvs_handle_t h;
    out[0] = 0;
    if (nvs_open("j2me", NVS_READWRITE, &h) != ESP_OK) return false;
    size_t len = cap;
    bool ok = nvs_get_str(h, "launch", out, &len) == ESP_OK;
    if (ok) { nvs_erase_key(h, "launch"); nvs_commit(h); }
    nvs_close(h);
    return ok && out[0];
}

void j2me_boot_request(const char *what)
{
    nvs_put(what);
    log("[j2me] restarting into "); log(what ? what : "launcher"); log("\n");
    vTaskDelay(pdMS_TO_TICKS(50));                   /* let the log line out */
    esp_restart();
}

Flint *j2me_boot_flint(void) { return s_flint; }
const char *j2me_boot_sd_root(void) { return s_sdRoot; }

void j2me_boot_select(Flint *flint, bool afterPanic)
{
    s_flint = flint;
    int pdrv = -1;
    if (board_sd_mount(&pdrv) && pdrv >= 0 && pdrv <= 9) {
        s_sdRoot[0] = (char)('0' + pdrv); s_sdRoot[1] = ':'; s_sdRoot[2] = '/'; s_sdRoot[3] = 0;
        static const char *dirs[] = { "games", "j2me", "j2me/cache", "saves" };
        char p[64];
        for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) { cat(p, sizeof p, s_sdRoot, dirs[i]); mkdir(p); }
        log("[j2me] SD card mounted at "); log(s_sdRoot); log("\n");
    } else log("[j2me] no SD card\n");

    char req[FILE_NAME_BUFF_SIZE];
    bool haveReq = nvs_take(req, sizeof req);
    static char replay[256];                                 /* (console !replay): good for this boot only */
    nvs_handle_t h;
    if (nvs_open("j2me", NVS_READWRITE, &h) == ESP_OK) {
        size_t len = sizeof replay;
        if (nvs_get_str(h, "replay", replay, &len) == ESP_OK) { nvs_erase_key(h, "replay"); nvs_commit(h); }
        else replay[0] = 0;
        nvs_close(h);
    }
    if (afterPanic) {
        cat(s_msg, sizeof s_msg, "The last game crashed.");
        haveReq = false;
    }

    if (haveReq && strcmp(req, "bench") == 0) {
        cat(s_program, sizeof s_program, LAUNCHER_JAR);
        flint->setProgram(s_program);
        flint->setMainClass("j2me/Bench");
        log("[j2me] starting JVM benchmark\n");
        return;
    }
    if (haveReq && strncmp(req, "run:", 4) == 0) {           /* "run:<jar>|<pkg/Class>" (console !run) */
        static char cls[FILE_NAME_BUFF_SIZE];
        char *bar = strchr(req, '|');
        if (bar != NULL) {
            *bar = 0;
            cat(s_program, sizeof s_program, req + 4);
            char *thr = strchr(bar + 1, '|');            /* "...|<jit threshold>": 0 = interpreter only */
            if (thr != NULL) {
                *thr++ = 0;
                char *arg = strchr(thr, '|');
                if (arg != NULL) { *arg++ = 0; cat(s_runArg, sizeof s_runArg, arg); }
                char *stress = strchr(thr, ':');             /* "<jit threshold>:<collect every N allocations>" */
                if (stress != NULL) flint->setGcStress((uint32_t)atoi(stress + 1));
                int n = atoi(thr);
                if (n <= 0) FJit::enabled = false;
                else FJit::threshold = (uint16_t)(n > 60000 ? 60000 : n);
            }
            cat(cls, sizeof cls, bar + 1);
            flint->setProgram(s_program);
            flint->setMainClass(cls);
            log("[j2me] running "); log(cls); log("\n");
            return;
        }
    }
    if (haveReq && strcmp(req, "builtin") == 0) {
        if (finfo(BUILTIN_APP, NULL) == FILE_RESULT_OK) {
            cat(s_program, sizeof s_program, BUILTIN_APP);
            flint->setProgram(s_program);                    /* Main-Class from its manifest */
            /* its resources + MIDlet manifest are the extracted copies under /res */
            log("[j2me] starting built-in app\n");
            return;
        }
    } else if (haveReq) {
        char cache[FILE_NAME_BUFF_SIZE];
        const char *e = prepare_game(req, cache);
        if (!e) {
            cat(s_gameJar, sizeof s_gameJar, req);
            cat(s_program, sizeof s_program, cache);
            flint->setProgram(s_program);
            flint->setMainClass("j2me/GameBoot");
            j2me_res_set_jar(s_program);
            log("[j2me] starting "); log(req); log("\n");
            if (replay[0]) { log("[replay] "); log(replay); log("\n"); j2me_replay_start(replay); cat(s_runArg, sizeof s_runArg, "replay"); }
            return;
        }
        cat(s_msg, sizeof s_msg, "Cannot start: ", e);
    }

    cat(s_program, sizeof s_program, LAUNCHER_JAR);
    flint->setProgram(s_program);
    flint->setMainClass("j2me/Launcher");
    log("[j2me] starting launcher\n");
}

/* ------------------------------------------------------------------------------------------ */
/* board.Sys natives                                                                           */
static bool jstr(jstring s, char *out, size_t cap)
{
    if (!s) return false;
    uint32_t n = s->getLength();
    if (n + 1 > cap) return false;
    const char *a = s->getAscii();
    if (s->getCoder() == 0) memcpy(out, a, n);
    else for (uint32_t i = 0; i < n; i++) out[i] = a[2 * i];         /* UTF-16LE -> low byte */
    out[n] = 0;
    return true;
}

static jstring newStr(FNIEnv *env, const char *s)
{
    if (!s || !*s) return NULL;
    return ((FExec *)env)->getFlint()->newString((FExec *)env, s);
}

static jobject bytes(FNIEnv *env, uint8_t *data, uint32_t len)
{
    if (!data) return NULL;
    jbyteArray arr = env->newByteArray(len);
    if (arr) memcpy(arr->getData(), data, len);
    free(data);
    return arr;
}

jstring NativeSys_SdRoot(FNIEnv *env)      { return newStr(env, s_sdRoot); }
jstring NativeSys_GameJar(FNIEnv *env)     { return newStr(env, s_gameJar); }
jstring NativeSys_RunArg(FNIEnv *env)
{
    return s_runArg[0] ? env->newString("%s", s_runArg) : NULL;
}

jstring NativeSys_BootMessage(FNIEnv *env) { return newStr(env, s_msg); }

jobject NativeSys_ReadJarEntry(FNIEnv *env, jstring jar, jstring name)
{
    char j[FILE_NAME_BUFF_SIZE], n[FILE_NAME_BUFF_SIZE];
    if (!jstr(jar, j, sizeof j) || !jstr(name, n, sizeof n)) return NULL;
    uint32_t len = 0;
    uint8_t *d = j2me_jar_read_entry(j, n, &len);
    return bytes(env, d, len);
}

jstring NativeSys_Prepare(FNIEnv *env, jstring jar)
{
    char j[FILE_NAME_BUFF_SIZE], cache[FILE_NAME_BUFF_SIZE];
    if (!jstr(jar, j, sizeof j)) return newStr(env, "bad path");
    return newStr(env, prepare_game(j, cache));
}

jvoid NativeSys_Launch(FNIEnv *env, jstring jar)
{
    char j[FILE_NAME_BUFF_SIZE];
    if (!jstr(jar, j, sizeof j)) return;
    nvs_put(j);
    log("[j2me] restarting into "); log(j); log("\n");
    esp_restart();
}

jvoid NativeSys_ExitToMenu(FNIEnv *env)
{
    (void)env;
    nvs_put(NULL);
    log("[j2me] exit to menu\n");
    esp_restart();
}

jvoid NativeSys_Vmstat(FNIEnv *env, jstring label)
{
    (void)env;
    char l[64];
    if (!jstr(label, l, sizeof l)) l[0] = 0;
    vmstats_print(l);
}

jint NativeSys_ProfLevel(FNIEnv *env)
{
    (void)env;
    return j2me_console_prof_level();
}

jvoid NativeSys_DumpThreads(FNIEnv *env)
{
    ((FExec *)env)->getFlint()->dumpThreads();
}

jstring NativeThrowable_TraceString0(FNIEnv *env, jobject traceObj)
{
    if (!traceObj) return NULL;
    jintArray t = (jintArray)traceObj;
    uint32_t n = t->getLength() / 2;
    const int32_t *d = (const int32_t *)t->getData();
    char *out = (char *)malloc(n * 160 + 1);
    if (!out) return NULL;
    char *p = out;
    for (uint32_t i = 0; i < n; i++) {
        MethodInfo *m = (MethodInfo *)d[2 * i];
        if (!m) continue;
        const char *parts[] = { "\tat ", m->loader->getName(), ".", m->name, "(pc " };
        for (int k = 0; k < 5; k++)
            for (const char *s = parts[k]; *s && p < out + (i + 1) * 160 - 16; s++) *p++ = (k == 1 && *s == '/') ? '.' : *s;
        p = put_u64(p, (uint32_t)d[2 * i + 1]);
        *p++ = ')'; *p++ = '\n';
    }
    *p = 0;
    jstring r = ((FExec *)env)->getFlint()->newString((FExec *)env, out);
    free(out);
    return r;
}

/* java.lang.Class.readResource0(String): resource bytes from the running program jar. */
jobject NativeClass_ReadResource0(FNIEnv *env, jstring name)
{
    char n[FILE_NAME_BUFF_SIZE];
    if (!jstr(name, n, sizeof n)) return NULL;
    J2meRes res;
    if (!j2me_res_find(n, &res)) return NULL;
    Flint *flint = ((FExec *)env)->getFlint();
    jarray arr = (jarray)flint->newArray((FExec *)env, flint->getByteArrayClass((FExec *)env), res.size);
    if (!arr || !j2me_res_load(&res, arr->getData())) return NULL;
    return arr;
}
