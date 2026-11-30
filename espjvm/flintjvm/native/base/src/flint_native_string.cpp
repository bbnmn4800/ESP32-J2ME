
#include <string.h>
#include "flint.h"
#include "flint_java_string.h"
#include "flint_array_object.h"
#include "flint_native_string.h"
#include "flint_native_character.h"

/* Strings hold either Latin-1 bytes (coder 0) or UTF-16LE pairs (coder 1). A string whose
 * characters all fit in Latin-1 is always stored as Latin-1, so equal strings have equal coders. */
struct Chars {
    const uint8_t *d;
    uint32_t n;
    uint8_t coder;

    uint16_t at(uint32_t i) const {
        return coder ? (uint16_t)(d[2 * i] | (d[2 * i + 1] << 8)) : d[i];
    }
};

static inline void put(uint8_t *d, uint8_t coder, uint32_t i, uint16_t c) {
    if(coder) { d[2 * i] = (uint8_t)c; d[2 * i + 1] = (uint8_t)(c >> 8); }
    else d[i] = (uint8_t)c;
}

static Chars view(jstring s) {
    Chars r;
    JByteArray *v = s->getValue();
    r.coder = s->getCoder();
    r.d = (const uint8_t *)v->getData();
    r.n = v->getLength() >> r.coder;
    return r;
}

static void throwNpe(FNIEnv *env) {
    env->throwNew(env->findClass("java/lang/NullPointerException"));
}

static void throwIndex(FNIEnv *env, const char *cls, int32_t index, int32_t length) {
    env->throwNew(env->findClass(cls), "Index %d out of bounds for length %d", (int)index, (int)length);
}

#define SIOOBE "java/lang/StringIndexOutOfBoundsException"

static jbyteArray newBytes(FNIEnv *env, uint32_t n) {
    Flint *flint = ((FExec *)env)->getFlint();
    return (jbyteArray)flint->newArray((FExec *)env, flint->getByteArrayClass((FExec *)env), n);
}

static jstring newStr(FNIEnv *env, uint32_t n, uint8_t coder, uint8_t **data) {
    Flint *flint = ((FExec *)env)->getFlint();
    jstring str = (jstring)flint->newObject((FExec *)env, flint->getStringClass((FExec *)env));
    if(str == NULL) return NULL;
    jbyteArray v = newBytes(env, n << coder);
    if(v == NULL) return NULL;
    str->setValue(v);
    str->setCoder(coder);
    *data = (uint8_t *)v->getData();
    return str;
}

/* A new string from part of `c`, as Latin-1 when possible. */
static jstring makeString(FNIEnv *env, const Chars &c, uint32_t start, uint32_t n) {
    uint8_t coder = 0;
    if(c.coder) for(uint32_t i = 0; i < n; i++) if(c.d[2 * (start + i) + 1]) { coder = 1; break; }
    uint8_t *out;
    jstring str = newStr(env, n, coder, &out);
    if(str == NULL) return NULL;
    if(coder == c.coder) memcpy(out, c.d + (start << coder), n << coder);
    else for(uint32_t i = 0; i < n; i++) out[i] = c.d[2 * (start + i)];
    return str;
}

static uint32_t formatLong(int64_t v, uint8_t *end) {
    uint64_t u = (v < 0) ? 0ull - (uint64_t)v : (uint64_t)v;
    uint8_t *p = end;
    /* 64-bit division is slow: peel off 9 digits at a time */
    while(u > 0xFFFFFFFFull) {
        uint32_t part = (uint32_t)(u % 1000000000u);
        u /= 1000000000u;
        for(int i = 0; i < 9; i++) { *--p = '0' + part % 10; part /= 10; }
    }
    uint32_t w = (uint32_t)u;
    do { *--p = '0' + w % 10; w /= 10; } while(w);
    if(v < 0) *--p = '-';
    return (uint32_t)(end - p);
}

jstring NativeString_Intern(FNIEnv *env, jstring obj) {
    return ((FExec *)env)->getFlint()->getConstString((FExec *)env, obj);
}

