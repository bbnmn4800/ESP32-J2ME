#include "flint_native_png.h"
#include "j2me_jar.h"
#include "flint_array_object.h"
#include "pix565.h"
#include <stdlib.h>
#include <string.h>


static inline uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline int paeth(int a, int b, int c) {
    int pa = b - c, pb = a - c, pc = pa + pb;
    if(pa < 0) pa = -pa;
    if(pb < 0) pb = -pb;
    if(pc < 0) pc = -pc;
    if(pa <= pb && pa <= pc) return a;
    return (pb <= pc) ? b : c;
}

typedef struct {
    int W, H, depth, type;                  /* type: PNG colour type */
    uint16_t pal[256];                      /* palette / gray levels as stored pixels */
    uint8_t palA[256];                      /* 4-bit alpha of each */
    bool hasKey;
    int keyR, keyG, keyB;                   /* tRNS colour key (types 0 and 2), in sample units */
    uint16_t *out;
    uint8_t *alpha;                         /* NULL: no alpha plane */
} Png;

static inline void put(Png *p, int x, int y, uint16_t mem, uint32_t a4) {
    uint32_t i = (uint32_t)(y * p->W + x);
    p->out[i] = mem;
    if(p->alpha) p->alpha[i >> 1] |= (uint8_t)(a4 << ((i & 1) * 4));
}

/* One unfiltered row of a (sub)image: pixel k goes to column x0 + k * dx of row y. */
static void row(Png *p, const uint8_t *r, int n, int x0, int dx, int y) {
    int s = (p->depth == 16) ? 2 : 1;       /* bytes per sample; 16-bit samples: high byte */
    switch(p->type) {
        case 0:
            if(p->depth == 16) {
                for(int k = 0, x = x0; k < n; k++, x += dx) {
                    int v = (r[2 * k] << 8) | r[2 * k + 1];
                    put(p, x, y, pix_mem((uint32_t)r[2 * k] * 0x010101u), (p->hasKey && v == p->keyR) ? 0 : 15);
                }
                break;
            }
            /* fall through: up to 8 bits a gray level is looked up like a palette index */
        case 3:
            if(p->depth == 8) for(int k = 0, x = x0; k < n; k++, x += dx) put(p, x, y, p->pal[r[k]], p->palA[r[k]]);
            else {
                int mask = (1 << p->depth) - 1;
                for(int k = 0, x = x0; k < n; k++, x += dx) {
                    int bit = k * p->depth;
                    int v = (r[bit >> 3] >> (8 - p->depth - (bit & 7))) & mask;
                    put(p, x, y, p->pal[v], p->palA[v]);
                }
            }
            break;
        case 2:
            for(int k = 0, x = x0; k < n; k++, x += dx, r += 3 * s) {
                uint32_t a = 15;
                if(p->hasKey) {
                    int R = (s == 2) ? (r[0] << 8 | r[1]) : r[0], G = (s == 2) ? (r[2] << 8 | r[3]) : r[1], B = (s == 2) ? (r[4] << 8 | r[5]) : r[2];
                    if(R == p->keyR && G == p->keyG && B == p->keyB) a = 0;
                }
                put(p, x, y, pix_mem((uint32_t)r[0] << 16 | (uint32_t)r[s] << 8 | r[2 * s]), a);
            }
            break;
        case 4:
            for(int k = 0, x = x0; k < n; k++, x += dx, r += 2 * s) put(p, x, y, pix_mem((uint32_t)r[0] * 0x010101u), r[s] >> 4);
            break;
        default:
            for(int k = 0, x = x0; k < n; k++, x += dx, r += 4 * s)
                put(p, x, y, pix_mem((uint32_t)r[0] << 16 | (uint32_t)r[s] << 8 | r[2 * s]), r[3 * s] >> 4);
            break;
    }
}

