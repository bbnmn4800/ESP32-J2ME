#include "j2me_jar.h"

#include <stdlib.h>
#include <string.h>

#include "flint_system_api.h"

using namespace FlintAPI::IO;

#include "miniz.h"

/* ROM miniz (present on the S3 and the P4). Its own mem_to_mem function keeps 11 KB of state on the
 * stack, too much for the main task. */
size_t j2me_inflate(void *out, size_t outLen, const void *src, size_t srcLen, bool zlib)
{
    tinfl_decompressor *d = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
    if (!d) return J2ME_INFLATE_FAILED;
    tinfl_init(d);
    tinfl_status st = tinfl_decompress(d, (const mz_uint8 *)src, &srcLen, (mz_uint8 *)out, (mz_uint8 *)out, &outLen,
        TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF | (zlib ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0));
    free(d);
    return st == TINFL_STATUS_DONE ? outLen : J2ME_INFLATE_FAILED;
}

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void wr32(uint8_t *p, uint32_t v) { wr16(p, v); wr16(p + 2, v >> 16); }

/* ------------------------------------------------------------------------------------------ */
/* Central directory                                                                           */
typedef struct {
    FileHandle fh;
    uint32_t   fileSize;
    uint8_t   *cd;          /* whole central directory */
    uint32_t   cdSize;
    uint32_t   count;
} JarDir;

typedef struct {
    uint16_t method;
    uint32_t crc, csize, usize, lho;
    const char *name;
    uint16_t nameLen;
} JarEntry;

static bool readAt(FileHandle fh, uint32_t off, void *buf, uint32_t n)
{
    uint32_t br = 0;
    if (fseek(fh, off) != FILE_RESULT_OK) return false;
    if (fread(fh, buf, n, &br) != FILE_RESULT_OK) return false;
    return br == n;
}

static void jar_close(JarDir *d)
{
    if (d->fh) fclose(d->fh);
    free(d->cd);
    memset(d, 0, sizeof *d);
}

static bool jar_open(const char *path, JarDir *d)
{
    memset(d, 0, sizeof *d);
    d->fh = fopen(path, FILE_MODE_READ);
    if (!d->fh) return false;
    d->fileSize = fsize(d->fh);
    if (d->fileSize < 22) { jar_close(d); return false; }

    /* EOCD: last 22 bytes + up to 64 KiB of comment */
    uint32_t tail = d->fileSize < 22 + 65535 ? d->fileSize : 22 + 65535;
    uint8_t *t = (uint8_t *)malloc(tail);
    if (!t || !readAt(d->fh, d->fileSize - tail, t, tail)) { free(t); jar_close(d); return false; }
    int32_t eocd = -1;
    for (int32_t i = (int32_t)tail - 22; i >= 0; i--)
        if (t[i] == 0x50 && t[i + 1] == 0x4B && t[i + 2] == 0x05 && t[i + 3] == 0x06) { eocd = i; break; }
    if (eocd < 0) { free(t); jar_close(d); return false; }
    d->count = rd16(t + eocd + 10);
    d->cdSize = rd32(t + eocd + 12);
    uint32_t cdOff = rd32(t + eocd + 16);
    free(t);
    if (d->cdSize == 0 || cdOff + d->cdSize > d->fileSize) { jar_close(d); return false; }
    d->cd = (uint8_t *)malloc(d->cdSize);
    if (!d->cd || !readAt(d->fh, cdOff, d->cd, d->cdSize)) { jar_close(d); return false; }
    return true;
}

/* Iterate: *pos starts at 0; returns false at the end. */
static bool jar_next(const JarDir *d, uint32_t *pos, JarEntry *e)
{
    const uint8_t *p = d->cd + *pos;
    if (*pos + 46 > d->cdSize || rd32(p) != 0x02014B50) return false;
    e->method = rd16(p + 10);
    e->crc = rd32(p + 16);
    e->csize = rd32(p + 20);
    e->usize = rd32(p + 24);
    e->nameLen = rd16(p + 28);
    uint16_t extra = rd16(p + 30), cmt = rd16(p + 32);
    e->lho = rd32(p + 42);
    e->name = (const char *)(p + 46);
    if (*pos + 46 + e->nameLen > d->cdSize) return false;
    *pos += 46 + e->nameLen + extra + cmt;
    return true;
}

static bool jar_find(const JarDir *d, const char *name, JarEntry *e)
{
    if (name[0] == '/') name++;
    size_t n = strlen(name);
    uint32_t pos = 0;
    while (jar_next(d, &pos, e))
        if (e->nameLen == n && memcmp(e->name, name, n) == 0) return true;
    return false;
}

/* Returns malloc'd data (+1 NUL byte). */
static uint8_t *jar_read(const JarDir *d, const JarEntry *e, uint32_t *len)
{
    uint8_t lh[30];
    if (!readAt(d->fh, e->lho, lh, 30) || rd32(lh) != 0x04034B50) return NULL;
    uint32_t dataOff = e->lho + 30 + rd16(lh + 26) + rd16(lh + 28);
    uint8_t *out = (uint8_t *)malloc(e->usize + 1);
    if (!out) return NULL;
    if (e->method == 0) {
        if (!readAt(d->fh, dataOff, out, e->usize)) { free(out); return NULL; }
    } else if (e->method == 8) {
        uint8_t *src = (uint8_t *)malloc(e->csize ? e->csize : 1);
        if (!src || !readAt(d->fh, dataOff, src, e->csize)) { free(src); free(out); return NULL; }
        size_t got = e->usize ? j2me_inflate(out, e->usize, src, e->csize, false) : 0;
        free(src);
        if (got == J2ME_INFLATE_FAILED || got != e->usize) { free(out); return NULL; }
    } else { free(out); return NULL; }
    out[e->usize] = 0;
    if (len) *len = e->usize;
    return out;
}

