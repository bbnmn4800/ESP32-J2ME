#include "flint_native_m3g.h"
#include "flint_array_object.h"
#include "m3g_core.h"
#include "pix565.h"
#include "j2me_jar.h"
#include "esp_heap_caps.h"
#include "esp_cpu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <math.h>
#include <string.h>

/* st[], f[], o[] of draw() and rect(): the same constants as in midp/src/board/M3g.java */
enum { POS_SIZE, N_VERTS, NRM_SIZE, COL_COMPS, DEF_COLOR, FIRST, MIN, MAX, FLAGS, BLEND, ALPHA_THR, FOG, FOG_COLOR, AMBIENT, DIFFUSE,
       EMISSIVE, SPECULAR, N_LIGHTS, N_TEX, N_STRIPS, TEX, TEX_STRIDE = 12, ST_LEN = 44 };
enum { F_MV = 0, F_PROJ = 16, F_NRM = 32, F_BBOX = 41, F_DEPTH = 47, F_FOG = 49, F_SHINE = 52, F_ALPHA = 53, F_TEX = 54, F_LIGHTS = 70,
       LIGHT_STRIDE = 15, MAX_LIGHTS = 8, F_LEN = F_LIGHTS + MAX_LIGHTS * LIGHT_STRIDE };
enum { O_POS, O_NRM, O_COL, O_IDX, O_STRIPS, O_TEX, O_LEN = 11 };

static float *floats(jobject o) { return (float *)((JArray *)o)->getData(); }
static int32_t *ints(jobject o) { return (int32_t *)((JArray *)o)->getData(); }
static uint32_t length(jobject o) { return o ? ((JArray *)o)->getLength() : 0; }
static uint32_t size(jobject o) { return o ? ((JArray *)o)->componentSize() : 0; }
static const void *data(jobject o) { return o ? ((JArray *)o)->getData() : NULL; }

/* time spent in here, for !m3g */
struct Timer {
    uint32_t t0 = esp_cpu_get_cycle_count();
    ~Timer() { m3g::stats.frame += esp_cpu_get_cycle_count() - t0; }
};

/* ---- the other core ---------------------------------------------------------------------------- */
static void (*s_fn)(int);
static SemaphoreHandle_t s_go, s_done;

static void worker(void *)
{
    for (;;) {
        xSemaphoreTake(s_go, portMAX_DELAY);
        s_fn(1);
        xSemaphoreGive(s_done);
    }
}

static void onBothCores(void (*fn)(int))
{
    s_fn = fn;
    xSemaphoreGive(s_go);
    fn(0);
    xSemaphoreTake(s_done, portMAX_DELAY);
}

static void startWorker(void)
{
    s_go = xSemaphoreCreateBinary();
    s_done = xSemaphoreCreateBinary();
    if (!s_go || !s_done) return;
    /* Java runs on core 0; below the display task there */
    if (xTaskCreatePinnedToCore(worker, "m3g", 4096, NULL, 3, NULL, 1) == pdPASS) m3g::parallel = onBothCores;
}

jvoid NativeM3g_Target(FNIEnv *env, jobject color, jint w, jint h, jint cx0, jint cy0, jint cx1, jint cy1, jbool depth)
{
    (void)env;
    static bool started;
    if (!started) { started = true; startWorker(); }
    if (!color || length(color) < (uint32_t)(w * h) * 2) return;
    m3g::target((uint16_t *)((JArray *)color)->getData(), depth, w, h, cx0, cy0, cx1, cy1);
    m3g::Stats &s = m3g::stats;                                     /* a new frame */
    if (s.frame) { s.frames++; s.cycles += s.frame >> 8; if (s.frame > s.worst) s.worst = s.frame; s.frame = 0; }
}

jvoid NativeM3g_Viewport(FNIEnv *env, jint x, jint y, jint w, jint h, jobject range)
{
    (void)env;
    m3g::viewport(x, y, w, h, floats(range)[0], floats(range)[1]);
}