jint NativeString_CharAt(FNIEnv *env, jstring str, jint index) {
    Chars c = view(str);
    if((uint32_t)index >= c.n) { throwIndex(env, SIOOBE, index, c.n); return 0; }
    return c.at(index);
}

jbool NativeString_Equals(FNIEnv *env, jstring str, jobject other) {
    (void)env;
    if(str == (jstring)other) return true;
    if(other == NULL || other->type != str->type) return false;
    Chars a = view(str), b = view((jstring)other);
    return a.n == b.n && a.coder == b.coder && memcmp(a.d, b.d, a.n << a.coder) == 0;
}

static bool sameCI(uint16_t a, uint16_t b) {
    if(a == b) return true;
    a = CharToUpper(a); b = CharToUpper(b);
    return a == b || CharToLower(a) == CharToLower(b);
}

jbool NativeString_EqualsIgnoreCase(FNIEnv *env, jstring str, jstring other) {
    (void)env;
    if(other == NULL) return false;
    Chars a = view(str), b = view(other);
    if(a.n != b.n) return false;
    for(uint32_t i = 0; i < a.n; i++) if(!sameCI(a.at(i), b.at(i))) return false;
    return true;
}

jint NativeString_CompareTo(FNIEnv *env, jstring str, jstring other) {
    if(other == NULL) { throwNpe(env); return 0; }
    Chars a = view(str), b = view(other);
    uint32_t n = (a.n < b.n) ? a.n : b.n;
    for(uint32_t i = 0; i < n; i++) {
        int32_t d = (int32_t)a.at(i) - (int32_t)b.at(i);
        if(d) return d;
    }
    return (int32_t)a.n - (int32_t)b.n;
}

jint NativeString_CompareToIgnoreCase(FNIEnv *env, jstring str, jstring other) {
    if(other == NULL) { throwNpe(env); return 0; }
    Chars a = view(str), b = view(other);
    uint32_t n = (a.n < b.n) ? a.n : b.n;
    for(uint32_t i = 0; i < n; i++) {
        if(sameCI(a.at(i), b.at(i))) continue;
        return (int32_t)CharToLower(CharToUpper(a.at(i))) - (int32_t)CharToLower(CharToUpper(b.at(i)));
    }
    return (int32_t)a.n - (int32_t)b.n;
}

jint NativeString_HashCode(FNIEnv *env, jstring str) {
    (void)env;
    return (int32_t)str->getHashCode();
}

jint NativeString_IndexOfChar(FNIEnv *env, jstring str, jint ch, jint from) {
    (void)env;
    Chars c = view(str);
    if(from < 0) from = 0;
    if((uint32_t)from >= c.n || (uint32_t)ch > 0xFFFF) return -1;
    if(!c.coder) {
        if(ch > 255) return -1;
        const uint8_t *p = (const uint8_t *)memchr(c.d + from, ch, c.n - from);
        return p ? (int32_t)(p - c.d) : -1;
    }
    for(uint32_t i = from; i < c.n; i++) if(c.at(i) == ch) return i;
    return -1;
}

static bool matchAt(const Chars &c, uint32_t pos, const Chars &p) {
    if(c.coder == p.coder) return memcmp(c.d + (pos << c.coder), p.d, p.n << p.coder) == 0;
    for(uint32_t i = 0; i < p.n; i++) if(c.at(pos + i) != p.at(i)) return false;
    return true;
}

jint NativeString_IndexOfString(FNIEnv *env, jstring str, jstring other, jint from) {
    if(other == NULL) { throwNpe(env); return 0; }
    Chars c = view(str), p = view(other);
    if(from < 0) from = 0;
    if(p.n == 0) return ((uint32_t)from > c.n) ? (int32_t)c.n : from;
    for(uint32_t i = from; i + p.n <= c.n; i++) if(matchAt(c, i, p)) return i;
    return -1;
}