/* Undo the row filter in place; prev = previous row of the same pass or NULL. */
static void unfilter(uint8_t *cur, const uint8_t *prev, int n, int bpp, int ft) {
    switch(ft) {
        case 1:
            for(int x = bpp; x < n; x++) cur[x] = (uint8_t)(cur[x] + cur[x - bpp]);
            break;
        case 2:
            if(prev) for(int x = 0; x < n; x++) cur[x] = (uint8_t)(cur[x] + prev[x]);
            break;
        case 3:
            for(int x = 0; x < n; x++) cur[x] = (uint8_t)(cur[x] + (((x >= bpp ? cur[x - bpp] : 0) + (prev ? prev[x] : 0)) >> 1));
            break;
        case 4:
            if(!prev) { for(int x = bpp; x < n; x++) cur[x] = (uint8_t)(cur[x] + cur[x - bpp]); break; }
            for(int x = 0; x < bpp && x < n; x++) cur[x] = (uint8_t)(cur[x] + prev[x]);
            for(int x = bpp; x < n; x++) cur[x] = (uint8_t)(cur[x] + paeth(cur[x - bpp], prev[x], prev[x - bpp]));
            break;
        default: break;
    }
}

jobject NativePng_Decode(FNIEnv *env, jobject inObj, jint off, jint len, jobject whObj) {
    if(inObj == NULL || whObj == NULL) return NULL;
    jbyteArray inArr = (jbyteArray)inObj;
    if(off < 0 || len < 8 || (uint32_t)(off + len) > inArr->getLength()) return NULL;
    const uint8_t *png = (const uint8_t *)inArr->getData() + off;
    static const uint8_t SIG[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if(memcmp(png, SIG, 4)) return NULL;

    Png p;
    memset(&p, 0, sizeof(p));
    memset(p.palA, 15, sizeof(p.palA));
    int interlace = 0, palCount = 0;
    const uint8_t *plte = NULL, *trns = NULL;
    uint32_t trnsLen = 0;
    uint8_t *idat = NULL;
    const uint8_t *first = NULL;            /* a single IDAT chunk is inflated where it is */
    size_t idatLen = 0, idatCap = 0;
    bool haveIHDR = false;

    for(uint32_t pos = 8; pos + 12 <= (uint32_t)len; ) {
        uint32_t clen = be32(png + pos);
        const uint8_t *type = png + pos + 4, *data = png + pos + 8;
        if((uint64_t)pos + 8 + clen > (uint32_t)len) {              /* truncated file: use what is there */
            if(memcmp(type, "IDAT", 4)) break;
            clen = (uint32_t)len - pos - 8;
        }
        if(!memcmp(type, "IHDR", 4) && clen >= 13) {
            p.W = (int)be32(data); p.H = (int)be32(data + 4);
            p.depth = data[8]; p.type = data[9]; interlace = data[12];
            haveIHDR = true;
        }
        else if(!memcmp(type, "PLTE", 4)) { plte = data; palCount = (int)(clen / 3); if(palCount > 256) palCount = 256; }
        else if(!memcmp(type, "tRNS", 4)) { trns = data; trnsLen = clen; }
        else if(!memcmp(type, "IDAT", 4)) {
            if(idatLen == 0) { first = data; idatLen = clen; }
            else {
                if(idatLen + clen > idatCap) {
                    size_t cap = (idatLen + clen) * 2 + 1024;
                    uint8_t *n = (uint8_t *)realloc(idat, cap);
                    if(!n) { free(idat); return NULL; }
                    if(!idat) memcpy(n, first, idatLen);
                    idat = n; idatCap = cap;
                }
                memcpy(idat + idatLen, data, clen);
                idatLen += clen;
            }
        }
        else if(!memcmp(type, "IEND", 4)) break;
        pos += 12 + clen;
    }
    int channels = (p.type == 0 || p.type == 3) ? 1 : (p.type == 2) ? 3 : (p.type == 4) ? 2 : (p.type == 6) ? 4 : 0;
    bool depthOk = (p.depth == 8) || (p.depth == 16 && p.type != 3) ||
                   ((p.depth == 1 || p.depth == 2 || p.depth == 4) && (p.type == 0 || p.type == 3));
    if(!haveIHDR || p.W <= 0 || p.H <= 0 || p.W > 2048 || p.H > 2048 || interlace > 1 || idatLen == 0 || !channels || !depthOk) {
        free(idat);
        return NULL;
    }

    bool hasAlpha = (p.type == 4 || p.type == 6);
    if(p.type == 3) {
        for(int i = 0; i < 256; i++) p.pal[i] = pix_mem(i < palCount && plte ? (uint32_t)plte[3 * i] << 16 | (uint32_t)plte[3 * i + 1] << 8 | plte[3 * i + 2] : 0);
        for(uint32_t i = 0; i < trnsLen && i < 256; i++) { p.palA[i] = trns[i] >> 4; hasAlpha = true; }
    }
    else if(p.type == 0) {
        if(p.depth <= 8) {
            int max = (1 << p.depth) - 1;
            for(int i = 0; i <= max; i++) p.pal[i] = pix_mem((uint32_t)(i * 255 / max) * 0x010101u);
        }
        if(trnsLen >= 2) {
            p.hasKey = hasAlpha = true;
            p.keyR = (trns[0] << 8) | trns[1];
            if(p.depth <= 8) p.palA[p.keyR & 255] = 0;
        }
    }
    else if(p.type == 2 && trnsLen >= 6) {
        p.hasKey = hasAlpha = true;
        p.keyR = (trns[0] << 8) | trns[1]; p.keyG = (trns[2] << 8) | trns[3]; p.keyB = (trns[4] << 8) | trns[5];
    }

    /* passes: the image itself, or the seven Adam7 ones */
    static const uint8_t A7[7][4] = { {0,0,8,8}, {4,0,8,8}, {0,4,4,8}, {2,0,4,4}, {0,2,2,4}, {1,0,2,2}, {0,1,1,2} };
    int bits = channels * p.depth, bpp = (bits + 7) / 8;
    int passes = interlace ? 7 : 1;
    size_t expanded = 0;
    for(int i = 0; i < passes; i++) {
        int x0 = interlace ? A7[i][0] : 0, y0 = interlace ? A7[i][1] : 0, dx = interlace ? A7[i][2] : 1, dy = interlace ? A7[i][3] : 1;
        int w = (p.W - x0 + dx - 1) / dx, h = (p.H - y0 + dy - 1) / dy;
        if(w > 0 && h > 0) expanded += (size_t)h * (1 + ((size_t)w * bits + 7) / 8);
    }
    uint8_t *raw = (uint8_t *)malloc(expanded);
    if(!raw) { free(idat); return NULL; }
    size_t got = j2me_inflate(raw, expanded, idat ? idat : first, idatLen, true);
    free(idat);
    if(got == J2ME_INFLATE_FAILED) { free(raw); return NULL; }
    if(got < expanded) memset(raw + got, 0, expanded - got);

    size_t n = (size_t)p.W * p.H, aBytes = hasAlpha ? (n + 1) >> 1 : 0;
    jbyteArray outArr = env->newByteArray((uint32_t)(n * 2 + aBytes));
    if(outArr == NULL) { free(raw); return NULL; }
    p.out = (uint16_t *)outArr->getData();
    p.alpha = hasAlpha ? (uint8_t *)p.out + n * 2 : NULL;           /* (zeroed by newByteArray) */
    uint8_t *src = raw;
    for(int i = 0; i < passes; i++) {
        int x0 = interlace ? A7[i][0] : 0, y0 = interlace ? A7[i][1] : 0, dx = interlace ? A7[i][2] : 1, dy = interlace ? A7[i][3] : 1;
        int w = (p.W - x0 + dx - 1) / dx, h = (p.H - y0 + dy - 1) / dy;
        if(w <= 0 || h <= 0) continue;
        int rowBytes = (int)(((size_t)w * bits + 7) / 8);
        uint8_t *prev = NULL;
        for(int k = 0; k < h; k++, src += rowBytes + 1) {
            unfilter(src + 1, prev, rowBytes, bpp, src[0]);
            row(&p, src + 1, w, x0, dx, y0 + k * dy);
            prev = src + 1;
        }
    }
    free(raw);

    /* An alpha channel that is opaque everywhere (common in exported PNGs) is dropped: such images
     * blit with a straight row copy instead of per-pixel alpha tests. */
    if(hasAlpha) {
        bool opaque = true;
        size_t full = n >> 1;
        for(size_t i = 0; i < full && opaque; i++) if(p.alpha[i] != 0xFF) opaque = false;
        if(opaque && (n & 1) && (p.alpha[full] & 0x0F) != 0x0F) opaque = false;
        if(opaque) hasAlpha = false;
    }
    int32_t *whp = ((jintArray)whObj)->getData();
    whp[0] = p.W; whp[1] = p.H; whp[2] = hasAlpha ? 3 : 2;
    return outArr;
}