jvoid NativeM3g_Clear(FNIEnv *env, jint x0, jint y0, jint x1, jint y1, jbool color, jint rgb, jbool depth)
{
    (void)env;
    Timer t;
    m3g::clear(x0, y0, x1, y1, color, (uint32_t)rgb, depth);
}

static void textures(m3g::Draw &d, const int32_t *s, const float *f, jobject *o)
{
    d.nTex = s[N_TEX];
    for (int k = 0; k < d.nTex; k++) {
        m3g::Texture &t = d.tex[k];
        const int32_t *q = s + TEX + k * TEX_STRIDE;
        t.fmt = (uint8_t)q[0]; t.cls = (uint8_t)q[1]; t.ws = (uint8_t)q[2]; t.hs = (uint8_t)q[3];
        t.clampS = (uint8_t)q[4]; t.clampT = (uint8_t)q[5]; t.func = (uint8_t)q[6]; t.color = (uint32_t)q[7];
        t.tcSize = q[8]; t.tcComps = q[9];
        t.tiled = (uint8_t)(q[10] & 1); t.binary = (uint8_t)((q[10] >> 1) & 1); t.key = (uint16_t)q[11];
        t.tc = data(o[O_TEX + 3 * k]);
        t.px = data(o[O_TEX + 3 * k + 1]);
        t.pal = (const uint32_t *)data(o[O_TEX + 3 * k + 2]);
        t.palSize = (int)length(o[O_TEX + 3 * k + 2]);
        memcpy(t.m, f + F_TEX + 8 * k, sizeof t.m);
    }
}

static void common(m3g::Draw &d, const int32_t *s, const float *f)
{
    int32_t fl = s[FLAGS];
    d.cullFront = (fl & 1) != 0; d.cullBack = (fl & 2) != 0; d.cw = (fl & 4) != 0; d.flat = (fl & 8) != 0; d.twoSided = (fl & 16) != 0;
    d.localView = (fl & 32) != 0; d.persp = (fl & 64) != 0; d.depthTest = (fl & 128) != 0; d.depthWrite = (fl & 256) != 0;
    d.colorWrite = (fl & 512) != 0; d.lit = (fl & 1024) != 0; d.track = (fl & 2048) != 0;
    d.blend = (uint8_t)s[BLEND]; d.alphaThr = (uint8_t)s[ALPHA_THR];
    d.depthFactor = f[F_DEPTH]; d.depthUnits = f[F_DEPTH + 1];
    d.fog = (uint8_t)s[FOG]; d.fogColor = (uint32_t)s[FOG_COLOR];
    d.fogNear = f[F_FOG]; d.fogFar = f[F_FOG + 1]; d.fogDensity = f[F_FOG + 2];
    d.defColor = (uint32_t)s[DEF_COLOR];
    d.alpha = f[F_ALPHA];
}