jint NativeString_LastIndexOfChar(FNIEnv *env, jstring str, jint ch, jint from) {
    (void)env;
    Chars c = view(str);
    if((uint32_t)ch > 0xFFFF) return -1;
    for(int32_t i = (from < (int32_t)c.n) ? from : (int32_t)c.n - 1; i >= 0; i--) if(c.at(i) == ch) return i;
    return -1;
}

jint NativeString_LastIndexOfString(FNIEnv *env, jstring str, jstring other, jint from) {
    if(other == NULL) { throwNpe(env); return 0; }
    Chars c = view(str), p = view(other);
    int32_t i = (int32_t)c.n - (int32_t)p.n;
    if(from < i) i = from;
    for(; i >= 0; i--) if(matchAt(c, i, p)) return i;
    return -1;
}

jbool NativeString_StartsWith(FNIEnv *env, jstring str, jstring prefix, jint offset) {
    if(prefix == NULL) { throwNpe(env); return false; }
    Chars c = view(str), p = view(prefix);
    if(offset < 0 || (uint32_t)offset > c.n || p.n > c.n - offset) return false;
    return matchAt(c, offset, p);
}

jbool NativeString_RegionMatches(FNIEnv *env, jstring str, jbool ignoreCase, jint off, jstring other, jint otherOff, jint len) {
    if(other == NULL) { throwNpe(env); return false; }
    Chars a = view(str), b = view(other);
    if(off < 0 || otherOff < 0 || (int64_t)off + len > (int64_t)a.n || (int64_t)otherOff + len > (int64_t)b.n) return false;
    for(int32_t i = 0; i < len; i++) {
        uint16_t x = a.at(off + i), y = b.at(otherOff + i);
        if(x != y && !(ignoreCase && sameCI(x, y))) return false;
    }
    return true;
}

jstring NativeString_Substring(FNIEnv *env, jstring str, jint begin, jint end) {
    Chars c = view(str);
    if(begin < 0 || (uint32_t)end > c.n || begin > end) {
        env->throwNew(env->findClass(SIOOBE), "begin %d, end %d, length %d", (int)begin, (int)end, (int)c.n);
        return NULL;
    }
    if(begin == 0 && (uint32_t)end == c.n) return str;
    return makeString(env, c, begin, end - begin);
}

jstring NativeString_Concat(FNIEnv *env, jstring str, jstring other) {
    if(other == NULL) { throwNpe(env); return NULL; }
    Chars a = view(str), b = view(other);
    if(b.n == 0) return str;
    uint8_t coder = a.coder | b.coder;
    uint8_t *out;
    jstring r = newStr(env, a.n + b.n, coder, &out);
    if(r == NULL) return NULL;
    if(a.coder == coder) memcpy(out, a.d, a.n << coder); else for(uint32_t i = 0; i < a.n; i++) put(out, coder, i, a.d[i]);
    if(b.coder == coder) memcpy(out + (a.n << coder), b.d, b.n << coder); else for(uint32_t i = 0; i < b.n; i++) put(out, coder, a.n + i, b.d[i]);
    return r;
}

/* Map every character; returns the same string when nothing changes. */
template <typename F>
static jstring mapString(FNIEnv *env, jstring str, F f) {
    Chars c = view(str);
    bool changed = false, wide = false;
    for(uint32_t i = 0; i < c.n; i++) {
        uint16_t o = c.at(i), m = f(o);
        if(m != o) changed = true;
        if(m > 255) wide = true;
    }
    if(!changed) return str;
    uint8_t *out;
    jstring r = newStr(env, c.n, wide, &out);
    if(r == NULL) return NULL;
    for(uint32_t i = 0; i < c.n; i++) put(out, wide, i, f(c.at(i)));
    return r;
}

jstring NativeString_Replace(FNIEnv *env, jstring str, jint from, jint to) {
    uint16_t a = (uint16_t)from, b = (uint16_t)to;
    return mapString(env, str, [a, b](uint16_t c) -> uint16_t { return (c == a) ? b : c; });
}