uint8_t *j2me_jar_read_entry(const char *jarPath, const char *name, uint32_t *len)
{
    JarDir d;
    if (!jar_open(jarPath, &d)) return NULL;
    JarEntry e;
    uint8_t *r = jar_find(&d, name, &e) ? jar_read(&d, &e, len) : NULL;
    jar_close(&d);
    return r;
}

/* ------------------------------------------------------------------------------------------ */
/* Repack                                                                                      */
static bool put(FileHandle fh, const void *p, uint32_t n)
{
    uint32_t bw = 0;
    return fwrite(fh, (void *)p, n, &bw) == FILE_RESULT_OK && bw == n;
}

static void seterr(char *err, int errLen, const char *a, const char *b)
{
    if (!err || errLen <= 0) return;
    int i = 0;
    while (a && *a && i < errLen - 1) err[i++] = *a++;
    while (b && *b && i < errLen - 1) err[i++] = *b++;
    err[i] = 0;
}

bool j2me_jar_repack(const char *src, const char *dst, char *err, int errLen)
{
    JarDir d;
    if (!jar_open(src, &d)) { seterr(err, errLen, "not a zip/jar: ", src); return false; }

    char tmp[FILE_NAME_BUFF_SIZE];
    size_t dl = strlen(dst);
    if (dl + 5 > sizeof tmp) { jar_close(&d); seterr(err, errLen, "path too long", NULL); return false; }
    memcpy(tmp, dst, dl); memcpy(tmp + dl, ".tmp", 5);
    fremove(tmp);
    FileHandle out = fopen(tmp, (FileMode)(FILE_MODE_WRITE | FILE_MODE_CREATE_ALWAYS));
    if (!out) { jar_close(&d); seterr(err, errLen, "cannot create ", tmp); return false; }

    /* new central directory, built in RAM while the entries are written */
    uint8_t *cd = (uint8_t *)malloc(d.cdSize + 64);
    uint32_t cdLen = 0, written = 0, count = 0;
    bool ok = cd != NULL;
    uint32_t pos = 0;
    JarEntry e;
    while (ok && jar_next(&d, &pos, &e)) {
        if (e.nameLen && e.name[e.nameLen - 1] == '/') continue;          /* directory entry */
        uint32_t len = 0;
        uint8_t *data = jar_read(&d, &e, &len);
        if (!data) {
            char nm[64]; int n = e.nameLen < 63 ? e.nameLen : 63;
            memcpy(nm, e.name, n); nm[n] = 0;
            seterr(err, errLen, "cannot unpack ", nm); ok = false; break;
        }
        uint8_t lh[30] = {0};
        wr32(lh, 0x04034B50); wr16(lh + 4, 10); wr16(lh + 8, 0);
        wr32(lh + 14, e.crc); wr32(lh + 18, len); wr32(lh + 22, len); wr16(lh + 26, e.nameLen);
        ok = put(out, lh, 30) && put(out, e.name, e.nameLen) && put(out, data, len);
        free(data);
        if (!ok) { seterr(err, errLen, "write failed (card full?)", NULL); break; }

        uint8_t *c = cd + cdLen;                                          /* 46 + name <= source size */
        memset(c, 0, 46);
        wr32(c, 0x02014B50); wr16(c + 4, 20); wr16(c + 6, 10);
        wr32(c + 16, e.crc); wr32(c + 20, len); wr32(c + 24, len); wr16(c + 28, e.nameLen);
        wr32(c + 42, written);
        memcpy(c + 46, e.name, e.nameLen);
        cdLen += 46 + e.nameLen;
        written += 30 + e.nameLen + len;
        count++;
    }
    if (ok) {
        uint8_t eocd[22] = {0};
        wr32(eocd, 0x06054B50);
        wr16(eocd + 8, count); wr16(eocd + 10, count);
        wr32(eocd + 12, cdLen); wr32(eocd + 16, written);
        ok = put(out, cd, cdLen) && put(out, eocd, 22);
        if (!ok) seterr(err, errLen, "write failed (card full?)", NULL);
    }
    free(cd);
    jar_close(&d);
    if (fclose(out) != FILE_RESULT_OK) ok = false;
    if (!ok) { fremove(tmp); return false; }
    fremove(dst);
    if (frename(tmp, dst) != FILE_RESULT_OK) { seterr(err, errLen, "rename failed: ", dst); return false; }
    return true;
}

/* Program-jar resources                                                                       */
static char s_resPath[FILE_NAME_BUFF_SIZE];

void j2me_res_set_jar(const char *jarPath)
{
    s_resPath[0] = 0;
    if (jarPath && strlen(jarPath) < sizeof s_resPath) strcpy(s_resPath, jarPath);
}

bool j2me_res_find(const char *name, J2meRes *res)
{
    if (!s_resPath[0]) return false;
    JarFile *jar = JarFile::get(s_resPath);
    if (!jar) return false;
    if (name[0] == '/') name++;
    JarFile::Entry *e = jar->find(name, (uint32_t)strlen(name));
    if (!e || (e->method != 0 && e->method != 8)) return false;
    res->jar = jar; res->entry = e; res->size = e->size;
    return true;
}

bool j2me_res_load(const J2meRes *res, void *out)
{
    JarFile::Entry *e = res->entry;
    if (e->size == 0) return true;
    if (e->method == 0) return res->jar->readData(e, out);
    bool owned;
    const uint8_t *src = res->jar->data(e, &owned);
    if (!src) return false;
    size_t got = j2me_inflate(out, e->size, src, e->packedSize, false);
    if (owned) FlintAPI::System::free((void *)src);
    return got == e->size;
}