jint NativeM3g_Draw(FNIEnv *env, jobject st, jobject fo, jobject oo)
{
    (void)env;
    Timer timer;
    if (length(st) < ST_LEN || length(fo) < F_LEN || length(oo) < O_LEN) return 0;
    const int32_t *s = ints(st);
    const float *f = floats(fo);
    jobject *o = (jobject *)((JArray *)oo)->getData();
    static m3g::Draw d;                     /* (one thread draws at a time) */
    static m3g::Light lights[MAX_LIGHTS];
    d.pos = data(o[O_POS]); d.posSize = s[POS_SIZE]; d.nVerts = s[N_VERTS];
    d.nrm = data(o[O_NRM]); d.nrmSize = s[NRM_SIZE];
    d.col = (const uint8_t *)data(o[O_COL]); d.colComps = s[COL_COMPS];
    d.modelview = f + F_MV; d.proj = f + F_PROJ; d.normalMat = f + F_NRM;
    d.bbox = (s[FLAGS] & 4096) ? f + F_BBOX : NULL;
    d.idx = (const uint16_t *)data(o[O_IDX]); d.first = s[FIRST];
    d.strips = (const int32_t *)data(o[O_STRIPS]); d.nStrips = s[N_STRIPS];
    d.minIdx = s[MIN]; d.maxIdx = s[MAX];
    common(d, s, f);
    textures(d, s, f, o);
    if (d.lit) {
        d.ambient = (uint32_t)s[AMBIENT]; d.diffuse = (uint32_t)s[DIFFUSE]; d.emissive = (uint32_t)s[EMISSIVE]; d.specular = (uint32_t)s[SPECULAR];
        d.shininess = f[F_SHINE];
        d.nLights = s[N_LIGHTS];
        for (int k = 0; k < d.nLights; k++) {
            const float *q = f + F_LIGHTS + k * LIGHT_STRIDE;
            m3g::Light &l = lights[k];
            l.type = (int)q[0]; l.r = q[1]; l.g = q[2]; l.b = q[3];
            memcpy(l.pos, q + 4, 12); memcpy(l.dir, q + 7, 12); memcpy(l.att, q + 10, 12);
            l.spotCos = q[13]; l.spotExp = q[14];
        }
        d.lights = lights;
    }
    if (!d.pos || !d.strips) return 0;
    int n = m3g::draw(d);
    m3g::stats.draw += (esp_cpu_get_cycle_count() - timer.t0) >> 8;
    return n;
}

jvoid NativeM3g_Rect(FNIEnv *env, jobject st, jobject fo, jobject ro, jobject oo)
{
    (void)env;
    static m3g::Draw d;
    memset(&d, 0, sizeof d);
    common(d, ints(st), floats(fo));
    textures(d, ints(st), floats(fo), (jobject *)((JArray *)oo)->getData());
    const float *r = floats(ro);
    if (d.nTex && d.tex[0].px) m3g::rect(d, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8]);
}

jvoid NativeM3g_Finish(FNIEnv *env, jbool last)
{
    (void)env;
    Timer t;
    if (last) m3g::finish(); else m3g::sync();
}

/* ---- matrices and quaternions ------------------------------------------------------------------ */
jvoid NativeM3g_Mul(FNIEnv *env, jobject dst, jobject a, jobject b) { (void)env; m3g::mul(floats(dst), floats(a), floats(b)); }
jbool NativeM3g_Invert(FNIEnv *env, jobject dst, jobject m) { (void)env; return m3g::invert(floats(dst), floats(m)); }

jvoid NativeM3g_Apply(FNIEnv *env, jobject mo, jobject vo, jint n)
{
    (void)env;
    const float *m = floats(mo);
    float *v = floats(vo);
    for (int i = 0; i < n; i++, v += 4) {
        float x = v[0], y = v[1], z = v[2], w = v[3];
        for (int k = 0; k < 4; k++) v[k] = m[4 * k] * x + m[4 * k + 1] * y + m[4 * k + 2] * z + m[4 * k + 3] * w;
    }
}

jvoid NativeM3g_Compose(FNIEnv *env, jobject mo, jobject to, jobject go)
{
    (void)env;
    float *m = floats(mo);
    const float *t = floats(to);
    float x = t[3], y = t[4], z = t[5], w = t[6], d = x * x + y * y + z * z + w * w;
    float s = d > 0 ? 2 / d : 0;
    float xx = s * x * x, yy = s * y * y, zz = s * z * z, xy = s * x * y, xz = s * x * z, yz = s * y * z, wx = s * w * x, wy = s * w * y, wz = s * w * z;
    float sx = t[7], sy = t[8], sz = t[9];
    m[0] = (1 - yy - zz) * sx; m[1] = (xy - wz) * sy; m[2] = (xz + wy) * sz; m[3] = t[0];
    m[4] = (xy + wz) * sx; m[5] = (1 - xx - zz) * sy; m[6] = (yz - wx) * sz; m[7] = t[1];
    m[8] = (xz - wy) * sx; m[9] = (yz + wx) * sy; m[10] = (1 - xx - yy) * sz; m[11] = t[2];
    m[12] = m[13] = m[14] = 0; m[15] = 1;
    if (go) m3g::mul(m, m, floats(go));
}

