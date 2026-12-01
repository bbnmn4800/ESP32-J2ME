
#include <string.h>
#include "flint.h"
#include "flint_java_class.h"
#include "flint_system_api.h"
#include "flint_array_object.h"
#include "flint_native_system.h"

jvoid NativeSystem_setOut0(FNIEnv *env, jobject out) {
    jclass sysCls = env->findClass("java/lang/System");
    if(sysCls == NULL) return;
    FieldValue *outField = sysCls->getClassLoader()->getStaticField((FExec *)env, "out");
    if(outField == NULL) return;
    outField->setObj(out);
}

/* Set by a test that wants a clock of its own (microseconds), see espjvm/j2me/j2me_replay.h. */
int64_t (*flintTimeHook)(void) = NULL;

jlong NativeSystem_CurrentTimeMillis(FNIEnv *env) {
    (void)env;
    if(flintTimeHook != NULL) return flintTimeHook() / 1000;
    return FlintAPI::System::getTimeMillis();
}

jlong NativeSystem_NanoTime(FNIEnv *env) {
    (void)env;
    if(flintTimeHook != NULL) return flintTimeHook() * 1000;
    return FlintAPI::System::getTimeNanos();
}

static bool checkParam(FNIEnv *env, jobject src, jint srcPos, jobject dest, jint destPos, jint length) {
    if(src == NULL || dest == NULL) {
        env->throwNew(env->findClass("java/lang/NullPointerException"));
        return false;
    }
    if(!src->isArray() || !dest->isArray()) {
        jclass excpCls = env->findClass("java/lang/ArrayStoreException");
        jobject obj = !src->isArray() ? src : dest;
        env->throwNew(excpCls, "%s type %s is not an array", !src->isArray() ? "source" : "destination", obj->getTypeName());
        return false;
    }
    bool bothRefs = src->getTypeName()[1] >= 'L' && dest->getTypeName()[1] >= 'L' &&      /* 'L' or '[' components */
                    (src->getTypeName()[1] == 'L' || src->getTypeName()[1] == '[') && (dest->getTypeName()[1] == 'L' || dest->getTypeName()[1] == '[');
    if(src->type != dest->type && !bothRefs) {
        jclass excpCls = env->findClass("java/lang/ArrayStoreException");
        const char *msg = "type mismatch, can not copy %.*s[] into %.*s[]";
        uint16_t len1, len2;
        const char *name1 = ((jarray)src)->getCompTypeName(&len1);
        const char *name2 = ((jarray)dest)->getCompTypeName(&len2);
        env->throwNew(excpCls, msg, len1, name1, len2, name2);
        return false;
    }
    if(length < 0) {
        jclass excpCls = env->findClass("java/lang/ArrayIndexOutOfBoundsException");
        env->throwNew(excpCls, "length -%d is negative", length);
        return false;
    }
    if(srcPos < 0) {
        jclass excpCls = env->findClass("java/lang/ArrayIndexOutOfBoundsException");
        uint16_t len;
        const char *name = ((jarray)src)->getCompTypeName(&len);
        env->throwNew(excpCls, "source index %d out of bounds for %.*s[%d]", srcPos, len, name, ((jarray)src)->getLength());
        return false;
    }
    if(destPos < 0) {
        jclass excpCls = env->findClass("java/lang/ArrayIndexOutOfBoundsException");
        uint16_t len;
        const char *name = ((jarray)dest)->getCompTypeName(&len);
        env->throwNew(excpCls, "destination index %d out of bounds for %.*s[%d]", destPos, len, name, ((jarray)dest)->getLength());
        return false;
    }
    if((uint32_t)srcPos + (uint32_t)length > ((jarray)src)->getLength()) {
        jclass excpCls = env->findClass("java/lang/ArrayIndexOutOfBoundsException");
        uint16_t len;
        const char *name = ((jarray)src)->getCompTypeName(&len);
        env->throwNew(excpCls, "last source index %d out of bounds for %.*s[%d]", srcPos + length, len, name, ((jarray)src)->getLength());
        return false;
    }
    if((uint32_t)destPos + (uint32_t)length > ((jarray)dest)->getLength()) {
        jclass excpCls = env->findClass("java/lang/ArrayIndexOutOfBoundsException");
        uint16_t len;
        const char *name = ((jarray)dest)->getCompTypeName(&len);
        env->throwNew(excpCls, "last destination index %d out of bounds for %.*s[%d]", destPos + length, len, name, ((jarray)dest)->getLength());
        return false;
    }
    return true;
}