jstring NativeString_ToLowerCase(FNIEnv *env, jstring str) {
    return mapString(env, str, CharToLower);
}

jstring NativeString_ToUpperCase(FNIEnv *env, jstring str) {
    return mapString(env, str, CharToUpper);
}

jstring NativeString_Trim(FNIEnv *env, jstring str) {
    Chars c = view(str);
    uint32_t a = 0, b = c.n;
    while(a < b && c.at(a) <= ' ') a++;
    while(b > a && c.at(b - 1) <= ' ') b--;
    if(a == 0 && b == c.n) return str;
    return makeString(env, c, a, b - a);
}

jvoid NativeString_GetChars(FNIEnv *env, jstring str, jint begin, jint end, jcharArray dst, jint dstBegin) {
    if(dst == NULL) return throwNpe(env);
    Chars c = view(str);
    if(begin < 0 || (uint32_t)end > c.n || begin > end || dstBegin < 0 || (uint32_t)dstBegin + (uint32_t)(end - begin) > dst->getLength()) {
        env->throwNew(env->findClass(SIOOBE), "begin %d, end %d, length %d", (int)begin, (int)end, (int)c.n);
        return;
    }
    uint16_t *out = dst->getData() + dstBegin;
    if(c.coder) memcpy(out, c.d + 2 * begin, 2 * (end - begin));
    else for(int32_t i = begin; i < end; i++) *out++ = c.d[i];
}

jcharArray NativeString_ToCharArray(FNIEnv *env, jstring str) {
    Chars c = view(str);
    jcharArray r = env->newCharArray(c.n);
    if(r == NULL) return NULL;
    uint16_t *out = r->getData();
    if(c.coder) memcpy(out, c.d, 2 * c.n);
    else for(uint32_t i = 0; i < c.n; i++) out[i] = c.d[i];
    return r;
}

/* UTF-8; a surrogate pair becomes 4 bytes, a lone surrogate '?' */
static uint32_t encodeUtf8(const Chars &c, uint8_t *out) {
    uint32_t n = 0;
    for(uint32_t i = 0; i < c.n; i++) {
        uint32_t u = c.at(i);
        if(u >= 0xD800 && u < 0xE000) {
            uint32_t lo = (u < 0xDC00 && i + 1 < c.n) ? c.at(i + 1) : 0;
            if(lo >= 0xDC00 && lo < 0xE000) { u = 0x10000 + ((u & 0x3FF) << 10) + (lo & 0x3FF); i++; }
            else u = '?';
        }
        if(u < 0x80) { if(out) out[n] = (uint8_t)u; n += 1; }
        else if(u < 0x800) { if(out) { out[n] = 0xC0 | (u >> 6); out[n + 1] = 0x80 | (u & 0x3F); } n += 2; }
        else if(u < 0x10000) { if(out) { out[n] = 0xE0 | (u >> 12); out[n + 1] = 0x80 | ((u >> 6) & 0x3F); out[n + 2] = 0x80 | (u & 0x3F); } n += 3; }
        else { if(out) { out[n] = 0xF0 | (u >> 18); out[n + 1] = 0x80 | ((u >> 12) & 0x3F); out[n + 2] = 0x80 | ((u >> 6) & 0x3F); out[n + 3] = 0x80 | (u & 0x3F); } n += 4; }
    }
    return n;
}

jbyteArray NativeString_GetBytes(FNIEnv *env, jstring str) {
    Chars c = view(str);
    jbyteArray r = newBytes(env, encodeUtf8(c, NULL));
    if(r == NULL) return NULL;
    encodeUtf8(c, (uint8_t *)r->getData());
    return r;
}