jvoid NativeM3g_Quat(FNIEnv *env, jobject qo, jint off, jfloat angle, jfloat x, jfloat y, jfloat z)
{
    (void)env;
    float *q = floats(qo) + off;
    float fx = x, fy = y, fz = z, l = sqrtf(fx * fx + fy * fy + fz * fz), h = (float)angle * 0.008726646259971648f;
    float s = l > 0 ? sinf(h) / l : 0;
    q[0] = fx * s; q[1] = fy * s; q[2] = fz * s; q[3] = l > 0 ? cosf(h) : 1;
}

jvoid NativeM3g_Axis(FNIEnv *env, jobject qo, jint off, jobject out)
{
    (void)env;
    const float *q = floats(qo) + off;
    float *o = floats(out), l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    o[0] = 2 * atan2f(l, q[3]) * 57.29577951308232f;
    if (l > 0) { o[1] = q[0] / l; o[2] = q[1] / l; o[3] = q[2] / l; }
    else { o[0] = 0; o[1] = o[2] = 0; o[3] = 1; }
}

jvoid NativeM3g_Slerp(FNIEnv *env, jobject oo, jobject ao, jint ai, jobject bo, jint bi, jfloat tt)
{
    (void)env;
    float *o = floats(oo);
    float a[4], b[4], t = tt;
    memcpy(a, floats(ao) + ai, 16);
    memcpy(b, floats(bo) + bi, 16);
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], ka = 1 - t, kb = t;
    if (d < -0.9999f) {                     /* opposite: any way round */
        float c[4] = { -a[1], a[0], -a[3], a[2] };
        ka = cosf(t * 3.14159265f); kb = sinf(t * 3.14159265f);
        for (int k = 0; k < 4; k++) o[k] = ka * a[k] + kb * c[k];
        return;
    }
    if (d < 0.9995f) {
        float w = acosf(d), s = 1 / sinf(w);
        ka = sinf((1 - t) * w) * s; kb = sinf(t * w) * s;
    }
    for (int k = 0; k < 4; k++) o[k] = ka * a[k] + kb * b[k];
}

static void qmul(float *o, const float *a, const float *b)
{
    float t[4] = { a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                   a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] };
    memcpy(o, t, 16);
}

jvoid NativeM3g_LogDiff(FNIEnv *env, jobject oo, jint oi, jobject ao, jint ai, jobject bo, jint bi)
{
    (void)env;
    const float *a = floats(ao) + ai;
    float c[4] = { -a[0], -a[1], -a[2], a[3] }, d[4], *o = floats(oo) + oi;
    qmul(d, c, floats(bo) + bi);
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), k = l > 1e-6f ? atan2f(l, d[3]) / l : 1;
    o[0] = d[0] * k; o[1] = d[1] * k; o[2] = d[2] * k; o[3] = 0;
}

jvoid NativeM3g_ExpMul(FNIEnv *env, jobject oo, jint oi, jobject ao, jint ai, jobject eo, jint ei)
{
    (void)env;
    const float *e = floats(eo) + ei;
    float l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), k = l > 1e-6f ? sinf(l) / l : 1;
    float x[4] = { e[0] * k, e[1] * k, e[2] * k, cosf(l) };
    qmul(floats(oo) + oi, floats(ao) + ai, x);
}

jvoid NativeM3g_Projection(FNIEnv *env, jobject mo, jbool perspective, jobject po)
{
    (void)env;
    float *m = floats(mo);
    const float *p = floats(po);
    float n = p[2], f = p[3], aspect = p[1];
    memset(m, 0, 64);
    if (perspective) {
        float h = tanf(p[0] * 0.008726646259971648f);
        m[0] = 1 / (aspect * h); m[5] = 1 / h; m[10] = (n + f) / (n - f); m[11] = 2 * n * f / (n - f); m[14] = -1;
    }
    else {
        float h = p[0];
        m[0] = 2 / (aspect * h); m[5] = 2 / h; m[10] = 2 / (n - f); m[11] = (n + f) / (n - f); m[15] = 1;
    }
}