jvoid NativeSystem_Arraycopy(FNIEnv *env, jobject src, jint srcPos, jobject dest, jint destPos, jint length) {
    if(src != NULL && dest != NULL && src->type == dest->type && src->type != NULL && src->type->gcKind() != JClass::GC_OBJECT) {
        uint8_t compSz = src->type->componentSize();
        uint32_t sh = (compSz >> 1) - (compSz >> 3);            /* log2 of 1, 2, 4, 8 */
        if((srcPos | destPos | length) >= 0 && (uint32_t)srcPos + (uint32_t)length <= (((jarray)src)->getSizeInByte() >> sh) &&
           (uint32_t)destPos + (uint32_t)length <= (((jarray)dest)->getSizeInByte() >> sh)) {
            memmove((uint8_t *)((jarray)dest)->getData() + (destPos << sh), (uint8_t *)((jarray)src)->getData() + (srcPos << sh), length << sh);
            return;
        }
    }
    if(checkParam(env, src, srcPos, dest, destPos, length) == false) return;
    uint8_t *srcVal = (uint8_t *)((jarray)src)->getData();
    uint8_t *dstVal = (uint8_t *)((jarray)dest)->getData();
    uint8_t compSz = ((jarray)src)->componentSize();
    if(src->type != dest->type && !env->isAssignableFrom(src->type, dest->type)) {
        /* Object[] -> String[] etc.: every element is checked; the ones before a bad one are copied */
        jobject *s = (jobject *)srcVal + srcPos, *d = (jobject *)dstVal + destPos;
        for(int32_t i = 0; i < length; i++) {
            if(s[i] != NULL && !((FExec *)env)->canStore(dest, s[i])) {
                if(!((FExec *)env)->hasException())
                    env->throwNew(env->findClass("java/lang/ArrayStoreException"), "type mismatch, can not store %s", s[i]->getTypeName());
                return;
            }
            d[i] = s[i];
        }
        return;
    }
    memmove(dstVal + destPos * compSz, srcVal + srcPos * compSz, length * compSz);      /* the ranges may overlap */
}

jint NativeSystem_IdentityHashCode(FNIEnv *env, jobject obj) {
    (void)env;
    return (int32_t)obj;
}

jvoid NativeSystem_Exit(FNIEnv *env, jint status) {
    Flint *flint = ((FExec *)env)->getFlint();
    flint->setExitCode(status);
    flint->terminateRequest();
}

jvoid NativeSystem_Gc(FNIEnv *env) {
    ((FExec *)env)->getFlint()->gcHint();
}

jlong NativeRuntime_FreeMemory(FNIEnv *env, jobject obj) {
    (void)env; (void)obj;
    uint32_t total, free;
    FlintAPI::System::memoryInfo(&total, &free);
    return (int64_t)free + ((FExec *)env)->getFlint()->heapFreeBytes();
}

jlong NativeRuntime_TotalMemory(FNIEnv *env, jobject obj) {
    (void)env; (void)obj;
    uint32_t total, free;
    FlintAPI::System::memoryInfo(&total, &free);
    return (int64_t)total;
}

jvoid NativeReference_Set(FNIEnv *env, jobject ref, jobject obj) {
    (void)env;
    ref->getFieldByIndex(0)->setInt32((int32_t)obj);
}

jobject NativeReference_Get(FNIEnv *env, jobject ref) {
    (void)env;
    return (jobject)ref->getFieldByIndex(0)->getInt32();
}