/* new String(char[], int, int): the packed value. Its length tells the caller the coder. */
jbyteArray NativeString_Pack(FNIEnv *env, jcharArray value, jint offset, jint count) {
    if(value == NULL) { throwNpe(env); return NULL; }
    if(offset < 0 || count < 0 || (uint32_t)offset + (uint32_t)count > value->getLength()) {
        env->throwNew(env->findClass(SIOOBE), "offset %d, count %d, length %d", (int)offset, (int)count, (int)value->getLength());
        return NULL;
    }
    const uint16_t *src = value->getData() + offset;
    bool wide = false;
    for(int32_t i = 0; i < count; i++) if(src[i] > 255) { wide = true; break; }
    jbyteArray r = newBytes(env, count << wide);
    if(r == NULL) return NULL;
    uint8_t *out = (uint8_t *)r->getData();
    if(wide) memcpy(out, src, 2 * count);
    else for(int32_t i = 0; i < count; i++) out[i] = (uint8_t)src[i];
    return r;
}

static uint32_t decodeOne(const uint8_t *p, uint32_t left, uint32_t *used) {
    uint8_t b = p[0];
    *used = 1;
    if(b < 0x80) return b;
    uint32_t n = (b >= 0xF0 && b < 0xF8) ? 3 : (b >= 0xE0 && b < 0xF0) ? 2 : (b >= 0xC2 && b < 0xE0) ? 1 : 0;
    if(n == 0) return 0xFFFD;
    uint32_t cp = b & (0x3F >> n);
    for(uint32_t i = 1; i <= n; i++) {
        if(i >= left || (p[i] & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (p[i] & 0x3F);
        *used = i + 1;
    }
    return cp;
}

jstring NativeString_FromUtf8(FNIEnv *env, jbyteArray bytes, jint offset, jint count) {
    if(bytes == NULL) { throwNpe(env); return NULL; }
    if(offset < 0 || count < 0 || (uint32_t)offset + (uint32_t)count > bytes->getLength()) {
        env->throwNew(env->findClass(SIOOBE), "offset %d, count %d, length %d", (int)offset, (int)count, (int)bytes->getLength());
        return NULL;
    }
    const uint8_t *p = (const uint8_t *)bytes->getData() + offset;
    uint32_t n = 0, used;
    uint8_t wide = 0;
    for(uint32_t i = 0; i < (uint32_t)count; i += used) {
        uint32_t cp = decodeOne(p + i, count - i, &used);
        if(cp > 255) wide = 1;
        n += (cp > 0xFFFF) ? 2 : 1;
    }
    uint8_t *out;
    jstring r = newStr(env, n, wide, &out);
    if(r == NULL) return NULL;
    n = 0;
    for(uint32_t i = 0; i < (uint32_t)count; i += used) {
        uint32_t cp = decodeOne(p + i, count - i, &used);
        if(cp > 0xFFFF) {
            cp -= 0x10000;
            put(out, wide, n++, 0xD800 | (cp >> 10));
            put(out, wide, n++, 0xDC00 | (cp & 0x3FF));
        }
        else put(out, wide, n++, cp);
    }
    return r;
}

jstring NativeString_ValueOfChar(FNIEnv *env, jint ch) {
    uint16_t c = (uint16_t)ch;
    uint8_t *out;
    jstring r = newStr(env, 1, c > 255, &out);
    if(r != NULL) put(out, c > 255, 0, c);
    return r;
}

jstring NativeString_ValueOfLong(FNIEnv *env, jlong value) {
    uint8_t buf[24];
    uint32_t n = formatLong(value, buf + sizeof(buf));
    uint8_t *out;
    jstring r = newStr(env, n, 0, &out);
    if(r != NULL) memcpy(out, buf + sizeof(buf) - n, n);
    return r;
}

/* ---- AbstractStringBuilder ---- */

static inline int32_t sbCount(jobject sb) { return sb->getFieldByIndex(2)->getInt32(); }
static inline void sbSetCount(jobject sb, int32_t n) { sb->getFieldByIndex(2)->setInt32(n); }

static Chars sbView(jobject sb) {
    Chars r;
    r.coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    r.d = (const uint8_t *)((jbyteArray)sb->getFieldByIndex(0)->getObj())->getData();
    r.n = sbCount(sb);
    return r;
}

/* Room for `need` characters in (at least) `coder`; returns the value bytes or NULL (OutOfMemoryError). */
static uint8_t *sbEnsure(FNIEnv *env, jobject sb, uint32_t need, uint8_t coder) {
    jbyteArray v = (jbyteArray)sb->getFieldByIndex(0)->getObj();
    uint8_t cur = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    uint32_t cap = v->getLength() >> cur;
    if(cur > coder) coder = cur;
    if(cur == coder && need <= cap) return (uint8_t *)v->getData();
    uint32_t newCap = cap;
    if(need > cap) { newCap = cap * 2 + 2; if(newCap < need) newCap = need; }
    jbyteArray n = newBytes(env, newCap << coder);
    if(n == NULL) return NULL;
    uint32_t count = sbCount(sb);
    const uint8_t *src = (const uint8_t *)v->getData();
    uint8_t *dst = (uint8_t *)n->getData();
    if(cur == coder) memcpy(dst, src, count << coder);
    else for(uint32_t i = 0; i < count; i++) put(dst, 1, i, src[i]);
    sb->getFieldByIndex(0)->setObj(n);
    sb->getFieldByIndex(1)->setInt32(coder);
    return dst;
}

jvoid NativeBuilder_AppendString(FNIEnv *env, jobject sb, jstring str, jint start, jint end) {
    Chars s = view(str);
    if(start < 0 || (uint32_t)end > s.n || start > end) return throwIndex(env, "java/lang/IndexOutOfBoundsException", start, s.n);
    uint32_t n = end - start, count = sbCount(sb);
    uint8_t *d = sbEnsure(env, sb, count + n, s.coder);
    if(d == NULL) return;
    uint8_t coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    if(coder == s.coder) memcpy(d + (count << coder), s.d + (start << coder), n << coder);
    else for(uint32_t i = 0; i < n; i++) put(d, coder, count + i, s.d[start + i]);
    sbSetCount(sb, count + n);
}

jvoid NativeBuilder_AppendChar(FNIEnv *env, jobject sb, jint ch) {
    uint16_t c = (uint16_t)ch;
    uint32_t count = sbCount(sb);
    uint8_t *d = sbEnsure(env, sb, count + 1, c > 255);
    if(d == NULL) return;
    put(d, (uint8_t)sb->getFieldByIndex(1)->getInt32(), count, c);
    sbSetCount(sb, count + 1);
}

jvoid NativeBuilder_AppendChars(FNIEnv *env, jobject sb, jcharArray chars, jint offset, jint len) {
    if(chars == NULL) return throwNpe(env);
    if(offset < 0 || len < 0 || (uint32_t)offset + (uint32_t)len > chars->getLength())
        return throwIndex(env, "java/lang/ArrayIndexOutOfBoundsException", offset, chars->getLength());
    const uint16_t *src = chars->getData() + offset;
    bool wide = false;
    for(int32_t i = 0; i < len; i++) if(src[i] > 255) { wide = true; break; }
    uint32_t count = sbCount(sb);
    uint8_t *d = sbEnsure(env, sb, count + len, wide);
    if(d == NULL) return;
    uint8_t coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    for(int32_t i = 0; i < len; i++) put(d, coder, count + i, src[i]);
    sbSetCount(sb, count + len);
}

jvoid NativeBuilder_AppendLong(FNIEnv *env, jobject sb, jlong value) {
    uint8_t buf[24];
    uint32_t n = formatLong(value, buf + sizeof(buf)), count = sbCount(sb);
    uint8_t *d = sbEnsure(env, sb, count + n, 0);
    if(d == NULL) return;
    uint8_t coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    for(uint32_t i = 0; i < n; i++) put(d, coder, count + i, buf[sizeof(buf) - n + i]);
    sbSetCount(sb, count + n);
}

jvoid NativeBuilder_Insert(FNIEnv *env, jobject sb, jint index, jstring str) {
    Chars s = view(str);
    uint32_t count = sbCount(sb);
    if((uint32_t)index > count) return throwIndex(env, SIOOBE, index, count);
    uint8_t *d = sbEnsure(env, sb, count + s.n, s.coder);
    if(d == NULL) return;
    uint8_t coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    memmove(d + ((index + s.n) << coder), d + (index << coder), (count - index) << coder);
    for(uint32_t i = 0; i < s.n; i++) put(d, coder, index + i, s.at(i));
    sbSetCount(sb, count + s.n);
}

jvoid NativeBuilder_Delete(FNIEnv *env, jobject sb, jint start, jint end) {
    Chars c = sbView(sb);
    if(end > (int32_t)c.n) end = c.n;
    if(start < 0 || start > end) {
        env->throwNew(env->findClass(SIOOBE), "start %d, end %d, length %d", (int)start, (int)end, (int)c.n);
        return;
    }
    memmove((uint8_t *)c.d + (start << c.coder), c.d + (end << c.coder), (c.n - end) << c.coder);
    sbSetCount(sb, c.n - (end - start));
}

jint NativeBuilder_CharAt(FNIEnv *env, jobject sb, jint index) {
    Chars c = sbView(sb);
    if((uint32_t)index >= c.n) { throwIndex(env, SIOOBE, index, c.n); return 0; }
    return c.at(index);
}

jvoid NativeBuilder_SetCharAt(FNIEnv *env, jobject sb, jint index, jint ch) {
    uint16_t c = (uint16_t)ch;
    uint32_t count = sbCount(sb);
    if((uint32_t)index >= count) return throwIndex(env, SIOOBE, index, count);
    uint8_t *d = sbEnsure(env, sb, count, c > 255);
    if(d != NULL) put(d, (uint8_t)sb->getFieldByIndex(1)->getInt32(), index, c);
}

jvoid NativeBuilder_Reverse(FNIEnv *env, jobject sb) {
    (void)env;
    Chars c = sbView(sb);
    if(c.n < 2) return;
    uint8_t *d = (uint8_t *)c.d;
    bool surrogates = false;
    for(uint32_t i = 0, j = c.n - 1; i < j; i++, j--) {
        uint16_t a = c.at(i), b = c.at(j);
        put(d, c.coder, i, b); put(d, c.coder, j, a);
    }
    if(c.coder) for(uint32_t i = 0; i < c.n; i++) if((c.at(i) & 0xF800) == 0xD800) { surrogates = true; break; }
    if(surrogates) for(uint32_t i = 0; i + 1 < c.n; i++) {       /* keep surrogate pairs in order */
        uint16_t lo = c.at(i), hi = c.at(i + 1);
        if((lo & 0xFC00) == 0xDC00 && (hi & 0xFC00) == 0xD800) { put(d, 1, i, hi); put(d, 1, i + 1, lo); i++; }
    }
}

jvoid NativeBuilder_SetLength(FNIEnv *env, jobject sb, jint len) {
    if(len < 0) return throwIndex(env, SIOOBE, len, sbCount(sb));
    uint32_t count = sbCount(sb);
    uint8_t *d = sbEnsure(env, sb, len, 0);
    if(d == NULL) return;
    uint8_t coder = (uint8_t)sb->getFieldByIndex(1)->getInt32();
    if((uint32_t)len > count) memset(d + (count << coder), 0, (len - count) << coder);
    sbSetCount(sb, len);
}

jvoid NativeBuilder_EnsureCapacity(FNIEnv *env, jobject sb, jint chars) {
    if(chars > 0) sbEnsure(env, sb, chars, 0);
}

jstring NativeBuilder_Substring(FNIEnv *env, jobject sb, jint start, jint end) {
    Chars c = sbView(sb);
    if(start < 0 || (uint32_t)end > c.n || start > end) {
        env->throwNew(env->findClass(SIOOBE), "start %d, end %d, length %d", (int)start, (int)end, (int)c.n);
        return NULL;
    }
    return makeString(env, c, start, end - start);
}