jvoid NativeM3g_NormalMatrix(FNIEnv *env, jobject oo, jint off, jobject mo)
{
    (void)env;
    float *o = floats(oo) + off;
    const float *m = floats(mo);
    /* cofactors: the inverse transpose without the division (normals are normalized anyway), with the determinant's sign */
    o[0] = m[5] * m[10] - m[6] * m[9]; o[1] = m[6] * m[8] - m[4] * m[10]; o[2] = m[4] * m[9] - m[5] * m[8];
    o[3] = m[2] * m[9] - m[1] * m[10]; o[4] = m[0] * m[10] - m[2] * m[8]; o[5] = m[1] * m[8] - m[0] * m[9];
    o[6] = m[1] * m[6] - m[2] * m[5]; o[7] = m[2] * m[4] - m[0] * m[6]; o[8] = m[0] * m[5] - m[1] * m[4];
    if (m[0] * o[0] + m[1] * o[1] + m[2] * o[2] < 0) for (int k = 0; k < 9; k++) o[k] = -o[k];
}

/* ---- arrays ------------------------------------------------------------------------------------ */
static inline float elem(const void *p, uint32_t sz, uint32_t i)
{
    return sz == 1 ? ((const int8_t *)p)[i] : sz == 2 ? ((const int16_t *)p)[i] : ((const float *)p)[i];
}

jvoid NativeM3g_Bounds(FNIEnv *env, jobject a, jobject out)
{
    (void)env;
    float *o = floats(out);
    uint32_t n = length(a) / 3, sz = size(a);
    const void *p = data(a);
    for (int k = 0; k < 3; k++) { o[k] = 1e30f; o[3 + k] = -1e30f; }
    for (uint32_t i = 0; i < n; i++) for (uint32_t k = 0; k < 3; k++) {
        float v = elem(p, sz, 3 * i + k);
        if (v < o[k]) o[k] = v;
        if (v > o[3 + k]) o[3 + k] = v;
    }
}

jvoid NativeM3g_Range(FNIEnv *env, jobject idx, jobject minMax)
{
    (void)env;
    const uint16_t *p = (const uint16_t *)data(idx);
    uint32_t n = length(idx);
    int lo = 65535, hi = 0;
    for (uint32_t i = 0; i < n; i++) { if (p[i] < lo) lo = p[i]; if (p[i] > hi) hi = p[i]; }
    ints(minMax)[0] = lo; ints(minMax)[1] = hi;
}

jobject NativeM3g_Inflate(FNIEnv *env, jobject src, jint off, jint len, jint size_)
{
    if (!src || off < 0 || len < 0 || size_ < 0 || (uint32_t)(off + len) > length(src)) return NULL;
    jbyteArray out = env->newByteArray((uint32_t)size_);
    if (!out) return NULL;
    size_t got = j2me_inflate(out->getData(), (size_t)size_, (const uint8_t *)data(src) + off, (size_t)len, true);
    return got == (size_t)size_ ? out : NULL;
}

static uint32_t texel(const uint8_t *p, int kind)
{
    switch (kind) {
        case 96: return (uint32_t)p[0] << 24 | 0xFFFFFF;                                        /* ALPHA */
        case 97: return 0xFF000000u | p[0] * 0x010101u;                                         /* LUMINANCE */
        case 98: return (uint32_t)p[1] << 24 | p[0] * 0x010101u;                                /* LUMINANCE_ALPHA */
        case 99: return 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];        /* RGB */
        default: return (uint32_t)p[3] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    }
}
static int stride(int kind) { return kind <= 97 ? 1 : kind - 96; }

jvoid NativeM3g_To565(FNIEnv *env, jobject src, jint off, jint kind, jint n, jobject dst, jint dOff)
{
    (void)env;
    int k = stride(kind);
    if (off < 0 || n < 0 || dOff < 0 || (uint32_t)(off + n * k) > length(src) || (uint32_t)(dOff + n) > length(dst)) return;
    const uint8_t *p = (const uint8_t *)data(src) + off;
    uint16_t *d = (uint16_t *)((JArray *)dst)->getData() + dOff;
    for (int i = 0; i < n; i++, p += k) d[i] = pix_mem(texel(p, kind));
}

jvoid NativeM3g_ToARGB(FNIEnv *env, jobject src, jint off, jint kind, jint n, jobject dst, jint dOff)
{
    (void)env;
    int k = stride(kind);
    if (off < 0 || n < 0 || dOff < 0 || (uint32_t)(off + n * k) > length(src) || (uint32_t)(dOff + n) > length(dst)) return;
    const uint8_t *p = (const uint8_t *)data(src) + off;
    uint32_t *d = (uint32_t *)((JArray *)dst)->getData() + dOff;
    for (int i = 0; i < n; i++, p += k) d[i] = texel(p, kind);
}

jvoid NativeM3g_ScreenTo565(FNIEnv *env, jobject src, jobject dst, jint n)
{
    (void)env;
    if (length(src) < (uint32_t)n * 2 || length(dst) < (uint32_t)n) return;
    memcpy(((JArray *)dst)->getData(), data(src), (size_t)n * 2);
}

jvoid NativeM3g_RgbToScreen(FNIEnv *env, jobject src, jobject dst, jint n)
{
    (void)env;
    if (length(dst) < (uint32_t)n * 2 || length(src) < (uint32_t)n) return;
    uint16_t *d = (uint16_t *)((JArray *)dst)->getData();
    if (size(src) == 2) memcpy(d, data(src), (size_t)n * 2);
    else if (size(src) == 4) for (int i = 0; i < n; i++) d[i] = pix_mem(((const uint32_t *)data(src))[i]);
}

/* Texels in the form that is the quickest to draw: in block order, and images with alpha that is only on or off
 * as 565 with a colour key. info = { format, ws, hs, tiled, binary, key }, in: format, ws, hs. */
jobject NativeM3g_Optimize(FNIEnv *env, jobject px, jobject pal, jobject info, jbool alpha)
{
    int32_t *f = ints(info);
    m3g::Texture t;
    memset(&t, 0, sizeof t);
    t.fmt = (uint8_t)f[0]; t.ws = (uint8_t)f[1]; t.hs = (uint8_t)f[2];
    uint32_t n = 1u << (t.ws + t.hs);
    if (length(px) < n) return px;
    f[3] = f[4] = f[5] = 0;
    if (alpha) {
        const uint32_t *p = (const uint32_t *)data(t.fmt == m3g::TEX_PAL8 ? pal : px);
        uint32_t m = t.fmt == m3g::TEX_PAL8 ? length(pal) : t.fmt == m3g::TEX_8888 ? n : 0, i = 0;
        while (i < m && ((p[i] >> 24) == 0 || (p[i] >> 24) == 255)) i++;
        f[4] = m != 0 && i == m;
    }
    if (f[4] && t.fmt == m3g::TEX_8888) {
        const uint32_t *p = (const uint32_t *)data(px);
        uint8_t *used = (uint8_t *)heap_caps_calloc(8192, 1, MALLOC_CAP_SPIRAM);
        jshortArray o = used ? env->newShortArray(n) : NULL;
        if (o) {
            for (uint32_t i = 0; i < n; i++) if (p[i] >> 24) { uint16_t c = pix_mem(p[i]); used[c >> 3] |= (uint8_t)(1 << (c & 7)); }
            uint32_t key = 0;
            while (key < 65536 && (used[key >> 3] >> (key & 7) & 1)) key++;
            if (key < 65536) {
                uint16_t *d = (uint16_t *)o->getData();
                for (uint32_t i = 0; i < n; i++) d[i] = (p[i] >> 24) ? pix_mem(p[i]) : (uint16_t)key;
                px = o;
                t.fmt = m3g::TEX_565K;
                f[0] = m3g::TEX_565K; f[5] = (int32_t)key;
            }
        }
        if (used) heap_caps_free(used);
    }
    else if (t.fmt == m3g::TEX_8888) {                              /* translucent */
        jintArray o = env->newIntArray(n);
        if (o) {
            const uint32_t *p = (const uint32_t *)data(px);
            uint32_t *d = (uint32_t *)o->getData();
            for (uint32_t i = 0; i < n; i++) d[i] = (p[i] & 0xFF000000u) | ((p[i] >> 24) + 4) >> 3 << 16 | pix_mem(p[i]);
            px = o;
            t.fmt = m3g::TEX_565A;
            f[0] = m3g::TEX_565A;
        }
    }
    if (t.ws >= 4 && t.hs >= 3) {
        t.tiled = 1;
        jobject o = t.fmt == m3g::TEX_PAL8 ? (jobject)env->newByteArray(n) : (t.fmt == m3g::TEX_8888 || t.fmt == m3g::TEX_565A) ? (jobject)env->newIntArray(n) : (jobject)env->newShortArray(n);
        if (o) { m3g::tile(t, data(px), ((JArray *)o)->getData()); px = o; f[3] = 1; }
    }
    return px;
}

/* ---- deformed meshes --------------------------------------------------------------------------- */
jvoid NativeM3g_Morph(FNIEnv *env, jobject base, jobject targets, jobject wo, jobject out)
{
    (void)env;
    uint32_t n = length(base), sz = size(base), nt = length(targets);
    if (length(out) < n || length(wo) < nt) return;
    const void *b = data(base);
    float *o = floats(out);
    const float *w = floats(wo);
    float keep = 1;
    for (uint32_t t = 0; t < nt; t++) if (((jobject *)((JArray *)targets)->getData())[t]) keep -= w[t];
    for (uint32_t i = 0; i < n; i++) o[i] = elem(b, sz, i) * keep;
    for (uint32_t t = 0; t < nt; t++) {
        jobject a = ((jobject *)((JArray *)targets)->getData())[t];
        if (!a || w[t] == 0 || length(a) < n) continue;
        const void *p = data(a);
        for (uint32_t i = 0; i < n; i++) o[i] += elem(p, sz, i) * w[t];
    }
}

jvoid NativeM3g_MorphColors(FNIEnv *env, jobject base, jobject targets, jobject wo, jobject out)
{
    (void)env;
    uint32_t n = length(base), nt = length(targets);
    if (length(out) < n) return;
    const uint8_t *b = (const uint8_t *)data(base);
    uint8_t *o = (uint8_t *)((JArray *)out)->getData();
    const float *w = floats(wo);
    jobject *ts = (jobject *)((JArray *)targets)->getData();
    for (uint32_t i = 0; i < n; i++) {
        float v = b[i];
        for (uint32_t t = 0; t < nt; t++) if (ts[t] && length(ts[t]) >= n) v += (((const uint8_t *)data(ts[t]))[i] - (float)b[i]) * w[t];
        o[i] = v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5f);
    }
}

jvoid NativeM3g_Skin(FNIEnv *env, jobject pos, jobject sb, jobject bones, jobject mats, jobject out, jbool normal)
{
    (void)env;
    uint32_t n = length(pos) / 3, sz = size(pos), nb = length(bones) / 3;
    if (length(out) < 3 * n) return;
    const void *p = data(pos);
    const float *s = floats(sb);
    float *o = floats(out);
    if (!bones) {                                                   /* scale and bias only */
        for (uint32_t i = 0; i < n; i++) for (uint32_t k = 0; k < 3; k++) o[3 * i + k] = elem(p, sz, 3 * i + k) * s[0] + s[1 + k];
        return;
    }
    const int32_t *b = ints(bones);
    const float *M = floats(mats);
    float *sum = (float *)heap_caps_calloc(n, sizeof(float), MALLOC_CAP_SPIRAM);
    if (!sum) return;
    memset(o, 0, n * 12);
    for (uint32_t q = 0; q < nb; q++) {
        const float *m = M + 16 * q, w = (float)b[3 * q + 2];
        for (uint32_t i = (uint32_t)b[3 * q], e = i + (uint32_t)b[3 * q + 1]; i < e && i < n; i++) {
            float v[3];
            for (uint32_t k = 0; k < 3; k++) v[k] = elem(p, sz, 3 * i + k) * s[0] + s[1 + k];
            for (int k = 0; k < 3; k++) o[3 * i + k] += w * (m[4 * k] * v[0] + m[4 * k + 1] * v[1] + m[4 * k + 2] * v[2] + (normal ? 0 : m[4 * k + 3]));
            sum[i] += w;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        if (sum[i] > 0) { float k = 1 / sum[i]; o[3 * i] *= k; o[3 * i + 1] *= k; o[3 * i + 2] *= k; }
        else for (uint32_t k = 0; k < 3; k++) o[3 * i + k] = elem(p, sz, 3 * i + k) * s[0] + s[1 + k];
    }
    heap_caps_free(sum);
}

jbool NativeM3g_Pick(FNIEnv *env, jobject pos, jobject idx, jint first, jobject strips, jobject ray, jobject res, jobject tri, jint cull)
{
    (void)env;
    const void *p = data(pos);
    const uint16_t *ix = (const uint16_t *)data(idx);
    const int32_t *st = ints(strips);
    uint32_t sz = size(pos), ns = length(strips), verts = length(pos) / 3;
    const float *r = floats(ray), *O = r, *D = r + 4;
    float *best = floats(res);
    bool hit = false;
    uint32_t at = 0;
    for (uint32_t s = 0; s < ns; at += (uint32_t)st[s], s++) for (int32_t i = 0; i + 2 < st[s]; i++) {
        float v[3][3];
        bool ok = true;
        for (int k = 0; k < 3; k++) {
            uint32_t j = ix ? ix[at + (uint32_t)(i + k)] : (uint32_t)first + at + (uint32_t)(i + k);
            if (j >= verts) { ok = false; break; }
            for (uint32_t q = 0; q < 3; q++) v[k][q] = elem(p, sz, 3 * j + q);
        }
        if (!ok) break;
        float e1[3], e2[3], t[3];
        for (int q = 0; q < 3; q++) { e1[q] = v[1][q] - v[0][q]; e2[q] = v[2][q] - v[0][q]; t[q] = O[q] - v[0][q]; }
        float px = D[1] * e2[2] - D[2] * e2[1], py = D[2] * e2[0] - D[0] * e2[2], pz = D[0] * e2[1] - D[1] * e2[0];
        float det = e1[0] * px + e1[1] * py + e1[2] * pz;
        if (det == 0) continue;
        bool front = ((det > 0) != ((i & 1) != 0)) != ((cull & 4) != 0);        /* counterclockwise as seen from the origin */
        if (((cull & 3) == 1 && !front) || ((cull & 3) == 2 && front)) continue;
        float inv = 1 / det, b1 = (t[0] * px + t[1] * py + t[2] * pz) * inv;
        if (b1 < 0 || b1 > 1) continue;
        float qx = t[1] * e1[2] - t[2] * e1[1], qy = t[2] * e1[0] - t[0] * e1[2], qz = t[0] * e1[1] - t[1] * e1[0];
        float b2 = (D[0] * qx + D[1] * qy + D[2] * qz) * inv;
        if (b2 < 0 || b1 + b2 > 1) continue;
        float d = (e2[0] * qx + e2[1] * qy + e2[2] * qz) * inv;
        if (d < 0 || d >= best[0]) continue;
        best[0] = d; best[1] = b1; best[2] = b2;
        ints(tri)[0] = (int32_t)at + i;
        hit = true;
    }
    return hit;
}
