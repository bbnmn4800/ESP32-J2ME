
#include <math.h>
#include <string.h>
#include "flint.h"
#include "flint_opcodes.h"
#include "flint_execution.h"
#include "flint_vmstats.h"
#include "flint_system_api.h"
#include "flint_default_conf.h"
#include "flint_safe_region.h"
#include "flint_jit.h"

/* JLS 5.1.3: float -> integer conversions saturate and NaN becomes 0 (C++ leaves both undefined,
 * and the RISC-V / Xtensa instructions turn NaN into INT_MAX). */
static inline int32_t F2I(float v) {
    if(v != v) return 0;
    if(v >= 2147483648.0f) return INT32_MAX;
    if(v <= -2147483648.0f) return INT32_MIN;
    return (int32_t)v;
}
static inline int64_t F2L(float v) {
    if(v != v) return 0;
    if(v >= 9223372036854775808.0f) return INT64_MAX;
    if(v <= -9223372036854775808.0f) return INT64_MIN;
    return (int64_t)v;
}
static int32_t D2I(double v) {
    if(v != v) return 0;
    if(v >= 2147483647.0) return INT32_MAX;
    if(v <= -2147483648.0) return INT32_MIN;
    return (int32_t)v;
}
static int64_t D2L(double v) {
    if(v != v) return 0;
    if(v >= 9223372036854775808.0) return INT64_MAX;
    if(v <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)v;
}

#define ARRAY_TO_INT16(array)               (int16_t)(((array)[0] << 8) | (array)[1])
#define ARRAY_TO_INT32(array)               (int32_t)(((array)[0] << 24) | ((array)[1] << 16) | ((array)[2] << 8) | (array)[3])

#define GET_STACK_VALUE(_index)             stack[_index]
#define SET_STACK_VALUE(_index, _value)     stack[_index] = _value

static const void **opcodeLabelsRun = NULL;
static const void **opcodeLabelsGc = NULL;
static const void **opcodeLabelsStop = NULL;
static const void **opcodeLabelsExit = NULL;

jclass FExec::findClass(const char *name, uint16_t length) {
    if((length == 15 && strncmp("java/lang/Class", name, 15) == 0) || (length == 0xFFFF && strcmp("java/lang/Class", name) == 0))
        return flint->getClassOfClass(this);
    return flint->findClass(this, name, length, true);
}

jbool FExec::isInstanceof(jobject obj, jclass type) {
    return flint->isInstanceof(this, obj, type);
}

jbool FExec::isAssignableFrom(jclass fromType, jclass toType) {
    return flint->isAssignableFrom(this, fromType, toType);
}

jobject FExec::newObject(jclass type) {
    return flint->newObject(this, type);
}

jobject FExec::newObject(jclass type, jmethodId ctor, ...) {
    if(ctor == NULL) return NULL;
    jobject obj = newObject(type);
    if(obj == NULL) return NULL;
    va_list args;
    va_start(args, ctor);
    uint8_t argc = GetArgSlotCount(ctor->desc);
    stackPushObject(obj);               /* root: the constructor's frame need not keep `this` */
    stackPushObject(obj);
    stackPushArgs(argc, args);
    callMethod(ctor, argc + 1);
    sp--;
    /* on failure leave the object to the collector: the constructor may have stored `this` */
    if(hasException() || FExec::hasTerminateRequest()) return NULL;
    return obj;
}

jstring FExec::newString(const char *format, ...) {
    va_list args;
    va_start(args, format);
    return flint->newAscii(this, format, args);
}

jboolArray FExec::newBoolArray(uint32_t count) {
    jboolArray ret = (jboolArray)flint->newArray(this, flint->findClass(this, "[Z"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jbyteArray FExec::newByteArray(uint32_t count) {
    jbyteArray ret = (jbyteArray)flint->newArray(this, flint->findClass(this, "[B"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jcharArray FExec::newCharArray(uint32_t count) {
    jcharArray ret = (jcharArray)flint->newArray(this, flint->findClass(this, "[C"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jshortArray FExec::newShortArray(uint32_t count) {
    jshortArray ret = (jshortArray)flint->newArray(this, flint->findClass(this, "[S"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jintArray FExec::newIntArray(uint32_t count) {
    jintArray ret = (jintArray)flint->newArray(this, flint->findClass(this, "[I"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jlongArray FExec::newLongArray(uint32_t count) {
    jlongArray ret = (jlongArray)flint->newArray(this, flint->findClass(this, "[J"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jfloatArray FExec::newFloatArray(uint32_t count) {
    jfloatArray ret = (jfloatArray)flint->newArray(this, flint->findClass(this, "[F"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jdoubleArray FExec::newDoubleArray(uint32_t count) {
    jdoubleArray ret = (jdoubleArray)flint->newArray(this, flint->findClass(this, "[D"), count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jobjectArray FExec::newObjectArray(jclass type, uint32_t count) {
    if(type == NULL) return NULL;
    jclass cls = flint->findClassOfArray(this, type->getTypeName(), 1);
    jobjectArray ret = (jobjectArray)flint->newArray(this, cls, count);
    if(ret != NULL) ret->clearData();
    return ret;
}

jfieldId FExec::getFieldId(jobject obj, const char *name) {
    return obj->getField(this, name);
}

jbool FExec::getBoolField(jfieldId fid) { return fid->getInt32(); }
jbyte FExec::getByteField(jfieldId fid) { return fid->getInt32(); }
jchar FExec::getCharField(jfieldId fid) { return fid->getInt32(); }
jshort FExec::getShortField(jfieldId fid) { return fid->getInt32(); }
jint FExec::getIntField(jfieldId fid) { return fid->getInt32(); }
jfloat FExec::getFloatField(jfieldId fid) { int32_t v = fid->getInt32(); return *(float *)&v; }
jlong FExec::getLongField(jfieldId fid) { return fid->getInt64(); }
jdouble FExec::getDoubleField(jfieldId fid) { int64_t v = fid->getInt64(); return *(double *)&v; }
jobject FExec::getObjField(jfieldId fid) { return fid->getObj(); }

jvoid FExec::setBoolField(jfieldId fid, jbool val) { fid->setInt32(val); }
jvoid FExec::setByteField(jfieldId fid, jbyte val) { fid->setInt32(val); }
jvoid FExec::setCharField(jfieldId fid, jchar val) { fid->setInt32(val); }
jvoid FExec::setShortField(jfieldId fid, jshort val) { fid->setInt32(val); }
jvoid FExec::setIntField(jfieldId fid, jint val) { fid->setInt32(val); }
jvoid FExec::setFloatField(jfieldId fid, jfloat val) { fid->setInt32(*(int32_t *)&val); }
jvoid FExec::setLongField(jfieldId fid, jlong val) { fid->setInt64(val); }
jvoid FExec::setDoubleField(jfieldId fid, jdouble val) { double v = val; fid->setInt64(*(int64_t *)&v); }
jvoid FExec::setObjField(jfieldId fid, jobject obj) { fid->setObj(obj); }

jmethodId FExec::getMethodId(jclass cls, const char *name, const char *sig) {
    ConstNameAndType nameAndType(name, sig);
    return flint->findMethod(this, cls, &nameAndType);
}

jmethodId FExec::getConstructorId(jclass cls, const char *sig) {
    ConstNameAndType nameAndType("<init>", sig);
    return flint->findMethod(this, cls, &nameAndType);
}

uint64_t FExec::vCallMethod(jmethodId mtid, va_list args) {
    if(mtid == NULL) return 0;
    uint8_t argc = GetArgSlotCount(mtid->desc);
    if(!(mtid->accessFlag & METHOD_STATIC)) argc++;
    stackPushArgs(argc, args);
    return callMethod(mtid, argc);
}

jvoid FExec::callVoidMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    vCallMethod(mtid, args);
}

jbool FExec::callBoolMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return !!vCallMethod(mtid, args);
}

jbyte FExec::callByteMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return (jbyte)vCallMethod(mtid, args);
}

jchar FExec::callCharMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return (jchar)vCallMethod(mtid, args);
}

jshort FExec::callShortMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return (jshort)vCallMethod(mtid, args);
}

jint FExec::callIntMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return (jint)vCallMethod(mtid, args);
}

jlong FExec::callLongMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return vCallMethod(mtid, args);
}

jfloat FExec::callFloatMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    uint32_t ret = (uint32_t)vCallMethod(mtid, args);
    return *(float *)&ret;
}

jdouble FExec::callDoubleMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    uint64_t ret = vCallMethod(mtid, args);
    return *(double *)&ret;
}

jobject FExec::callObjectMethod(jmethodId mtid, ...) {
    va_list args;
    va_start(args, mtid);
    return (jobject)vCallMethod(mtid, args);
}

jvoid FExec::freeObject(jobject obj) {
    /* Do not free if obj is an instance of jclass */
    if(obj == NULL || obj->type == NULL) return;
    flint->freeObject(obj);
}

FExec::FExec(Flint *flint, JThread *owner, uint32_t stackSize) : ListNode(), FNIEnv(), flint(flint), stackLength(stackSize / sizeof(int32_t)) {
    this->opcodes = 0;
    this->stackEnd = &stack[stackLength - 300];     /* compiled code stores a call's arguments before this check */
    this->jitLimit = this->stackEnd;
    this->method = NULL;
    this->code = NULL;
    this->pc = 0;
    this->locals = NULL;
    this->gcState = GC_SAFE;            /* not running yet */
    this->safeDepth = 1;
    this->lr = -1;
    this->sp = -1;
    this->startSp = sp;
    this->peakSp = sp;
    this->ownerThread = owner;
    this->excp = NULL;
    this->currentWaiting = NULL;
    memset(&heapCache, 0, sizeof(heapCache));
    this->refs = NULL;
    this->refTop = this->refBase = this->refCap = 0;
    this->tcache = NULL;
    this->objectArrayCls = NULL;
    memset(primArrayCls, 0, sizeof(primArrayCls));
    memset(arrCache, 0, sizeof(arrCache));
}

/* Virtual/interface method resolution through the call site's inline cache. Classes are never
 * unloaded, so (class, method) pairs stay valid for the life of the VM. */
MethodInfo *FExec::icLookup(JClass *cls, ConstMethod *constMethod) {
    MethodInfo *m = constMethod->icFind(cls);
    if(m != NULL) return m;
    VS_INC(VS_INVOKE_VIRT_MISS, 1);
    /* javac >= 11 calls private methods of nest mates with invokevirtual: a private method is
     * never overridden, so it must not be looked up in the receiver's class. */
    if(constMethod->className[0] != '[') {
        ClassLoader *declaring = flint->findLoader(this, constMethod->className);
        if(declaring == NULL) return NULL;
        MethodInfo *d = declaring->findDeclaredMethod(constMethod->nameAndType);
        if(d != NULL && (d->accessFlag & METHOD_PRIVATE)) m = declaring->getMethodInfo(this, constMethod->nameAndType);
    }
    if(m == NULL) m = flint->findMethod(this, cls, constMethod->nameAndType);
    if(m != NULL && m->loader->getStaticInitStatus() == INITIALIZED) {
        flint->lock();
        if(constMethod->icFind(cls) == NULL) {
            if(constMethod->icClass == NULL) {
                constMethod->icMethod = m;
                __atomic_thread_fence(__ATOMIC_RELEASE);
                constMethod->icClass = cls;
            }
            else {
                ConstMethod::ICEntry *e = (ConstMethod::ICEntry *)flint->malloc(this, sizeof(ConstMethod::ICEntry));
                if(e != NULL) {
                    e->cls = cls; e->method = m; e->next = constMethod->icMore;
                    __atomic_thread_fence(__ATOMIC_RELEASE);
                    constMethod->icMore = e;
                }
                else excp = NULL;               /* only a missed optimization */
            }
        }
        flint->unlock();
    }
    return m;
}

Flint *FExec::getFlint(void) const {
    return flint;
}

void FExec::stackPushInt32(int32_t value) {
    stack[++sp] = value;
}

void FExec::stackPushInt64(int64_t value) {
    stack[++sp] = ((uint32_t *)&value)[0];
    stack[++sp] = ((uint32_t *)&value)[1];
}

void FExec::stackPushFloat(float value) {
    stack[++sp] = *(uint32_t *)&value;
}

void FExec::stackPushDouble(double value) {
    stack[++sp] = ((uint32_t *)&value)[0];
    stack[++sp] = ((uint32_t *)&value)[1];
}

void FExec::stackPushObject(JObject *obj) {
    stack[++sp] = (int32_t)obj;
    peakSp = sp;
}

void FExec::addRefSlow(JObject *obj) {
    uint32_t cap = refCap ? refCap * 2 : 64;
    JObject **n = (JObject **)FlintAPI::System::malloc(cap * sizeof(JObject *));
    if(n == NULL) return;                   /* (out of memory: all bets are off, as with any failed native) */
    if(refTop != 0) memcpy(n, refs, refTop * sizeof(JObject *));
    if(refs != NULL) FlintAPI::System::free(refs);
    refs = n;
    refCap = cap;
    refs[refTop++] = obj;
}

int32_t FExec::stackPopInt32(void) {
    return stack[sp--];
}

int64_t FExec::stackPopInt64(void) {
    uint64_t ret;
    ((uint32_t *)&ret)[1] = stack[sp--];
    ((uint32_t *)&ret)[0] = stack[sp--];
    return ret;
}

float FExec::stackPopFloat(void) {
    return *(float *)&stack[sp--];
}

double FExec::stackPopDouble(void) {
    uint64_t ret;
    ((uint32_t *)&ret)[1] = stack[sp--];
    ((uint32_t *)&ret)[0] = stack[sp--];
    return *(double *)&ret;
}

JObject *FExec::stackPopObject(void) {
    return (JObject *)stack[sp--];
}

int32_t FExec::getStackTrace(StackFrame *stackTrace, int32_t traceSp) const {
    if(traceSp < 4) return -1;
    uint32_t tracePc = stack[traceSp - 2];
    MethodInfo *traceMethod = (MethodInfo *)stack[traceSp - 3];
    new (stackTrace)StackFrame(tracePc, stack[traceSp], traceMethod);
    return stack[traceSp];
}

bool FExec::getStackTrace(uint32_t index, StackFrame *stackTrace, bool *isEndStack) const {
    if(index == 0) {
        new (stackTrace)StackFrame(pc, startSp, method);
        if(isEndStack) *isEndStack = (startSp < 4);
        return true;
    }
    else {
        int32_t traceSp = startSp;
        do {
            traceSp = getStackTrace(stackTrace, traceSp);
            if(traceSp < 0) return false;
            /* Check if pc == -1 or not to skip exit point */
            if(stackTrace->pc != 0xFFFFFFFF) index--;
        } while(stackTrace->pc == 0xFFFFFFFF || index);
        if(isEndStack) *isEndStack = (traceSp < 4);
        return true;
    }
}

/* Record where an exception was thrown (method + pc per frame) in the hidden int[] field
 * Throwable.__flintTrace, once, at the throw site. Throwable.printStackTrace formats it. */
void FExec::captureTrace(JObject *obj) {
    if(obj == NULL || ((uint32_t)obj & 0x01) != 0) return;
    FieldValue *fv = obj->getField(NULL, "__flintTrace");
    if(fv == NULL || fv->getObj() != NULL) return;
    MethodInfo *ms[16];
    uint32_t pcs[16];
    uint32_t n = 0;
    for(uint32_t i = 0; i < 16; i++) {
        StackFrame f;
        bool end = false;
        if(!getStackTrace(i, &f, &end) || f.method == NULL) break;
        ms[n] = f.method; pcs[n] = f.pc; n++;
        if(end) break;
    }
    if(n == 0) return;
    JThrowable *saved = excp;
    excp = NULL;
    jintArray arr = newIntArray(n * 2);
    excp = saved;
    if(arr == NULL) return;
    int32_t *d = (int32_t *)arr->getData();
    for(uint32_t i = 0; i < n; i++) { d[2 * i] = (int32_t)ms[i]; d[2 * i + 1] = (int32_t)pcs[i]; }
    fv->setObj(arr);
}

bool FExec::readLocal(uint32_t stackIndex, uint32_t localIndex, uint32_t *value, bool *isObject) const {
    StackFrame stackTrace;
    if(!getStackTrace(stackIndex, &stackTrace, 0)) return false;
    *value = stack[stackTrace.baseSp + 1 + localIndex];
    if(*isObject) *isObject = flint->isObject((void *)*value);
    return true;
}

bool FExec::readLocal(uint32_t stackIndex, uint32_t localIndex, uint64_t *value) const {
    StackFrame stackTrace;
    if(!getStackTrace(stackIndex, &stackTrace, 0)) return false;
    *value = *(int64_t *)&stack[stackTrace.baseSp + 1 + localIndex];
    return true;
}

void FExec::stackPushArgs(uint32_t argc, va_list args) {
    for(uint32_t i = 0; i < argc; i++) {
        int32_t val = va_arg(args, int32_t);
        if(flint->isObject((void *)val)) stackPushObject((JObject *)val);
        else stackPushInt32(val);
    }
}

void FExec::stackSaveContext(void) {
    stack[++sp] = (int32_t)method;
    stack[++sp] = pc;
    stack[++sp] = lr;
    stack[++sp] = startSp;
    startSp = sp;
}

void FExec::stackRestoreContext(void) {
    sp = startSp;
    startSp = stackPopInt32();
    lr = stackPopInt32();
    pc = stackPopInt32();
    method = (MethodInfo *)stackPopInt32();
    code = method->getCode();
    lr = returnPc(lr, pc, code);
    locals = &stack[startSp + 1];
}

void FExec::restoreContext(void) {
    if((method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) && pc != 0xFFFFFFFF) {
        if(method->accessFlag & METHOD_CLINIT) {
            if(method->loader->getStaticInitStatus() != INIT_FAILED) method->loader->staticInitialized();
            unlockClass(method->loader);
        }
        else {
            JObject *monitor = (JObject *)locals[method->getMaxLocals() - 1];
            if(monitor != NULL) unlockObject(monitor);
        }
    }
    stackRestoreContext();
}

/* Pop frames (releasing their monitors) until `frameSp` is the current frame again. */
void FExec::unwindTo(int32_t frameSp) {
    while(startSp > frameSp) restoreContext();
}

/* Take the monitor a synchronized method needs: the receiver, or the java.lang.Class object of a
 * static method (the same monitor as synchronized(X.class)). *monitor = NULL for plain methods. */
bool FExec::lockForCall(MethodInfo *methodInfo, JObject *receiver, JObject **monitor) {
    *monitor = NULL;
    if(!(methodInfo->accessFlag & METHOD_SYNCHRONIZED)) return true;
    JObject *m = receiver;
    if(methodInfo->accessFlag & METHOD_STATIC) {
        m = methodInfo->loader->getThisClass(this);
        if(m == NULL) return false;
    }
    if(!lockObject(m)) return false;
    *monitor = m;
    return true;
}

/* Remember the monitor in the synchronized method's extra local (see ClassLoader::getMethodInfo). */
void FExec::setFrameMonitor(MethodInfo *methodInfo, JObject *monitor) {
    if(monitor != NULL) locals[methodInfo->getMaxLocals() - 1] = (int32_t)monitor;
}

void FExec::initNewContext(MethodInfo *methodInfo, uint16_t argc) {
    uint16_t maxLocals = methodInfo->getMaxLocals();
    method = methodInfo;
    code = methodInfo->getCode();
    if(code == NULL)
        return FExec::throwNew(flint->findClass(this, "java/lang/LinkageError"), methodInfo->loader->getName(), methodInfo->name);
    pc = 0;
    locals = &stack[sp + 1];
    for(uint32_t i = argc; i < maxLocals; i++) {
        uint32_t index = sp + i + 1;
        stack[index] = 0;
    }
    sp += maxLocals;
}

void FExec::initExitPoint(MethodInfo *methodInfo) {
    this->method = methodInfo;
    this->pc = -1;
    this->lr = methodInfo->getCodeLength();  /* OP_EXIT - Initialize exit point */
}

bool FExec::lockClass(ClassLoader *cls) {
    flint->lock();
    if(cls->monitorCount == 0 || cls->monitorOwnId == (int32_t)this) {
        cls->monitorOwnId = (int32_t)this;
        if(cls->monitorCount < 0xFFFFFFFF) {
            cls->monitorCount++;
            flint->unlock();
            return true;
        }
        flint->unlock();
        FExec::throwNew(flint->findClass(this, "java/lang/IllegalMonitorStateException"));
        return false;
    }
    flint->unlock();
    return false;
}

void FExec::unlockClass(ClassLoader *cls) {
    flint->lock();
    if(cls->monitorCount && cls->monitorOwnId == (uint32_t)this)
        cls->monitorCount--;
    flint->unlock();
}

/* Object monitors, lock-free: a free monitor has ownId == 0 and is taken with one CAS; the owner
 * alone updates monitorCount (re-entry), and releasing clears ownId last (release store). */
bool FExec::lockObject(JObject *obj) {
    VSH_INC(VS_LOCKOBJ, 1);
    uint32_t me = (uint32_t)this;
    if(obj->ownId == me) {
        if(obj->monitorCount == 0xFFFF) {
            FExec::throwNew(flint->findClass(this, "java/lang/IllegalMonitorStateException"));
            return false;
        }
        obj->monitorCount++;
        return true;
    }
    uint32_t expected = 0;
    if(__atomic_compare_exchange_n(&obj->ownId, &expected, me, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        obj->monitorCount = 1;
        return true;
    }
    return false;
}

void FExec::unlockObject(JObject *obj) {
    if(obj->ownId != (uint32_t)this || obj->monitorCount == 0) return;
    if(--obj->monitorCount == 0) __atomic_store_n(&obj->ownId, 0, __ATOMIC_RELEASE);
}

bool FExec::checkInvokeArgs(JObject *obj, MethodInfo *methodInfo) {
    if(obj == NULL) {
        JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
        FExec::throwNew(excpCls, "Can not invoke \"%s.%s\" by null object", methodInfo->loader->getName(), methodInfo->name);
        return false;
    }
    JClass *cls = methodInfo->loader->getThisClass(this);
    if(cls == NULL) return 0;
    if(!flint->isInstanceof(this, obj, cls)) {
        JClass *excpCls = flint->findClass(this, "java/lang/IncompatibleClassChangeError");
        FExec::throwNew(excpCls, "object type %s cannot be used as the \"this\" parameter for the \"%s.%s\" method", obj->getTypeName(), methodInfo->loader->getName(), methodInfo->name);
        return false;
    }
    return true;
}

/* Call a Java method from native code. Consumes the arguments; when the method throws, the frames
 * above this call are unwound (monitors released) and the exception stays pending, so the native's
 * Java caller can catch it. */
uint64_t FExec::callMethod(MethodInfo *methodInfo, uint8_t argc) {
    MethodAccessFlag flag = methodInfo->accessFlag;
    if(!(flag & METHOD_STATIC) && !checkInvokeArgs((JObject *)stack[sp - argc + 1], methodInfo)) { sp -= argc; return 0; }
    JObject *monitor;
    while(!lockForCall(methodInfo, (flag & METHOD_STATIC) ? NULL : (JObject *)stack[sp - argc + 1], &monitor)) {
        if(hasException() || FExec::hasTerminateRequest()) { sp -= argc; return 0; }
        FlintAPI::Thread::yield();
    }
    int32_t callerFrame = startSp;
    if(!(flag & METHOD_NATIVE)) {
        if(sp + 4 + 4 + methodInfo->getMaxLocals() + methodInfo->getMaxStack() >= (int32_t)stackLength) {
            if(monitor != NULL) unlockObject(monitor);
            sp -= argc;
            FExec::throwNew(flint->findClass(this, "java/lang/StackOverflowError"));
            return 0;
        }
        peakSp = sp + 4;
        sp -= argc;
        memmove(&stack[sp + 1 + 4], &stack[sp + 1], argc * sizeof(uint32_t));
        stackSaveContext();
        sp += argc;
        initExitPoint(methodInfo);
    }

    /* What the native caller has created so far must survive the native methods called from here. */
    uint32_t callerRefs = refBase;
    refBase = refTop;

    if(flag & METHOD_NATIVE) {
        invokeNativeMethod(methodInfo, argc);
        if(monitor != NULL) unlockObject(monitor);
        if(hasException()) { refTop = refBase; refBase = callerRefs; return 0; }
    }
    else {
        int32_t exitFrame = startSp;
        invoke(methodInfo, argc);
        if(startSp > exitFrame) setFrameMonitor(methodInfo, monitor);
        else if(monitor != NULL) unlockObject(monitor);
        if(!hasException() && !FExec::hasTerminateRequest()) exec(false);
        if(hasException() || FExec::hasTerminateRequest()) {
            unwindTo(exitFrame);
            stackRestoreContext();
            refTop = refBase;
            refBase = callerRefs;
            return 0;
        }
    }
    (void)callerFrame;
    uint64_t ret = 0;
    switch(methodInfo->getReturnType()[0]) {
        case 'V': break;
        case 'J':
        case 'D': ret = stackPopInt64(); break;
        case 'L':
        case '[': ret = (uint64_t)(uint32_t)stackPopObject(); break;
        default: ret = stackPopInt32(); break;
    }
    if(!(flag & METHOD_NATIVE)) stackRestoreContext();
    refTop = refBase;
    refBase = callerRefs;
    char rt = methodInfo->getReturnType()[0];
    if((rt == 'L' || rt == '[') && (uint32_t)ret != 0) addRef((JObject *)(uint32_t)ret);
    return ret;
}

template <typename T>
static T callToNative(FNIEnv *env, T (*nmtptr)(FNIEnv *, ...), int32_t *args, uint8_t argc) {
    static constexpr const void *callWithArgs[] = {
        &&args0, &&args1,  &&args2,  &&args3,  &&args4,  &&args5,  &&args6,  &&args7, &&args8,
        &&args9, &&args10, &&args11, &&args12, &&args13, &&args14, &&args15, &&args16, &&args17
    };
    goto *callWithArgs[argc];
    args0:  return nmtptr(env);
    args1:  return nmtptr(env, args[0]);
    args2:  return nmtptr(env, args[0], args[1]);
    args3:  return nmtptr(env, args[0], args[1], args[2]);
    args4:  return nmtptr(env, args[0], args[1], args[2], args[3]);
    args5:  return nmtptr(env, args[0], args[1], args[2], args[3], args[4]);
    args6:  return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5]);
    args7:  return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6]);
    args8:  return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
    args9:  return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8]);
    args10: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9]);
    args11: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10]);
    args12: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11]);
    args13: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11], args[12]);
    args14: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11], args[12], args[13]);
    args15: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11], args[12], args[13], args[14]);
    args16: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11], args[12], args[13], args[14], args[15]);
    args17: return nmtptr(env, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8], args[9], args[10], args[11], args[12], args[13], args[14], args[15], args[16]);
}

void FExec::invokeNativeMethod(MethodInfo *methodInfo, uint8_t argc) {
    VSH_INC(VS_NATIVE, 1);
    JNMPtr nmtptr = (JNMPtr)methodInfo->getCode();
    if(nmtptr == NULL) {
        FExec::throwNew(flint->findClass(this, "java/lang/LinkageError"), "%s.%s", methodInfo->loader->getName(), methodInfo->name);
        return;
    }
    switch(methodInfo->getReturnType()[0]) {
        case 'V': {
            callToNative(this, (void (*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;   /* (the handler drops the references) */
            dropRefs();
            pc = lr;
            return;
        }
        case 'F': {
            /* jfloat is a one-word class: returned in an integer register */
            int32_t val = callToNative(this, (int32_t (*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;
            stackPushInt32(val);
            dropRefs();
            pc = lr;
            return;
        }
        case 'J': {
            int64_t val = callToNative(this, (int64_t (*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;
            stackPushInt64(val);
            dropRefs();
            pc = lr;
            return;
        }
        case 'D': {
            double val = callToNative(this, (double (*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;
            stackPushDouble(val);
            dropRefs();
            pc = lr;
            return;
        }
        case 'L':
        case '[': {
            JObject *val = callToNative(this, (JObject *(*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;
            stackPushObject(val);
            dropRefs();
            pc = lr;
            return;
        }
        default: {
            int32_t val = callToNative(this, (int32_t (*)(FNIEnv *, ...))nmtptr, &stack[sp - argc + 1], argc);
            sp = sp - argc;
            if(excp != NULL) return;
            stackPushInt32(val);
            dropRefs();
            pc = lr;
            return;
        }
    }
}

void FExec::invoke(MethodInfo *methodInfo, uint8_t argc) {
    if(methodInfo->accessFlag & METHOD_ABSTRACT)
        return FExec::throwNew(flint->findClass(this, "java/lang/AbstractMethodError"), "%s.%s", methodInfo->loader->getName(), methodInfo->name);
    if(!(methodInfo->accessFlag & METHOD_NATIVE)) {
        peakSp = sp + 4;
        sp -= argc;
        if((sp + methodInfo->getMaxLocals() + methodInfo->getMaxStack() + 4) >= stackLength)
            return FExec::throwNew(flint->findClass(this, "java/lang/StackOverflowError"));
        memmove(&stack[sp + 1 + 4], &stack[sp + 1], argc * sizeof(uint32_t));
        stackSaveContext();
        initNewContext(methodInfo, argc);
    }
    else
        invokeNativeMethod(methodInfo, argc);
}

/* Shared tail of the slow invoke paths: monitor, frame / native call. On a contended monitor the
 * instruction is simply re-executed after a short sleep. */
#define INVOKE_TAIL(methodInfo_, receiver_, argc_, len_) do { \
        JObject *_mon; \
        if(!lockForCall(methodInfo_, receiver_, &_mon)) { if(excp == NULL) FlintAPI::Thread::yield(); return; } \
        lr = pc + (len_); \
        if((methodInfo_)->accessFlag & METHOD_NATIVE) { \
            invokeNativeMethod(methodInfo_, argc_); \
            if(_mon != NULL) unlockObject(_mon); \
        } \
        else { \
            int32_t _frame = startSp; \
            invoke(methodInfo_, argc_); \
            if(startSp != _frame) setFrameMonitor(methodInfo_, _mon); \
            else if(_mon != NULL) unlockObject(_mon); \
        } \
    } while(0)

/* Resolve a statically bound call (invokestatic / invokespecial). constMethod->methodInfo is only
 * cached once the class is fully initialized: the interpreter's fast path skips all checks then. */
bool FExec::resolveCallee(ConstMethod *constMethod) {
    if(constMethod->methodInfo != NULL) return true;
    MethodInfo *methodInfo = flint->findMethod(this, flint->findClass(this, constMethod->className), constMethod->nameAndType);
    if(methodInfo == NULL) return false;
    if(!ensureInitialized(methodInfo->loader)) return false;
    if(methodInfo->loader->getStaticInitStatus() == INITIALIZED) {
        __atomic_thread_fence(__ATOMIC_RELEASE);
        constMethod->methodInfo = methodInfo;
    }
    return true;
}

void FExec::invokeStatic(ConstMethod *constMethod) {
    if(!resolveCallee(constMethod)) return;
    MethodInfo *methodInfo = constMethod->methodInfo;
    if(methodInfo == NULL) methodInfo = flint->findMethod(this, flint->findClass(this, constMethod->className), constMethod->nameAndType);
    INVOKE_TAIL(methodInfo, NULL, constMethod->getArgc(), 3);
}

void FExec::invokeSpecial(ConstMethod *constMethod) {
    uint8_t argc = constMethod->getArgc() + 1;
    /* invokespecial must NPE on a null receiver (JVM spec). Without this, a private call on
     * null faults later at the callee's first `this.field` with a misleading message. */
    if((JObject *)stack[sp - argc + 1] == NULL) {
        printBacktrace();
        JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
        return FExec::throwNew(excpCls, "Cannot invoke \"%s.%s\" by null object", constMethod->className, constMethod->nameAndType->name);
    }
    if(!resolveCallee(constMethod)) return;
    MethodInfo *methodInfo = constMethod->methodInfo;
    if(methodInfo == NULL) methodInfo = flint->findMethod(this, flint->findClass(this, constMethod->className), constMethod->nameAndType);
    INVOKE_TAIL(methodInfo, (JObject *)stack[sp - argc + 1], argc, 3);
}

void FExec::invokeVirtual(ConstMethod *constMethod) {
    uint8_t argc = constMethod->getArgc();
    JObject *obj = (JObject *)stack[sp - argc];
    if(obj == NULL) {
        JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
        return FExec::throwNew(excpCls, "Cannot invoke \"%s.%s\" by null object", constMethod->className, constMethod->nameAndType->name);
    }
    MethodInfo *methodInfo = constMethod->methodInfo;
    JClass *objType;
    if(obj->type != NULL) objType = obj->type;
    else {
        objType = flint->getClassOfClass(this);
        if(objType == NULL) return;
    }
    (void)methodInfo;
    methodInfo = icLookup(objType, constMethod);
    if(methodInfo == NULL) return;
    if(!ensureInitialized(methodInfo->loader)) return;
    INVOKE_TAIL(methodInfo, obj, argc + 1, 3);
}

void FExec::invokeInterface(ConstInterfaceMethod *interfaceMethod, uint8_t argc) {
    JObject *obj = (JObject *)stack[sp - argc + 1];
    if(obj == NULL) {
        JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
        return FExec::throwNew(excpCls, "Cannot invoke \"%s.%s\" by null object", interfaceMethod->className, interfaceMethod->nameAndType->name);
    }
    MethodInfo *methodInfo = interfaceMethod->methodInfo;
    JClass *objType;
    if(obj->type != NULL) objType = obj->type;
    else {
        objType = flint->getClassOfClass(this);
        if(objType == NULL) return;
    }
    (void)methodInfo;
    methodInfo = icLookup(objType, interfaceMethod);
    if(methodInfo == NULL) return;
    if(!ensureInitialized(methodInfo->loader)) return;
    INVOKE_TAIL(methodInfo, obj, argc, 5);
}

/* ---- Fast call / return for the interpreter -------------------------------------------------
 * Used for resolved, plain Java methods (not native, not synchronized, not <clinit>). Builds and
 * pops exactly the frame layout of invoke()/stackSaveContext()/initNewContext() and
 * stackRestoreContext(): [caller method][caller pc][return pc][caller startSp] then locals. */
#define FAST_CALL_FLAGS (METHOD_NATIVE | METHOD_SYNCHRONIZED | METHOD_CLINIT | METHOD_ABSTRACT)

/* instanceof / checkcast through a per-thread cache of (object class, target class) results. */
bool FExec::isInstanceCached(JObject *obj, JClass *type) {
    JClass *from = obj->type;
    if(from == type) return true;
    if(from == NULL) return flint->isInstanceof(this, obj, type);     /* java/lang/Class object */
    uint32_t h = (((uint32_t)from >> 3) ^ ((uint32_t)type >> 5)) & (TC_SIZE - 1);
    if(tcache != NULL && tcache[h].from == from && tcache[h].to == type) return tcache[h].result != 0;
    bool r = flint->isInstanceof(this, obj, type);
    if(excp == NULL) {
        if(tcache == NULL) {
            tcache = (TCEntry *)flint->malloc(this, TC_SIZE * sizeof(TCEntry));
            if(tcache != NULL) memset(tcache, 0, TC_SIZE * sizeof(TCEntry));
        }
        if(tcache != NULL) { tcache[h].from = from; tcache[h].to = type; tcache[h].result = r ? 1 : 0; }
    }
    return r;
}

__attribute__((always_inline)) inline bool FExec::fastCall(MethodInfo *mi, uint32_t argc, uint32_t retPc) {
    CodeAttribute *ca = (CodeAttribute *)mi->code;
    int32_t base = sp - (int32_t)argc;                     /* slot just below the first argument */
    uint32_t maxLocals = ca->maxLocals;
    if((base + (int32_t)maxLocals + (int32_t)ca->maxStack + 4) >= (int32_t)stackLength) return false;
    peakSp = sp + 4;
    for(int32_t i = (int32_t)argc; i > 0; i--) stack[base + 4 + i] = stack[base + i];
    stack[base + 1] = (int32_t)method;
    stack[base + 2] = (int32_t)pc;
    stack[base + 3] = (int32_t)retPc;
    stack[base + 4] = startSp;
    startSp = base + 4;
    method = mi;
    code = (const uint8_t *)&((ExceptionTable *)ca->data)[ca->exceptionLength];
    pc = 0;
    locals = &stack[startSp + 1];
    for(uint32_t i = argc; i < maxLocals; i++) locals[i] = 0;
    sp = startSp + (int32_t)maxLocals;
    return true;
}

__attribute__((always_inline)) inline void FExec::fastReturn(void) {
    sp = startSp;
    startSp = stack[sp--];
    lr = stack[sp--];
    pc = stack[sp--];
    method = (MethodInfo *)stack[sp--];
    CodeAttribute *ca = (CodeAttribute *)method->code;
    code = (const uint8_t *)&((ExceptionTable *)ca->data)[ca->exceptionLength];
    lr = returnPc(lr, pc, code);
    locals = &stack[startSp + 1];
}

bool FExec::ensureInitialized(ClassLoader *loader) {
    switch(loader->getStaticInitStatus()) {
        case INITIALIZED:
            return true;
        case INIT_FAILED:
            FExec::throwNew(flint->findClass(this, "java/lang/NoClassDefFoundError"), "Could not initialize class %s", loader->getName());
            return false;
        case INITIALIZING:
            if(loader->monitorOwnId == (uint32_t)this) return true;         /* recursive use by its own <clinit> */
            FlintAPI::Thread::yield();
            return false;
        default:
            return !startStaticInit(loader);
    }
}

/* Start initializing `loader`: push its <clinit> frame and, on top, those of its uninitialized
 * superclasses, so that the superclasses run first (JVMS 5.5). Returns true when the current
 * instruction must be re-executed (frames pushed, lost a race, or an exception is pending). */
bool FExec::startStaticInit(ClassLoader *loader) {
    bool again = false;
    for(ClassLoader *ld = loader; ld != NULL; ) {
        while(lockClass(ld) == false) {
            if(excp != NULL || FExec::hasTerminateRequest()) return true;
            FlintAPI::Thread::yield();
        }
        if(ld->getStaticInitStatus() != UNINITIALIZED) { unlockClass(ld); break; }
        if(ld->initStaticFields(this) == false) { unlockClass(ld); return true; }
        if(ld->hasStaticCtor()) {
            MethodInfo *ctorMethod = ld->getStaticCtor(this);
            if(ctorMethod == NULL) {
                if(excp == NULL) FExec::throwNew(flint->findClass(this, "java/lang/LinkageError"), "<clinit>()");
                unlockClass(ld);
                return true;
            }
            if(code[pc] == OP_BREAKPOINT)
                ((uint8_t *)code)[pc] = OP_BREAKPOINT_DUMMY;
            lr = pc;
            int32_t frame = startSp;
            invoke(ctorMethod, 0);
            if(startSp == frame) { unlockClass(ld); return true; }
            again = true;
        }
        else {
            ld->staticInitialized();
            unlockClass(ld);
        }
        if(ld->getAccessFlag() & CLASS_INTERFACE) break;         /* superinterfaces are not initialized */
        JClass *super = ld->getSuperClass(this);
        if(excp != NULL) return true;
        ld = (super != NULL) ? super->getClassLoader() : NULL;
    }
    return again;
}

/* Declaring class of a static field reference, initialized. NULL: re-execute or exception pending. */
ClassLoader *FExec::staticFieldOwner(ConstField *field) {
    ClassLoader *owner = field->loader;
    if(owner == NULL) {
        ClassLoader *named = flint->findLoader(this, field->className);
        if(named == NULL) return NULL;
        owner = named->findStaticFieldOwner(this, field->nameAndType);
        if(owner == NULL) {
            if(excp == NULL)
                FExec::throwNew(flint->findClass(this, "java/lang/NoSuchFieldError"), "Could not find the field %s.%s", field->className, field->nameAndType->name);
            return NULL;
        }
        field->loader = owner;
    }
    return ensureInitialized(owner) ? owner : NULL;
}

/* aastore: may `value` be stored in `array`? (results cached per thread with the casts) */
bool FExec::canStore(JObject *array, JObject *value) {
    JClass *arrType = array->type;
    JClass *valType = value->type;
    const char *name = arrType->getTypeName();
    if(objectArrayCls == NULL && strcmp(name, "[Ljava/lang/Object;") == 0) objectArrayCls = arrType;
    if(arrType == objectArrayCls) return true;
    JClass *tagged = (JClass *)((uint32_t)arrType | 1);             /* "storable in array type" entries */
    uint32_t h = (((uint32_t)valType >> 3) ^ ((uint32_t)arrType >> 5) ^ 1) & (TC_SIZE - 1);
    if(valType != NULL && tcache != NULL && tcache[h].from == valType && tcache[h].to == tagged) return tcache[h].result != 0;
    JClass *comp;
    if(name[1] == 'L') comp = flint->findClass(this, &name[2], (uint16_t)(strlen(name) - 3));
    else comp = flint->findClass(this, &name[1]);
    if(comp == NULL) return false;
    bool r = flint->isInstanceof(this, value, comp);
    if(excp == NULL && valType != NULL) {
        if(tcache == NULL) {
            tcache = (TCEntry *)flint->malloc(this, TC_SIZE * sizeof(TCEntry));
            if(tcache != NULL) memset(tcache, 0, TC_SIZE * sizeof(TCEntry));
        }
        if(tcache != NULL) { tcache[h].from = valType; tcache[h].to = tagged; tcache[h].result = r ? 1 : 0; }
    }
    return r;
}

#ifdef FLINT_OPSTAT
uint32_t g_opc[256];
uint16_t *g_oppair;            /* 64K saturating (prev << 8 | op) counters, allocated by !opstat */
uint8_t g_opprev;
#endif

#ifdef FLINT_EXEC_IRAM
__attribute__((section(".iram1.flint_exec")))
#endif
void FExec::exec(bool initOpcodeLabels) {
    #include "flint_instruction_label.h"

    ::opcodeLabelsRun = (const void **)opcodeLabels;
    ::opcodeLabelsGc = (const void **)opcodeLabelsGc;
    ::opcodeLabelsStop = (const void **)opcodeLabelsStop;
    ::opcodeLabelsExit = (const void **)opcodeLabelsExit;

    FDbg *dbg = flint->getDebugger();
    if(initOpcodeLabels) opcodes = (const void ** volatile)opcodeLabels;

    const uint8_t *code = this->code;

    /* Register-cached interpreter state (see R_SAVE/R_LOAD): hot handlers work on these locals;
     * the members pc/sp are only brought up to date before code that needs them. */
    const uint8_t *ip = NULL;
    int32_t *tp = NULL;
    int32_t *lv = NULL;
    const void *const *ops = NULL;
#define R_SAVE() do { pc = (uint32_t)(ip - code); sp = (int32_t)(tp - stack); } while(0)
#define R_LOAD() do { code = this->code; ip = code + pc; tp = stack + sp; lv = locals; ops = (const void *const *)opcodes; } while(0)
#ifdef FLINT_OPSTAT
#define R_NEXT() do { uint8_t _op = *ip; g_opc[_op]++; \
        if(g_oppair != NULL) { uint32_t _k = ((uint32_t)g_opprev << 8) | _op; if(g_oppair[_k] != 0xFFFF) g_oppair[_k]++; } \
        g_opprev = _op; goto *ops[_op]; } while(0)
#else
#define R_NEXT() goto *ops[*ip]
#endif
#define R_ADV(n) do { ip += (n); R_NEXT(); } while(0)
#define R_BRANCH(cond) do { if(cond) { int32_t _off = (int16_t)((ip[1] << 8) | ip[2]); ip += _off; \
        if(_off <= 0) goto back_edge; } else ip += 3; R_NEXT(); } while(0)
/* Compiled code (flint_jit.h): taken up at calls, loop back-edges and returns. */
#ifdef FLINT_JIT
#define R_JIT_CALL(mi_) do { if((mi_)->jitTable != NULL) goto jit_enter; if(--(mi_)->hot == 0) goto jit_compile; } while(0)
#define R_JIT_RETURN() do { if(method->jitTable != NULL) goto jit_enter; } while(0)
#else
#define R_JIT_CALL(mi_) do { } while(0)
#define R_JIT_RETURN() do { } while(0)
#endif
#define R_RD64(p) ((int64_t)(((uint64_t)(uint32_t)(p)[1] << 32) | (uint32_t)(p)[0]))
#define R_WR64(p, v) do { int64_t _v = (v); (p)[0] = (int32_t)(uint32_t)_v; (p)[1] = (int32_t)(uint32_t)((uint64_t)_v >> 32); } while(0)
#define R_F32(x) ({ union { int32_t w; float f; } _u; _u.w = (x); _u.f; })
#define R_I32(x) ({ union { int32_t w; float f; } _u; _u.f = (x); _u.w; })
#define R_AIOOBE(index, length) do { R_SAVE(); FExec::throwNew(flint->findClass(this, "java/lang/ArrayIndexOutOfBoundsException"), \
        "Index %d out of bounds for length %d", (int)(index), (int)(length)); goto exception_handler; } while(0)
#define R_PUSH_FRAME(mi_, argc_, len_, slowLabel, monitor_) do { \
        CodeAttribute *_ca = (CodeAttribute *)(mi_)->code; \
        int32_t *_base = tp - (int32_t)(argc_); \
        uint32_t _ml = _ca->maxLocals; \
        if(((int32_t)(_base - stack) + (int32_t)_ml + (int32_t)_ca->maxStack + 4) >= (int32_t)stackLength) goto slowLabel; \
        uint32_t _pc = (uint32_t)(ip - code); \
        peakSp = (int32_t)(tp - stack) + 4; \
        for(int32_t _i = (int32_t)(argc_); _i > 0; _i--) _base[4 + _i] = _base[_i]; \
        _base[1] = (int32_t)method; _base[2] = (int32_t)_pc; _base[3] = (int32_t)(_pc + (len_)); _base[4] = startSp; \
        startSp = (int32_t)(_base + 4 - stack); \
        method = (mi_); \
        this->code = code = (const uint8_t *)&((ExceptionTable *)_ca->data)[_ca->exceptionLength]; \
        lv = locals = _base + 5; \
        for(uint32_t _i = (argc_); _i < _ml; _i++) lv[_i] = 0; \
        tp = _base + 4 + _ml; \
        ip = code; \
        ops = (const void *const *)opcodes;     /* calls are safepoints (recursion has no backward branch) */ \
        if((monitor_) != NULL) lv[_ml - 1] = (int32_t)(monitor_); \
        R_JIT_CALL(mi_); \
        R_NEXT(); \
    } while(0)
#define R_FAST_CALL(mi_, argc_, len_, slowLabel) R_PUSH_FRAME(mi_, argc_, len_, slowLabel, (JObject *)NULL)
#define R_TRY_SYNC_CALL(mi_, argc_, len_, slowLabel) do { \
        CodeAttribute *_sca = (CodeAttribute *)(mi_)->code; \
        if(((int32_t)(tp - stack) - (int32_t)(argc_) + (int32_t)_sca->maxLocals + (int32_t)_sca->maxStack + 4) >= (int32_t)stackLength) goto slowLabel; \
        JObject *_r = (JObject *)tp[1 - (int32_t)(argc_)]; \
        uint32_t _me = (uint32_t)this, _exp = 0; \
        if(_r->ownId == _me && _r->monitorCount != 0xFFFF) _r->monitorCount++; \
        else if(__atomic_compare_exchange_n(&_r->ownId, &_exp, _me, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) _r->monitorCount = 1; \
        else goto slowLabel; \
        R_PUSH_FRAME(mi_, argc_, len_, slowLabel, _r); \
    } while(0)
#define R_FAST_RETURN() do { \
        int32_t *_fp = stack + startSp; \
        startSp = _fp[0]; lr = (uint32_t)_fp[-1]; \
        method = (MethodInfo *)_fp[-3]; \
        CodeAttribute *_ca = (CodeAttribute *)method->code; \
        this->code = code = (const uint8_t *)&((ExceptionTable *)_ca->data)[_ca->exceptionLength]; \
        lr = returnPc(lr, (uint32_t)_fp[-2], code); \
        lv = locals = &stack[startSp + 1]; \
        tp = _fp - 4; \
    } while(0)

    if(method->loader->getStaticInitStatus() == UNINITIALIZED) {
        startStaticInit(method->loader);
        if(excp != NULL) goto exception_handler;
        code = this->code;
        { R_LOAD(); R_NEXT(); }
    }

    R_LOAD();
    R_JIT_RETURN();
    R_NEXT();
    dbg_stop: {
        R_SAVE();
        if(dbg && !dbg->checkStop(this)) {
            if(FExec::hasTerminateRequest()) {
                // TODO - ERROR
                return;
            }
            opcodes = (const void ** volatile)opcodeLabels;
            jitLimit = stackEnd;
        }
        { R_LOAD(); goto *opcodeLabels[*ip]; }
    }
    back_edge:                          /* ip = target of a backward branch */
        ops = (const void *const *)opcodes;
#ifdef FLINT_JIT
        if(method->jitTable != NULL) { if(FJit::hasEntry(method, (uint32_t)(ip - code))) goto jit_enter; }
        else if(--method->hot == 0) goto jit_compile;
#endif
        R_NEXT();
#ifdef FLINT_JIT
    jit_compile:
        R_SAVE();
        FJit::compile(flint, this, method);
    jit_enter: {
        R_SAVE();
        while(opcodes == (const void ** volatile)opcodeLabels && FJit::enabled && FJit::hasEntry(method, pc)) {
            uint32_t why = FJit::enter(this, pc);
            code = this->code;
            if(why == FJit::EXIT_EXCEPTION) goto exception_handler;
            if(why != FJit::EXIT_CALL) break;
            /* a frame for a method without compiled code was pushed */
            if(method->jitTable == NULL && --method->hot == 0) FJit::compile(flint, this, method);
            if(method->jitTable == NULL) break;
        }
        { R_LOAD(); R_NEXT(); }
    }
#endif
    op_gc_safepoint:
        R_SAVE();
        enterSafe();
        leaveSafe();                /* returns when the collection is over */
        { R_LOAD(); R_NEXT(); }
    op_nop:
        R_ADV(1);
    op_iconst_m1:
        *++tp = -1;
        R_ADV(1);
    op_iconst_0:
    op_aconst_null:
        *++tp = 0;
        R_ADV(1);
    op_iconst_1:
        *++tp = 1;
        R_ADV(1);
    op_iconst_2:
        *++tp = 2;
        R_ADV(1);
    op_iconst_3:
        *++tp = 3;
        R_ADV(1);
    op_iconst_4:
        *++tp = 4;
        R_ADV(1);
    op_iconst_5:
        *++tp = 5;
        R_ADV(1);
    op_lconst_0:
        tp[1] = 0; tp[2] = 0; tp += 2;
        R_ADV(1);
    op_lconst_1:
        tp[1] = 1; tp[2] = 0; tp += 2;
        R_ADV(1);
    op_fconst_0:
        *++tp = 0;
        R_ADV(1);
    op_fconst_1:
        *++tp = (int32_t)0x3F800000;
        R_ADV(1);
    op_fconst_2:
        *++tp = (int32_t)0x40000000;
        R_ADV(1);
    op_dconst_0:
        tp[1] = 0; tp[2] = 0; tp += 2;
        R_ADV(1);
    op_dconst_1:
        tp[1] = 0; tp[2] = (int32_t)0x3FF00000; tp += 2;
        R_ADV(1);
    op_bipush:
        *++tp = (int8_t)ip[1];
        R_ADV(2);
    op_sipush:
        *++tp = (int16_t)((ip[1] << 8) | ip[2]);
        R_ADV(3);
    op_ldc: {
        {
            uint16_t idx = ip[1];
            ConstPoolTag t = method->loader->constTag(idx);
            if(t == CONST_INTEGER || t == CONST_FLOAT || t == CONST_STRING) {
                *++tp = (int32_t)method->loader->constValue(idx);
                R_ADV(2);
            }
        }
        R_SAVE();
        uint8_t poolIndex = code[pc + 1];
        ClassLoader *loader = method->loader;
        switch(loader->getConstPoolTag(poolIndex)) {
            case CONST_INTEGER:
                stackPushInt32(loader->getConstInteger(poolIndex));
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            case CONST_FLOAT:
                stackPushFloat(loader->getConstFloat(poolIndex));
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            case CONST_STRING: {
                JString *str = loader->getConstString(this, poolIndex);
                if(str == NULL) goto exception_handler;
                stackPushObject(str);
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            }
            case CONST_CLASS: {
                JClass *cls = loader->getConstClass(this, poolIndex);
                if(cls == NULL) goto exception_handler;
                stackPushObject(cls);
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            }
            case CONST_METHOD_TYPE:
                // TODO
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            case CONST_METHOD_HANDLE:
                // TODO
                pc += 2;
                { R_LOAD(); R_NEXT(); }
            default: {
                JClass *excpCls = flint->findClass(this, "java/lang/ClassFormatError");
                FExec::throwNew(excpCls, "Constant pool tag value (%u) is invalid in class %s", loader->getConstPoolTag(poolIndex), loader->getName());
                return;
            }
        }
    }
    op_ldc_w: {
        {
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            ConstPoolTag t = method->loader->constTag(idx);
            if(t == CONST_INTEGER || t == CONST_FLOAT || t == CONST_STRING) {
                *++tp = (int32_t)method->loader->constValue(idx);
                R_ADV(3);
            }
        }
        R_SAVE();
        uint16_t poolIndex = ARRAY_TO_INT16(&code[pc + 1]);
        ClassLoader *loader = method->loader;
        switch(loader->getConstPoolTag(poolIndex)) {
            case CONST_INTEGER:
                stackPushInt32(loader->getConstInteger(poolIndex));
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            case CONST_FLOAT:
                stackPushFloat(loader->getConstFloat(poolIndex));
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            case CONST_STRING: {
                JString *str = loader->getConstString(this, poolIndex);
                if(str == NULL) goto exception_handler;
                stackPushObject(str);
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case CONST_CLASS: {
                JClass *cls = loader->getConstClass(this, poolIndex);
                if(cls == NULL) goto exception_handler;
                stackPushObject(cls);
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case CONST_METHOD_TYPE:
                // TODO
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            case CONST_METHOD_HANDLE:
                // TODO
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            default: {
                JClass *excpCls = flint->findClass(this, "java/lang/ClassFormatError");
                FExec::throwNew(excpCls, "Constant pool tag value (%u) is invalid in class %s", loader->getConstPoolTag(poolIndex), loader->getName());
                return;
            }
        }
    }
    op_ldc2_w: {
        R_SAVE();
        uint16_t poolIndex = ARRAY_TO_INT16(&code[pc + 1]);
        ClassLoader *loader = method->loader;
        switch(loader->getConstPoolTag(poolIndex)) {
            case CONST_LONG:
                stackPushInt64(loader->getConstLong(poolIndex));
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            case CONST_DOUBLE:
                stackPushDouble(loader->getConstDouble(poolIndex));
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            default: {
                JClass *excpCls = flint->findClass(this, "java/lang/ClassFormatError");
                FExec::throwNew(excpCls, "Constant pool tag value (%u) is invalid in class %s", loader->getConstPoolTag(poolIndex), loader->getName());
                return;
            }
        }
    }
    op_iload:
    op_fload:
        *++tp = lv[ip[1]];
        R_ADV(2);
    op_iload_0:
    op_fload_0:
        *++tp = lv[0];
        R_ADV(1);
    op_iload_1:
    op_fload_1:
        *++tp = lv[1];
        R_ADV(1);
    op_iload_2:
    op_fload_2:
        *++tp = lv[2];
        R_ADV(1);
    op_iload_3:
    op_fload_3:
        *++tp = lv[3];
        R_ADV(1);
    op_lload:
    op_dload: {
        uint32_t n = ip[1];
        tp[1] = lv[n]; tp[2] = lv[n + 1]; tp += 2;
        R_ADV(2);
    }
    op_lload_0:
    op_dload_0:
        tp[1] = lv[0]; tp[2] = lv[1]; tp += 2;
        R_ADV(1);
    op_lload_1:
    op_dload_1:
        tp[1] = lv[1]; tp[2] = lv[2]; tp += 2;
        R_ADV(1);
    op_lload_2:
    op_dload_2:
        tp[1] = lv[2]; tp[2] = lv[3]; tp += 2;
        R_ADV(1);
    op_lload_3:
    op_dload_3:
        tp[1] = lv[3]; tp[2] = lv[4]; tp += 2;
        R_ADV(1);
    op_aload:
        *++tp = lv[ip[1]];
        R_ADV(2);
    op_aload_0:
        *++tp = lv[0];
        R_ADV(1);
    op_aload_1:
        *++tp = lv[1];
        R_ADV(1);
    op_aload_2:
        *++tp = lv[2];
        R_ADV(1);
    op_aload_3:
        *++tp = lv[3];
        R_ADV(1);
    op_iaload:
    op_faload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((int32_t *)obj->data)[index];
        R_ADV(1);
    }
    op_laload:
    op_daload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((int32_t *)obj->data)[2 * index]; tp[1] = ((int32_t *)obj->data)[2 * index + 1]; tp++;
        R_ADV(1);
    }
    op_aaload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((int32_t *)obj->data)[index];
        R_ADV(1);
    }
    op_baload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((int8_t *)obj->data)[index];
        R_ADV(1);
    }
    op_caload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((uint16_t *)obj->data)[index];
        R_ADV(1);
    }
    op_saload: {
        int32_t index = tp[0];
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) { R_SAVE(); goto load_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        tp--;
        tp[0] = ((int16_t *)obj->data)[index];
        R_ADV(1);
    }
    op_istore:
    op_fstore:
        lv[ip[1]] = *tp--;
        R_ADV(2);
    op_lstore:
    op_dstore: {
        uint32_t n = ip[1];
        lv[n] = tp[-1]; lv[n + 1] = tp[0]; tp -= 2;
        R_ADV(2);
    }
    op_astore:
        lv[ip[1]] = *tp--;
        R_ADV(2);
    op_istore_0:
    op_fstore_0:
        lv[0] = *tp--;
        R_ADV(1);
    op_istore_1:
    op_fstore_1:
        lv[1] = *tp--;
        R_ADV(1);
    op_istore_2:
    op_fstore_2:
        lv[2] = *tp--;
        R_ADV(1);
    op_istore_3:
    op_fstore_3:
        lv[3] = *tp--;
        R_ADV(1);
    op_lstore_0:
    op_dstore_0:
        lv[0] = tp[-1]; lv[1] = tp[0]; tp -= 2;
        R_ADV(1);
    op_lstore_1:
    op_dstore_1:
        lv[1] = tp[-1]; lv[2] = tp[0]; tp -= 2;
        R_ADV(1);
    op_lstore_2:
    op_dstore_2:
        lv[2] = tp[-1]; lv[3] = tp[0]; tp -= 2;
        R_ADV(1);
    op_lstore_3:
    op_dstore_3:
        lv[3] = tp[-1]; lv[4] = tp[0]; tp -= 2;
        R_ADV(1);
    op_astore_0:
        lv[0] = *tp--;
        R_ADV(1);
    op_astore_1:
        lv[1] = *tp--;
        R_ADV(1);
    op_astore_2:
        lv[2] = *tp--;
        R_ADV(1);
    op_astore_3:
        lv[3] = *tp--;
        R_ADV(1);
    op_aastore: {
        int32_t index = tp[-1];
        JObject *obj = (JObject *)tp[-2];
        if(obj == NULL) { R_SAVE(); goto store_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        JObject *val = (JObject *)tp[0];
        if(val != NULL && obj->type != objectArrayCls) {
            const TCEntry *e = NULL;
            if(tcache != NULL) e = &tcache[(((uint32_t)val->type >> 3) ^ ((uint32_t)obj->type >> 5) ^ 1) & (TC_SIZE - 1)];
            if(e == NULL || val->type == NULL || e->from != val->type || e->to != (JClass *)((uint32_t)obj->type | 1) || !e->result) {
                R_SAVE();
                if(!canStore(obj, val)) {
                    if(excp == NULL) FExec::throwNew(flint->findClass(this, "java/lang/ArrayStoreException"), "%s", val->getTypeName());
                    goto exception_handler;
                }
            }
        }
        ((int32_t *)obj->data)[index] = tp[0];
        tp -= 3;
        R_ADV(1);
    }
    op_iastore:
    op_fastore: {
        int32_t index = tp[-1];
        JObject *obj = (JObject *)tp[-2];
        if(obj == NULL) { R_SAVE(); goto store_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        ((int32_t *)obj->data)[index] = tp[0];
        tp -= 3;
        R_ADV(1);
    }
    op_lastore:
    op_dastore: {
        int32_t index = tp[-2];
        JObject *obj = (JObject *)tp[-3];
        if(obj == NULL) { R_SAVE(); goto store_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        ((int32_t *)obj->data)[2 * index] = tp[-1]; ((int32_t *)obj->data)[2 * index + 1] = tp[0];
        tp -= 4;
        R_ADV(1);
    }
    op_bastore: {
        int32_t index = tp[-1];
        JObject *obj = (JObject *)tp[-2];
        if(obj == NULL) { R_SAVE(); goto store_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        ((int8_t *)obj->data)[index] = (int8_t)tp[0];
        tp -= 3;
        R_ADV(1);
    }
    op_castore:
    op_sastore: {
        int32_t index = tp[-1];
        JObject *obj = (JObject *)tp[-2];
        if(obj == NULL) { R_SAVE(); goto store_null_array_excp; }
        uint32_t length = obj->size;
        if((uint32_t)index >= length) R_AIOOBE(index, length);
        ((int16_t *)obj->data)[index] = (int16_t)tp[0];
        tp -= 3;
        R_ADV(1);
    }
    op_pop:
        tp--;
        R_ADV(1);
    op_pop2:
        tp -= 2;
        R_ADV(1);
    op_dup:
        tp[1] = tp[0]; tp++;
        R_ADV(1);
    op_dup_x1: {
        int32_t v1 = tp[0], v2 = tp[-1];
        tp[1] = v1; tp[0] = v2; tp[-1] = v1; tp++;
        R_ADV(1);
    }
    op_dup_x2: {
        int32_t v1 = tp[0], v2 = tp[-1], v3 = tp[-2];
        tp[1] = v1; tp[0] = v2; tp[-1] = v3; tp[-2] = v1; tp++;
        R_ADV(1);
    }
    op_dup2:
        tp[1] = tp[-1]; tp[2] = tp[0]; tp += 2;
        R_ADV(1);
    op_dup2_x1: {
        int32_t v1 = tp[0], v2 = tp[-1], v3 = tp[-2];
        tp[2] = v1; tp[1] = v2; tp[0] = v3; tp[-1] = v1; tp[-2] = v2; tp += 2;
        R_ADV(1);
    }
    op_dup2_x2: {
        int32_t v1 = tp[0], v2 = tp[-1], v3 = tp[-2], v4 = tp[-3];
        tp[2] = v1; tp[1] = v2; tp[0] = v3; tp[-1] = v4; tp[-2] = v1; tp[-3] = v2; tp += 2;
        R_ADV(1);
    }
    op_iadd:
        tp[-1] = (int32_t)((uint32_t)tp[-1] + (uint32_t)tp[0]);
        tp--;
        R_ADV(1);
    op_ladd: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a + b));
        tp -= 2;
        R_ADV(1);
    }
    op_fadd: {
        float r = R_F32(tp[-1]) + R_F32(tp[0]);
        tp--;
        tp[0] = R_I32(r);
        R_ADV(1);
    }
    op_dadd: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        stackPushDouble(value1 + value2);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_isub:
        tp[-1] = (int32_t)((uint32_t)tp[-1] - (uint32_t)tp[0]);
        tp--;
        R_ADV(1);
    op_lsub: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a - b));
        tp -= 2;
        R_ADV(1);
    }
    op_fsub: {
        float r = R_F32(tp[-1]) - R_F32(tp[0]);
        tp--;
        tp[0] = R_I32(r);
        R_ADV(1);
    }
    op_dsub: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        stackPushDouble(value1 - value2);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_imul:
        tp[-1] = (int32_t)((uint32_t)tp[-1] * (uint32_t)tp[0]);
        tp--;
        R_ADV(1);
    op_lmul: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a * b));
        tp -= 2;
        R_ADV(1);
    }
    op_fmul: {
        float r = R_F32(tp[-1]) * R_F32(tp[0]);
        tp--;
        tp[0] = R_I32(r);
        R_ADV(1);
    }
    op_dmul: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        stackPushDouble(value1 * value2);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_idiv: {
        int32_t b = tp[0];
        if(b == 0) { R_SAVE(); goto divided_by_zero_excp; }
        int32_t a = tp[-1];
        tp[-1] = (b == -1) ? (int32_t)(0u - (uint32_t)a) : a / b;
        tp--;
        R_ADV(1);
    }
    op_ldiv: {
        int64_t b = R_RD64(tp - 1);
        if(b == 0) { R_SAVE(); goto divided_by_zero_excp; }
        int64_t a = R_RD64(tp - 3);
        R_WR64(tp - 3, (b == -1) ? (int64_t)(0ull - (uint64_t)a) : a / b);
        tp -= 2;
        R_ADV(1);
    }
    op_fdiv: {
        float r = R_F32(tp[-1]) / R_F32(tp[0]);
        tp--;
        tp[0] = R_I32(r);
        R_ADV(1);
    }
    op_ddiv: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        stackPushDouble(value1 / value2);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_irem: {
        int32_t b = tp[0];
        if(b == 0) { R_SAVE(); goto divided_by_zero_excp; }
        int32_t a = tp[-1];
        tp[-1] = (b == -1) ? 0 : a % b;
        tp--;
        R_ADV(1);
    }
    op_lrem: {
        int64_t b = R_RD64(tp - 1);
        if(b == 0) { R_SAVE(); goto divided_by_zero_excp; }
        int64_t a = R_RD64(tp - 3);
        R_WR64(tp - 3, (b == -1) ? 0 : a % b);
        tp -= 2;
        R_ADV(1);
    }
    op_frem: {
        R_SAVE();
        float value2 = stackPopFloat();
        float value1 = stackPopFloat();
        stackPushFloat(fmodf(value1, value2));
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_drem: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        stackPushDouble(fmod(value1, value2));
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_ineg:
        tp[0] = (int32_t)(0u - (uint32_t)tp[0]);
        R_ADV(1);
    op_lneg:
        R_WR64(tp - 1, (int64_t)(0ull - (uint64_t)R_RD64(tp - 1)));
        R_ADV(1);
    op_fneg:
        tp[0] ^= (int32_t)0x80000000;
        R_ADV(1);
    op_dneg:
        R_SAVE();
        stackPushDouble(-stackPopDouble());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_ishl:
        tp[-1] = (int32_t)((uint32_t)tp[-1] << (tp[0] & 31));
        tp--;
        R_ADV(1);
    op_lshl: {
        int32_t s = tp[0] & 63;
        tp--;
        R_WR64(tp - 1, (int64_t)((uint64_t)R_RD64(tp - 1) << s));
        R_ADV(1);
    }
    op_ishr:
        tp[-1] = tp[-1] >> (tp[0] & 31);
        tp--;
        R_ADV(1);
    op_lshr: {
        int32_t s = tp[0] & 63;
        tp--;
        R_WR64(tp - 1, R_RD64(tp - 1) >> s);
        R_ADV(1);
    }
    op_iushr:
        tp[-1] = (int32_t)((uint32_t)tp[-1] >> (tp[0] & 31));
        tp--;
        R_ADV(1);
    op_lushr: {
        int32_t s = tp[0] & 63;
        tp--;
        R_WR64(tp - 1, (int64_t)((uint64_t)R_RD64(tp - 1) >> s));
        R_ADV(1);
    }
    op_iand:
        tp[-1] = tp[-1] & tp[0];
        tp--;
        R_ADV(1);
    op_land: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a & b));
        tp -= 2;
        R_ADV(1);
    }
    op_ior:
        tp[-1] = tp[-1] | tp[0];
        tp--;
        R_ADV(1);
    op_lor: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a | b));
        tp -= 2;
        R_ADV(1);
    }
    op_ixor:
        tp[-1] = tp[-1] ^ tp[0];
        tp--;
        R_ADV(1);
    op_lxor: {
        uint64_t a = (uint64_t)R_RD64(tp - 3), b = (uint64_t)R_RD64(tp - 1);
        R_WR64(tp - 3, (int64_t)(a ^ b));
        tp -= 2;
        R_ADV(1);
    }
    op_iinc:
        lv[ip[1]] += (int8_t)ip[2];
        R_ADV(3);
    op_i2l: {
        int32_t v = tp[0];
        tp[1] = v >> 31; tp++;
        R_ADV(1);
    }
    op_i2f: {
        float value = (float)tp[0];
        tp[0] = R_I32(value);
        R_ADV(1);
    }
    op_i2d:
        R_SAVE();
        stackPushDouble(stackPopInt32());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_l2i:
        tp--;
        R_ADV(1);
    op_l2f:
        R_SAVE();
        stackPushFloat(stackPopInt64());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_l2d:
        R_SAVE();
        stackPushDouble(stackPopInt64());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_f2i:
        tp[0] = F2I(R_F32(tp[0]));
        R_ADV(1);
    op_f2l:
        R_SAVE();
        stackPushInt64(F2L(stackPopFloat()));
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_f2d:
        R_SAVE();
        stackPushDouble(stackPopFloat());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_d2i:
        R_SAVE();
        stackPushInt32(D2I(stackPopDouble()));
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_d2l:
        R_SAVE();
        stackPushInt64(D2L(stackPopDouble()));
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_d2f:
        R_SAVE();
        stackPushFloat(stackPopDouble());
        pc++;
        { R_LOAD(); R_NEXT(); }
    op_i2b:
        tp[0] = (int8_t)tp[0];
        R_ADV(1);
    op_i2c:
        tp[0] = (uint16_t)tp[0];
        R_ADV(1);
    op_i2s:
        tp[0] = (int16_t)tp[0];
        R_ADV(1);
    op_lcmp: {
        int64_t a = R_RD64(tp - 3), b = R_RD64(tp - 1);
        tp -= 3;
        tp[0] = (a == b) ? 0 : ((a < b) ? -1 : 1);
        R_ADV(1);
    }
    op_fcmpl:
    op_fcmpg: {
        float value2 = R_F32(tp[0]), value1 = R_F32(tp[-1]);
        tp--;
        tp[0] = (value1 > value2) ? 1 : (value1 == value2) ? 0 : (value1 < value2) ? -1 : (*ip == OP_FCMPL) ? -1 : 1;
        R_ADV(1);
    }
    op_dcmpl:
    op_dcmpg: {
        R_SAVE();
        double value2 = stackPopDouble();
        double value1 = stackPopDouble();
        if((value1 != value1) || (value2 != value2))
            stackPushInt32((code[pc] == OP_DCMPL) ? -1 : 1);
        else if(value1 > value2)
            stackPushInt32(1);
        else if(value1 == value2)
            stackPushInt32(0);
        else
            stackPushInt32(-1);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_ifeq:
    op_ifnull:
        { int32_t v = *tp--; R_BRANCH(v == 0); }
    op_ifne:
    op_ifnonnull:
        { int32_t v = *tp--; R_BRANCH(v != 0); }
    op_iflt:
        { int32_t v = *tp--; R_BRANCH(v < 0); }
    op_ifge:
        { int32_t v = *tp--; R_BRANCH(v >= 0); }
    op_ifgt:
        { int32_t v = *tp--; R_BRANCH(v > 0); }
    op_ifle:
        { int32_t v = *tp--; R_BRANCH(v <= 0); }
    op_if_icmpeq:
    op_if_acmpeq:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a == b); }
    op_if_icmpne:
    op_if_acmpne:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a != b); }
    op_if_icmplt:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a < b); }
    op_if_icmpge:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a >= b); }
    op_if_icmpgt:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a > b); }
    op_if_icmple:
        { int32_t b = tp[0], a = tp[-1]; tp -= 2; R_BRANCH(a <= b); }
    op_goto:
        R_BRANCH(1);
    op_goto_w: {
        int32_t off = (int32_t)(((uint32_t)ip[1] << 24) | ((uint32_t)ip[2] << 16) | ((uint32_t)ip[3] << 8) | ip[4]);
        ip += off;
        if(off <= 0) goto back_edge;
        R_NEXT();
    }
    op_jsr:
        R_SAVE();
        stackPushInt32(pc + 3);
        pc += ARRAY_TO_INT16(&code[pc + 1]);
        { R_LOAD(); R_NEXT(); }
    op_jsrw:
        R_SAVE();
        stackPushInt32(pc + 5);
        pc += ARRAY_TO_INT32(&code[pc + 1]);
        { R_LOAD(); R_NEXT(); }
    op_ret:
        R_SAVE();
        pc = locals[code[pc + 1]];
        { R_LOAD(); R_NEXT(); }
    op_tableswitch: {
        int32_t index = *tp--;
        uint32_t cpc = (uint32_t)(ip - code);
        const uint8_t *table = &ip[1 + ((4 - ((cpc + 1) % 4)) % 4)];
        int32_t low = ARRAY_TO_INT32(&table[4]);
        int32_t high = ARRAY_TO_INT32(&table[8]);
        int32_t off = (index < low || index > high) ? ARRAY_TO_INT32(table) : ARRAY_TO_INT32(&table[12 + (index - low) * 4]);
        ip += off;
        if(off <= 0) goto back_edge;
        R_NEXT();
    }
    op_lookupswitch: {
        int32_t key = *tp--;
        uint32_t cpc = (uint32_t)(ip - code);
        const uint8_t *table = &ip[1 + ((4 - ((cpc + 1) % 4)) % 4)];
        int32_t off = ARRAY_TO_INT32(table);
        int32_t npairs = ARRAY_TO_INT32(&table[4]);
        table = &table[8];
        while(npairs--) {
            if(key == ARRAY_TO_INT32(table)) { off = ARRAY_TO_INT32(&table[4]); break; }
            table = &table[8];
        }
        ip += off;
        if(off <= 0) goto back_edge;
        R_NEXT();
    }
    op_ireturn:
    op_freturn: {
        if(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) {
            if((method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) != METHOD_SYNCHRONIZED) goto ireturn_slow;
            JObject *_o = (JObject *)lv[((CodeAttribute *)method->code)->maxLocals - 1];
            if(_o == NULL || _o->ownId != (uint32_t)this || _o->monitorCount == 0) goto ireturn_slow;
            if(--_o->monitorCount == 0) __atomic_store_n(&_o->ownId, 0, __ATOMIC_RELEASE);
        }
        {
            int32_t v = *tp;
            R_FAST_RETURN();
            *++tp = v;
            peakSp = (int32_t)(tp - stack);
            ip = code + lr;
            R_JIT_RETURN();
            R_NEXT();
        }
    ireturn_slow:
        R_SAVE();
        int32_t retVal = stackPopInt32();
        if(!(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT))) fastReturn(); else restoreContext();
        code = this->code;
        stackPushInt32(retVal);
        peakSp = sp;
        pc = lr;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_lreturn:
    op_dreturn: {
        if(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) {
            if((method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) != METHOD_SYNCHRONIZED) goto lreturn_slow;
            JObject *_o = (JObject *)lv[((CodeAttribute *)method->code)->maxLocals - 1];
            if(_o == NULL || _o->ownId != (uint32_t)this || _o->monitorCount == 0) goto lreturn_slow;
            if(--_o->monitorCount == 0) __atomic_store_n(&_o->ownId, 0, __ATOMIC_RELEASE);
        }
        {
            int32_t lo = tp[-1], hi = tp[0];
            R_FAST_RETURN();
            tp[1] = lo; tp[2] = hi; tp += 2;
            peakSp = (int32_t)(tp - stack);
            ip = code + lr;
            R_JIT_RETURN();
            R_NEXT();
        }
    lreturn_slow:
        R_SAVE();
        int64_t retVal = stackPopInt64();
        if(!(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT))) fastReturn(); else restoreContext();
        code = this->code;
        stackPushInt64(retVal);
        peakSp = sp;
        pc = lr;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_areturn: {
        if(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) {
            if((method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) != METHOD_SYNCHRONIZED) goto areturn_slow;
            JObject *_o = (JObject *)lv[((CodeAttribute *)method->code)->maxLocals - 1];
            if(_o == NULL || _o->ownId != (uint32_t)this || _o->monitorCount == 0) goto areturn_slow;
            if(--_o->monitorCount == 0) __atomic_store_n(&_o->ownId, 0, __ATOMIC_RELEASE);
        }
        {
            int32_t v = *tp;
            R_FAST_RETURN();
            *++tp = v;
            peakSp = (int32_t)(tp - stack);
            ip = code + lr;
            R_JIT_RETURN();
            R_NEXT();
        }
    areturn_slow:
        R_SAVE();
        int32_t retVal = (int32_t)stackPopObject();
        if(!(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT))) fastReturn(); else restoreContext();
        code = this->code;
        stackPushObject((JObject *)retVal);
        peakSp = sp;
        pc = lr;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_return: {
        if(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) {
            if((method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT)) != METHOD_SYNCHRONIZED) goto vreturn_slow;
            JObject *_o = (JObject *)lv[((CodeAttribute *)method->code)->maxLocals - 1];
            if(_o == NULL || _o->ownId != (uint32_t)this || _o->monitorCount == 0) goto vreturn_slow;
            if(--_o->monitorCount == 0) __atomic_store_n(&_o->ownId, 0, __ATOMIC_RELEASE);
        }
        {
            
            R_FAST_RETURN();
            
            peakSp = (int32_t)(tp - stack);
            ip = code + lr;
            R_JIT_RETURN();
            R_NEXT();
        }
    vreturn_slow:
        R_SAVE();
        if(!(method->accessFlag & (METHOD_SYNCHRONIZED | METHOD_CLINIT))) fastReturn(); else restoreContext();
        code = this->code;
        peakSp = sp;
        pc = lr;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_getstatic: {
        R_SAVE();
        ConstField *constField = method->loader->getConstField(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constField == NULL) goto exception_handler;
        ClassLoader *clsLoader = staticFieldOwner(constField);
        if(clsLoader == NULL) {
            if(excp != NULL) goto exception_handler;
            if(FExec::hasTerminateRequest()) return;
            code = this->code;
            { R_LOAD(); R_NEXT(); }
        }
        {
            StaticInitStatus initStatus = clsLoader->getStaticInitStatus();
            FieldValue *fieldValue = clsLoader->getStaticField(this, constField);
            if(fieldValue == NULL) goto exception_handler;
            if(initStatus == INITIALIZED && code[pc] == OP_GETSTATIC) {
                char d = constField->nameAndType->desc[0];
                constField->staticValue = fieldValue;
                __atomic_thread_fence(__ATOMIC_RELEASE);
                ((uint8_t *)code)[pc] = (d == 'J' || d == 'D') ? OP_GETSTATIC_Q64 : (d == 'L' || d == '[') ? OP_GETSTATIC_QA : OP_GETSTATIC_Q32;
            }
            switch(constField->nameAndType->desc[0]) {
                case 'J':
                case 'D': {
                    stackPushInt64(fieldValue->getInt64());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                case 'L':
                case '[': {
                    stackPushObject(fieldValue->getObj());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                default: {
                    stackPushInt32(fieldValue->getInt32());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
            }
        }
    }
    op_putstatic: {
        R_SAVE();
        ConstField *constField = method->loader->getConstField(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constField == NULL) goto exception_handler;
        ClassLoader *clsLoader = staticFieldOwner(constField);
        if(clsLoader == NULL) {
            if(excp != NULL) goto exception_handler;
            if(FExec::hasTerminateRequest()) return;
            code = this->code;
            { R_LOAD(); R_NEXT(); }
        }
        {
            StaticInitStatus initStatus = clsLoader->getStaticInitStatus();
            FieldValue *fieldValue = clsLoader->getStaticField(this, constField);
            if(fieldValue == NULL) goto exception_handler;
            if(initStatus == INITIALIZED && code[pc] == OP_PUTSTATIC) {
                char d = constField->nameAndType->desc[0];
                constField->staticValue = fieldValue;
                __atomic_thread_fence(__ATOMIC_RELEASE);
                ((uint8_t *)code)[pc] = (d == 'J' || d == 'D') ? OP_PUTSTATIC_Q64 : (d == 'Z' || d == 'B') ? OP_PUTSTATIC_QB :
                                        (d == 'C') ? OP_PUTSTATIC_QC : (d == 'S') ? OP_PUTSTATIC_QS : OP_PUTSTATIC_Q32;
            }
            switch(constField->nameAndType->desc[0]) {
                case 'Z':
                case 'B': {
                    fieldValue->setInt32((int8_t)stackPopInt32());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                case 'C': {
                    fieldValue->setInt32((uint16_t)stackPopInt32());     /* char is unsigned */
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                case 'S': {
                    fieldValue->setInt32((int16_t)stackPopInt32());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                case 'J':
                case 'D': {
                    fieldValue->setInt64(stackPopInt64());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                case 'L':
                case '[': {
                    fieldValue->setObj(stackPopObject());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
                default: {
                    fieldValue->setInt32(stackPopInt32());
                    pc += 3;
                    { R_LOAD(); R_NEXT(); }
                }
            }
        }
    }
    op_getfield: {
        R_SAVE();
        ConstField *constField = method->loader->getConstField(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constField == NULL) goto exception_handler;
        JObject *obj = stackPopObject();
        if(obj == NULL) {
            printBacktrace();
            JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
            FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
            goto exception_handler;
        }
        FieldValue *fieldValue = obj->getField(this, constField);
        if(fieldValue == NULL) goto exception_handler;
        if(code[pc] == OP_GETFIELD && constField->isResolved()) {
            char d = constField->nameAndType->desc[0];
            ((uint8_t *)code)[pc] = (d == 'J' || d == 'D') ? OP_GETFIELD_Q64 : (d == 'L' || d == '[') ? OP_GETFIELD_QA : OP_GETFIELD_Q32;
        }
        switch(constField->nameAndType->desc[0]) {
            case 'J':
            case 'D': {
                stackPushInt64(fieldValue->getInt64());
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case 'L':
            case '[': {
                stackPushObject(fieldValue->getObj());
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            default: {
                stackPushInt32(fieldValue->getInt32());
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
        }
    }
    op_putfield: {
        R_SAVE();
        ConstField *constField = method->loader->getConstField(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constField == NULL) goto exception_handler;
        switch(constField->nameAndType->desc[0]) {
            case 'Z':
            case 'B': {
                int32_t value = stackPopInt32();
                JObject *obj = stackPopObject();
                if(obj == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
                    FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
                    goto exception_handler;
                }
                FieldValue *fieldValue = obj->getField(this, constField);
                if(fieldValue == NULL) goto exception_handler;
                fieldValue->setInt32((int8_t)value);
                if(code[pc] == OP_PUTFIELD && constField->isResolved()) ((uint8_t *)code)[pc] = OP_PUTFIELD_QB;
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case 'C':
            case 'S': {
                int32_t value = stackPopInt32();
                JObject *obj = stackPopObject();
                if(obj == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
                    FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
                    goto exception_handler;
                }
                FieldValue *fieldValue = obj->getField(this, constField);
                if(fieldValue == NULL) goto exception_handler;
                bool isChar = constField->nameAndType->desc[0] == 'C';
                fieldValue->setInt32(isChar ? (int32_t)(uint16_t)value : (int32_t)(int16_t)value);   /* char is unsigned */
                if(code[pc] == OP_PUTFIELD && constField->isResolved()) ((uint8_t *)code)[pc] = isChar ? OP_PUTFIELD_QC : OP_PUTFIELD_QS;
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case 'J':
            case 'D': {
                int64_t value = stackPopInt64();
                JObject *obj = stackPopObject();
                if(obj == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
                    FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
                    goto exception_handler;
                }
                FieldValue *fieldValue = obj->getField(this, constField);
                if(fieldValue == NULL) goto exception_handler;
                fieldValue->setInt64(value);
                if(code[pc] == OP_PUTFIELD && constField->isResolved()) ((uint8_t *)code)[pc] = OP_PUTFIELD_Q64;
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            case 'L':
            case '[': {
                JObject *value = stackPopObject();
                JObject *obj = stackPopObject();
                if(obj == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
                    FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
                    goto exception_handler;
                }
                FieldValue *fieldValue = obj->getField(this, constField);
                if(fieldValue == NULL) goto exception_handler;
                fieldValue->setObj(value);
                if(code[pc] == OP_PUTFIELD && constField->isResolved()) ((uint8_t *)code)[pc] = OP_PUTFIELD_Q32;
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
            default: {
                int32_t value = stackPopInt32();
                JObject *obj = stackPopObject();
                if(obj == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/NullPointerException");
                    FExec::throwNew(excpCls, "Cannot access field %s.%s from null object", constField->className, constField->nameAndType->name);
                    goto exception_handler;
                }
                FieldValue *fieldValue = obj->getField(this, constField);
                if(fieldValue == NULL) goto exception_handler;
                fieldValue->setInt32(value);
                if(code[pc] == OP_PUTFIELD && constField->isResolved()) ((uint8_t *)code)[pc] = OP_PUTFIELD_Q32;
                pc += 3;
                { R_LOAD(); R_NEXT(); }
            }
        }
    }
    /* ---- quickened field access (see OP_GETFIELD_Q32 in flint_opcodes.h). A null receiver
     * goes back to the slow handler, which raises the NullPointerException. ---- */
    op_getfield_q32: {
        JObject *obj = (JObject *)tp[0];
        if(obj == NULL) goto *opcodeLabels[OP_GETFIELD];
        tp[0] = (int32_t)((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value;
        R_ADV(3);
    }
    op_getfield_qa: {
        JObject *obj = (JObject *)tp[0];
        if(obj == NULL) goto *opcodeLabels[OP_GETFIELD];
        tp[0] = (int32_t)((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value;
        R_ADV(3);
    }
    op_getfield_q64: {
        JObject *obj = (JObject *)tp[0];
        if(obj == NULL) goto *opcodeLabels[OP_GETFIELD];
        FieldValue *fv = &((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()];
        tp[0] = (int32_t)fv[0].value; tp[1] = (int32_t)fv[1].value; tp++;
        R_ADV(3);
    }
    op_putfield_q32: {
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) goto *opcodeLabels[OP_PUTFIELD];
        ((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value = (uint32_t)tp[0];
        tp -= 2;
        R_ADV(3);
    }
    op_putfield_qb: {
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) goto *opcodeLabels[OP_PUTFIELD];
        ((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value = (uint32_t)(int32_t)(int8_t)tp[0];
        tp -= 2;
        R_ADV(3);
    }
    op_putfield_qc: {
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) goto *opcodeLabels[OP_PUTFIELD];
        ((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value = (uint32_t)(uint16_t)tp[0];
        tp -= 2;
        R_ADV(3);
    }
    op_putfield_qs: {
        JObject *obj = (JObject *)tp[-1];
        if(obj == NULL) goto *opcodeLabels[OP_PUTFIELD];
        ((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()].value = (uint32_t)(int32_t)(int16_t)tp[0];
        tp -= 2;
        R_ADV(3);
    }
    op_putfield_q64: {
        JObject *obj = (JObject *)tp[-2];
        if(obj == NULL) goto *opcodeLabels[OP_PUTFIELD];
        FieldValue *fv = &((FieldValue *)obj->data)[method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->slot()];
        fv[0].value = (uint32_t)tp[-1]; fv[1].value = (uint32_t)tp[0];
        tp -= 3;
        R_ADV(3);
    }
    op_getstatic_q32:
        *++tp = (int32_t)method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value;
        R_ADV(3);
    op_getstatic_qa:
        *++tp = (int32_t)method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value;
        R_ADV(3);
    op_getstatic_q64: {
        FieldValue *fv = method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue;
        tp[1] = (int32_t)fv[0].value; tp[2] = (int32_t)fv[1].value; tp += 2;
        R_ADV(3);
    }
    op_putstatic_q32:
        method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value = (uint32_t)tp[0];
        tp--;
        R_ADV(3);
    op_putstatic_qb:
        method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value = (uint32_t)(int32_t)(int8_t)tp[0];
        tp--;
        R_ADV(3);
    op_putstatic_qc:
        method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value = (uint32_t)(uint16_t)tp[0];
        tp--;
        R_ADV(3);
    op_putstatic_qs:
        method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue->value = (uint32_t)(int32_t)(int16_t)tp[0];
        tp--;
        R_ADV(3);
    op_putstatic_q64: {
        FieldValue *fv = method->loader->quickConstField((uint16_t)((ip[1] << 8) | ip[2]))->staticValue;
        fv[0].value = (uint32_t)tp[-1]; fv[1].value = (uint32_t)tp[0];
        tp -= 2;
        R_ADV(3);
    }
    op_invokevirtual: {
        {
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx)) {
                ConstMethod *cm = (ConstMethod *)method->loader->constValue(idx);
                uint32_t argc = cm->argc;
                JObject *obj = (JObject *)tp[-(int32_t)argc];
                if(obj != NULL && obj->type != NULL) {
                    MethodInfo *mi = icPeek(obj->type, cm);
                    if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS)) R_FAST_CALL(mi, argc + 1, 3, invokevirtual_slow);
                    else if(mi != NULL && (mi->accessFlag & (METHOD_SYNCHRONIZED | METHOD_NATIVE | METHOD_CLINIT | METHOD_STATIC)) == METHOD_SYNCHRONIZED) R_TRY_SYNC_CALL(mi, argc + 1, 3, invokevirtual_slow);
                    else if(mi != NULL && (mi->accessFlag & (METHOD_NATIVE | METHOD_SYNCHRONIZED)) == METHOD_NATIVE) {
                        R_SAVE();
                        lr = pc + 3;
                        invokeNativeMethod(mi, argc + 1);
                        if(excp != NULL) goto exception_handler;
                        R_LOAD();
                        R_NEXT();
                    }
                }
            }
        }
    invokevirtual_slow:
        R_SAVE();
        ConstMethod *constMethod = method->loader->constMethodFast(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constMethod == NULL) goto exception_handler;
        {
            uint32_t argc = constMethod->argc;
            JObject *obj = (JObject *)stack[sp - (int32_t)argc];
            if(obj != NULL && obj->type != NULL) {
                MethodInfo *mi = icPeek(obj->type, constMethod);
                if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS) && fastCall(mi, argc + 1, pc + 3)) {
                    code = this->code;
                    { R_LOAD(); R_NEXT(); }
                }
            }
        }
        invokeVirtual(constMethod);
        if(excp != NULL) goto exception_handler;
        code = this->code;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_invokespecial: {
        {
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx)) {
                ConstMethod *cm = (ConstMethod *)method->loader->constValue(idx);
                MethodInfo *mi = cm->methodInfo;
                uint32_t argc = (uint32_t)cm->argc + 1;
                if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS) && tp[1 - (int32_t)argc] != 0)
                    R_FAST_CALL(mi, argc, 3, invokespecial_slow);
                else if(mi != NULL && (mi->accessFlag & (METHOD_SYNCHRONIZED | METHOD_NATIVE | METHOD_CLINIT | METHOD_STATIC)) == METHOD_SYNCHRONIZED && tp[1 - (int32_t)argc] != 0)
                    R_TRY_SYNC_CALL(mi, argc, 3, invokespecial_slow);
            }
        }
    invokespecial_slow:
        R_SAVE();
        ConstMethod *constMethod = method->loader->constMethodFast(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constMethod == NULL) goto exception_handler;
        {
            MethodInfo *mi = constMethod->methodInfo;
            uint32_t argc = constMethod->argc + 1;
            if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS) && stack[sp - (int32_t)argc + 1] != 0 &&
               fastCall(mi, argc, pc + 3)) {
                code = this->code;
                { R_LOAD(); R_NEXT(); }
            }
        }
        invokeSpecial(constMethod);
        if(excp != NULL) goto exception_handler;
        code = this->code;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_invokestatic: {
        {
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx)) {
                ConstMethod *cm = (ConstMethod *)method->loader->constValue(idx);
                MethodInfo *mi = cm->methodInfo;
                if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS)) R_FAST_CALL(mi, cm->argc, 3, invokestatic_slow);
                else if(mi != NULL && (mi->accessFlag & (METHOD_NATIVE | METHOD_SYNCHRONIZED)) == METHOD_NATIVE) {
                    R_SAVE();
                    lr = pc + 3;
                    invokeNativeMethod(mi, cm->argc);
                    if(excp != NULL) goto exception_handler;
                    R_LOAD();
                    R_NEXT();
                }
            }
        }
    invokestatic_slow:
        R_SAVE();
        ConstMethod *constMethod = method->loader->constMethodFast(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(constMethod == NULL) goto exception_handler;
        {
            MethodInfo *mi = constMethod->methodInfo;
            if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS) && fastCall(mi, constMethod->argc, pc + 3)) {
                code = this->code;
                { R_LOAD(); R_NEXT(); }
            }
        }
        invokeStatic(constMethod);
        if(excp != NULL) goto exception_handler;
        code = this->code;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_invokeinterface: {
        {
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx)) {
                ConstInterfaceMethod *cm = (ConstInterfaceMethod *)method->loader->constValue(idx);
                uint32_t count = ip[3];
                JObject *obj = (JObject *)tp[1 - (int32_t)count];
                if(obj != NULL && obj->type != NULL) {
                    MethodInfo *mi = icPeek(obj->type, cm);
                    if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS)) R_FAST_CALL(mi, count, 5, invokeinterface_slow);
                    else if(mi != NULL && (mi->accessFlag & (METHOD_SYNCHRONIZED | METHOD_NATIVE | METHOD_CLINIT | METHOD_STATIC)) == METHOD_SYNCHRONIZED) R_TRY_SYNC_CALL(mi, count, 5, invokeinterface_slow);
                }
            }
        }
    invokeinterface_slow:
        R_SAVE();
        ConstInterfaceMethod *interfaceMethod = method->loader->constInterfaceMethodFast(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(interfaceMethod == NULL) goto exception_handler;
        uint8_t count = code[pc + 3];
        {
            JObject *obj = (JObject *)stack[sp - (int32_t)count + 1];
            if(obj != NULL && obj->type != NULL) {
                MethodInfo *mi = icPeek(obj->type, interfaceMethod);
                if(mi != NULL && !(mi->accessFlag & FAST_CALL_FLAGS) && fastCall(mi, count, pc + 5)) {
                    code = this->code;
                    { R_LOAD(); R_NEXT(); }
                }
            }
        }
        invokeInterface(interfaceMethod, count);
        if(excp != NULL) goto exception_handler;
        code = this->code;
        { R_LOAD(); R_NEXT(); }
    
    }
    op_invokedynamic: {
        R_SAVE();
        // TODO
        // { R_LOAD(); R_NEXT(); }
        JClass *excpCls = flint->findClass(this, "java/lang/UnsupportedOperationException");
        FExec::throwNew(excpCls, "Invokedynamic instructions are not supported");
        goto exception_handler;
    }
    op_new: {
        R_SAVE();
        JClass *cls = method->loader->getConstClass(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(cls == NULL) goto exception_handler;
        ClassLoader *newLoader = cls->getClassLoader();
        if(newLoader->getStaticInitStatus() != INITIALIZED && !ensureInitialized(newLoader)) {
            if(excp != NULL) goto exception_handler;
            code = this->code;
            { R_LOAD(); R_NEXT(); }
        }
        if(newLoader->getAccessFlag() & (CLASS_ABSTRACT | CLASS_INTERFACE)) {
            FExec::throwNew(flint->findClass(this, "java/lang/InstantiationError"), "%s", newLoader->getName());
            goto exception_handler;
        }
        JObject *obj = flint->newObject(this, cls, Flint::ALLOC_JAVA);
        if(obj == NULL) goto exception_handler;
        stack[++sp] = (int32_t)obj;
        pc += 3;
        { R_LOAD(); R_NEXT(); }
    }
    op_newarray: {
        R_SAVE();
        static constexpr const char *primArrayTypeName[] = {"[Z", "[C", "[F", "[D", "[B", "[S", "[I", "[J"};
        int32_t count = stackPopInt32();
        if(count < 0)
            goto negative_array_size_excp;
        uint8_t atype = code[pc + 1];
        JClass *arrCls = primArrayCls[(atype - 4) & 7];
        if(arrCls == NULL) {
            arrCls = flint->findClass(this, primArrayTypeName[atype - 4]);
            if(arrCls == NULL) goto exception_handler;
            primArrayCls[(atype - 4) & 7] = arrCls;
        }
        JObject *obj = flint->newArray(this, arrCls, count, Flint::ALLOC_JAVA);
        if(obj == NULL) goto exception_handler;
        obj->clearData();
        stack[++sp] = (int32_t)obj;
        pc += 2;
        { R_LOAD(); R_NEXT(); }
    }
    op_anewarray: {
        R_SAVE();
        int32_t count = stackPopInt32();
        if(count < 0)
            goto negative_array_size_excp;
        JClass *cls = method->loader->getConstClass(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(cls == NULL) goto exception_handler;
        ArrEntry *ae = &arrCache[((uint32_t)cls >> 4) & 15];
        if(ae->comp == cls) cls = ae->arr;
        else {
            JClass *comp = cls;
            cls = flint->findClassOfArray(this, cls->getTypeName(), 1);
            if(cls == NULL) goto exception_handler;
            ae->comp = comp; ae->arr = cls;
        }
        JObject *array = flint->newArray(this, cls, count, Flint::ALLOC_JAVA);
        if(array == NULL) goto exception_handler;
        array->clearData();
        stack[++sp] = (int32_t)array;
        pc += 3;
        { R_LOAD(); R_NEXT(); }
    }
    op_arraylength: {
        JObject *obj = (JObject *)tp[0];
        if(obj == NULL) {
            R_SAVE();
            FExec::throwNew(flint->findClass(this, "java/lang/NullPointerException"), "Cannot read the array length from null object");
            goto exception_handler;
        }
        tp[0] = (int32_t)obj->size;
        R_ADV(1);
    }
    op_athrow: {
        R_SAVE();
        excp = (JThrowable *)stackPopObject();
        if(excp == NULL)
            FExec::throwNew(flint->findClass(this, "java/lang/NullPointerException"), "Cannot throw exception by null object");
        goto exception_handler;
    }
    exception_handler: {
        uint32_t tracePc = pc;
        int32_t traceStartSp = startSp;
        MethodInfo *traceMethod = method;
        JObject *obj = excp;
        if(((uint32_t)obj & 0x01) != 0) return; /* Is a fatal error, not a throwable, Cannot be handled */
        captureTrace(obj);
        if(dbg && dbg->exceptionIsEnabled())
            dbg->caughtException(this);
        while(1) {
            uint16_t exceptionLength = traceMethod->getExceptionLength();
            for(uint16_t i = 0; i < exceptionLength; i++) {
                ExceptionTable *exception = traceMethod->getException(i);
                if(exception->startPc <= tracePc && tracePc < exception->endPc) {
                    bool isMatch = false;
                    if(exception->catchType == 0)
                        isMatch = true;
                    else {
                        /* A handler whose class does not exist on this platform (an optional API)
                         * cannot match: keep the original exception instead of replacing it. */
                        JClass *catchType = traceMethod->loader->getConstClass(this, exception->catchType);
                        isMatch = (catchType != NULL) && flint->isInstanceof(this, obj, catchType);
                        if(excp != obj) { if(((uint32_t)excp & 0x01) != 0) return; excp = (JThrowable *)obj; }
                    }
                    if(isMatch) {
                        unwindTo(traceStartSp);
                        code = this->code;
                        sp = startSp + traceMethod->getMaxLocals();
                        pc = exception->handlerPc;
                        stackPushObject(obj);
                        peakSp = sp;
                        excp = NULL;
                        dropRefs();
                        { R_LOAD(); R_NEXT(); }
                    }
                }
            }
            if(traceStartSp < 4) {
                if(dbg && !dbg->exceptionIsEnabled())
                    dbg->caughtException(this);
                return;
            }
            if((traceMethod->accessFlag & METHOD_CLINIT) && stack[traceStartSp - 2] != -1) {
                /* An exception leaves <clinit>: the class is unusable from now on and the exception
                 * is wrapped, then rethrown at the instruction that triggered the initialization. */
                unwindTo(traceStartSp);
                traceMethod->loader->staticInitFailed();
                restoreContext();
                code = this->code;
                JClass *errorCls = flint->findClass(this, "java/lang/Error");
                if(errorCls != NULL && !flint->isInstanceof(this, obj, errorCls)) {
                    excp = NULL;
                    FExec::throwNew(flint->findClass(this, "java/lang/ExceptionInInitializerError"));
                    if(excp != NULL && ((uint32_t)excp & 0x01) == 0) excp->setCause((JThrowable *)obj);
                }
                goto exception_handler;
            }
            traceMethod = (MethodInfo *)stack[traceStartSp - 3];
            tracePc = stack[traceStartSp - 2];
            traceStartSp = stack[traceStartSp];
            if(tracePc == 0xFFFFFFFF) return;
        }
    }
    op_checkcast: {
        {
            JObject *o = (JObject *)tp[0];
            if(o == NULL) R_ADV(3);
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx) && o->type != NULL) {
                JClass *t = (JClass *)method->loader->constValue(idx);
                if(o->type == t) R_ADV(3);
                if(tcache != NULL) {
                    const TCEntry *e = &tcache[(((uint32_t)o->type >> 3) ^ ((uint32_t)t >> 5)) & (TC_SIZE - 1)];
                    if(e->from == o->type && e->to == t && e->result) R_ADV(3);
                }
            }
        }
        R_SAVE();
        JObject *obj = (JObject *)stack[sp];
        if(obj != 0) {
            JClass *catchType = method->loader->getConstClass(this, ARRAY_TO_INT16(&code[pc + 1]));
            if(catchType == NULL) goto exception_handler;   /* class could not be loaded */
            bool isIns = isInstanceCached(obj, catchType);
            if(isIns == false) {
                if(excp == NULL) {
                    JClass *excpCls = flint->findClass(this, "java/lang/ClassCastException");
                    FExec::throwNew(excpCls, "Class %s cannot be cast to class %s", obj->getTypeName(), catchType->getTypeName());
                }
                goto exception_handler;
            }
        }
        pc += 3;
        { R_LOAD(); R_NEXT(); }
    }
    op_instanceof: {
        {
            JObject *o = (JObject *)tp[0];
            if(o == NULL) { tp[0] = 0; R_ADV(3); }
            uint16_t idx = (uint16_t)((ip[1] << 8) | ip[2]);
            if(method->loader->isConstResolved(idx) && o->type != NULL) {
                JClass *t = (JClass *)method->loader->constValue(idx);
                if(o->type == t) { tp[0] = 1; R_ADV(3); }
                if(tcache != NULL) {
                    const TCEntry *e = &tcache[(((uint32_t)o->type >> 3) ^ ((uint32_t)t >> 5)) & (TC_SIZE - 1)];
                    if(e->from == o->type && e->to == t) { tp[0] = (int32_t)e->result; R_ADV(3); }
                }
            }
        }
        R_SAVE();
        JObject *obj = stackPopObject();
        if(obj == NULL) {                       /* JVMS: null instanceof T == 0 (was a NULL deref) */
            stackPushInt32(0);
            pc += 3;
            { R_LOAD(); R_NEXT(); }
        }
        JClass *type = method->loader->getConstClass(this, ARRAY_TO_INT16(&code[pc + 1]));
        if(type == NULL) goto exception_handler;   /* class could not be loaded */
        bool isIns = isInstanceCached(obj, type);
        if(isIns == true)
            stackPushInt32(1);
        else {
            if(excp != NULL) goto exception_handler;
            stackPushInt32(0);
        }
        pc += 3;
        { R_LOAD(); R_NEXT(); }
    }
    op_monitorenter: {
        {
            JObject *o = (JObject *)tp[0];
            if(o != NULL) {
                uint32_t me = (uint32_t)this;
                if(o->ownId == me && o->monitorCount != 0xFFFF) { o->monitorCount++; tp--; R_ADV(1); }
                uint32_t expected = 0;
                if(__atomic_compare_exchange_n(&o->ownId, &expected, me, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                    o->monitorCount = 1; tp--; R_ADV(1);
                }
            }
        }
        R_SAVE();
        JObject *obj = (JObject *)GET_STACK_VALUE(sp);
        if(obj == NULL) {
            FExec::throwNew(flint->findClass(this, "java/lang/NullPointerException"), "Cannot enter synchronized block by null object");
            goto exception_handler;
        }
        if(lockObject(obj) == false) {
            if(excp != NULL) goto exception_handler;
            FlintAPI::Thread::yield();
            { R_LOAD(); R_NEXT(); }
        }
        stackPopObject();
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_monitorexit: {
        {
            JObject *o = (JObject *)tp[0];
            if(o != NULL && o->ownId == (uint32_t)this && o->monitorCount != 0) {
                if(--o->monitorCount == 0) __atomic_store_n(&o->ownId, 0, __ATOMIC_RELEASE);
                tp--;
                R_ADV(1);
            }
        }
        R_SAVE();
        JObject *obj = stackPopObject();
        if(obj != NULL) unlockObject(obj);
        pc++;
        { R_LOAD(); R_NEXT(); }
    }
    op_wide: {
        R_SAVE();
        switch((FlintOpCode)code[pc + 1]) {
            case OP_IINC: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                locals[index] += ARRAY_TO_INT16(&code[pc + 4]);
                pc += 6;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_ALOAD: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                stackPushObject((JObject *)locals[index]);
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_FLOAD:
            case OP_ILOAD: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                stackPushInt32(locals[index]);
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_LLOAD:
            case OP_DLOAD: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                stackPushInt64(*(int64_t *)&locals[index]);
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_ASTORE: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                locals[index] = stackPopInt32();
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_FSTORE:
            case OP_ISTORE: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                locals[index] = stackPopInt32();
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_LSTORE:
            case OP_DSTORE: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                *(uint64_t *)&locals[index] = stackPopInt64();
                pc += 4;
                { R_LOAD(); R_NEXT(); }
            }
            case OP_RET: {
                uint16_t index = ARRAY_TO_INT16(&code[pc + 2]);
                pc = locals[index];
                { R_LOAD(); R_NEXT(); }
            }
            default:
                { R_LOAD(); goto op_unknow; }
        }
    }
    op_multianewarray: {
        R_SAVE();
        JClass *cls = method->loader->getConstClass(this, ARRAY_TO_INT16(&code[pc + 1]));
        uint8_t dimensions = code[pc + 3];
        if(cls == NULL) goto exception_handler;
        for(int32_t i = 0; i < dimensions; i++) {
            if(stack[sp - dimensions + 1 + i] < 0)
                goto negative_array_size_excp;
        }
        JObject *array = flint->newMultiArray(this, cls, &stack[sp - dimensions + 1], dimensions);
        if(array == NULL) goto exception_handler;
        sp -= dimensions;
        stackPushObject(array);
        dropRefs();
        pc += 4;
        { R_LOAD(); R_NEXT(); }
    }
    op_breakpoint: {
        R_SAVE();
        if(!dbg) {
            pc++;
            { R_LOAD(); R_NEXT(); }
        }
        dbg->hitBreakpoint(this);
        if(FExec::hasTerminateRequest()) {
            // TODO - ERROR
            return;
        }
        uint8_t op = code[pc];
        if(op == OP_BREAKPOINT) { /* Check opcode again, maybe breakpoint was deleted by user */
            op = dbg->getSavedOpcode(pc, method);
            if(op == OP_UNKNOW)
                op = code[pc];
            else if(op == OP_BREAKPOINT) {
                pc++;
                goto *opcodes[op];
            }
        }
        goto *opcodeLabels[op];
    }
    op_breakpoint_dummy: {
        R_SAVE();
        uint8_t op = code[pc];
        if(op == OP_BREAKPOINT_DUMMY) {
            ((uint8_t *)code)[pc] = OP_BREAKPOINT;
            op = dbg->getSavedOpcode(pc, method);
        }
        goto *opcodeLabels[op];
    }
    op_unknow: {
        R_SAVE();
        FExec::throwNew(flint->findClass(this, "java/lang/ClassFormatError"), "Invalid opcode %u", code[pc]);
        return;
    }
    divided_by_zero_excp: {
        FExec::throwNew(flint->findClass(this, "java/lang/ArithmeticException"), "Divided by zero");
        goto exception_handler;
    }
    negative_array_size_excp: {
        FExec::throwNew(flint->findClass(this, "java/lang/NegativeArraySizeException"), "Size of the array is a negative number");
        goto exception_handler;
    }
    load_null_array_excp: {
        FExec::throwNew(flint->findClass(this, "java/lang/NullPointerException"), "Cannot load from null array object");
        goto exception_handler;
    }
    store_null_array_excp: {
        FExec::throwNew(flint->findClass(this, "java/lang/NullPointerException"), "Cannot store to null array object");
        goto exception_handler;
    }
    op_exit:
        R_SAVE();
        return;
    op_swap: {
        int32_t t = tp[0]; tp[0] = tp[-1]; tp[-1] = t;
        R_ADV(1);
    }
#undef R_SAVE
#undef R_LOAD
#undef R_NEXT
#undef R_ADV
#undef R_BRANCH
#undef R_RD64
#undef R_WR64
#undef R_F32
#undef R_I32
#undef R_AIOOBE
#undef R_FAST_CALL
#undef R_JIT_CALL
#undef R_JIT_RETURN
#undef R_PUSH_FRAME
#undef R_FAST_RETURN
#undef R_TRY_SYNC_CALL
}

/* The marker is not decoration: it makes the variable initialized data. When a program has nothing but
 * zero-initialized thread-local variables, ESP-IDF's linker script places them where FreeRTOS copies
 * unrelated bytes to, and every task that is not a Java thread would start with garbage here. */
static thread_local struct { FExec *exec; uint32_t marker; } currentThread = { NULL, 0x464C494E };

FExec *FExec::current(void) {
    return currentThread.exec;
}

void FExec::setCurrent(FExec *exec) {
    currentThread.exec = exec;
}

void FExec::enterSafe(void) {
    if(safeDepth++ == 0) __atomic_store_n(&gcState, GC_SAFE, __ATOMIC_RELEASE);
}

void FExec::leaveSafe(void) {
    if(--safeDepth != 0) return;
    while(1) {
        /* Dekker: publish RUNNING, then look for a request; the collector publishes the request,
         * then looks at the state. One of the two always sees the other. */
        __atomic_store_n(&gcState, GC_RUNNING, __ATOMIC_SEQ_CST);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if(!flint->gcIsRequested()) return;
        __atomic_store_n(&gcState, GC_SAFE, __ATOMIC_SEQ_CST);
        while(flint->gcIsRequested()) FlintAPI::Thread::pause();
    }
}

void FExec::gcStopRequest(void) {
    uint32_t expected = (uint32_t)opcodeLabelsRun;
    if(opcodeLabelsRun != NULL && __atomic_compare_exchange_n((uint32_t *)&opcodes, &expected, (uint32_t)opcodeLabelsGc, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
        jitLimit = NULL;
}

void FExec::gcResume(void) {
    uint32_t expected = (uint32_t)opcodeLabelsGc;
    if(opcodeLabelsGc != NULL && opcodes == opcodeLabelsGc) {
        jitLimit = stackEnd;            /* first: if a stop / terminate request comes in between, it clears it again */
        if(!__atomic_compare_exchange_n((uint32_t *)&opcodes, &expected, (uint32_t)opcodeLabelsRun, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
            jitLimit = NULL;
    }
}

SafeRegion::SafeRegion(void) : exec(FExec::current()) {
    if(exec != NULL) exec->enterSafe();
}

SafeRegion::~SafeRegion(void) {
    if(exec != NULL) exec->leaveSafe();
}

void FExec::runTask(FExec *exec) {
    FlintAPI::Thread::wait(0);
    Flint *flint = exec->getFlint();
    setCurrent(exec);
    exec->leaveSafe();
    flint->print("[thread start exec=");
    flint->print((int64_t)(uint32_t)exec);
    flint->print(" ");
    flint->print(exec->method->loader->getName());
    flint->print(".");
    flint->println(exec->method->name);
    if(exec->method->accessFlag & METHOD_SYNCHRONIZED) {
        JObject *monitor;
        while(!exec->lockForCall(exec->method, (JObject *)exec->locals[0], &monitor)) FlintAPI::Thread::yield();
        exec->setFrameMonitor(exec->method, monitor);
    }
    exec->exec(true);
    if(exec->excp != NULL) {
        if(((uint32_t)exec->excp & 0x01) == 0) {
            /* An uncaught exception ends this thread only (JLS 11.3), not the whole VM. */
            flint->print("Exception in thread: ");
            JString *str = exec->excp->getDetailMessage();
            flint->print(exec->excp->getTypeName());
            if(str != NULL) { flint->print(": "); flint->print(str); }
            flint->println();
            exec->printBacktrace();
        }
        else {  /* Not a throwable object: a fatal VM error message */
            const char *msg = (char *)((uint32_t)exec->excp & 0xFFFFFFFC);
            flint->println(msg);
            flint->terminateRequest();
            if(flint->getExitCode() == 0)
                flint->setExitCode(1);
        }
    }
    while(exec->startSp > 3) exec->restoreContext();
    exec->peakSp = -1;
    flint->freeExecution(exec);
    FlintAPI::Thread::terminate(0);
}

bool FExec::run(MethodInfo *method, uint32_t argc, ...) {
    if(!opcodes) {
        initExitPoint(method);
        if(argc > 0) {
            va_list args;
            va_start(args, argc);
            stackPushArgs(argc, args);
        }
        invoke(method, argc);
        FlintAPI::Thread::ThreadHandle handle = FlintAPI::Thread::create((void (*)(void *))runTask, (void *)this);
        if(handle != NULL) {
            getOwnerThread()->setHandle(handle);
            getOwnerThread()->clearInterrupt();
            FlintAPI::Thread::notify(handle, -1);
            return true;
        }
    }
    return false;
}

JClass *FExec::getCallerClass(void) {
    if(startSp < 4) return NULL;
    return ((MethodInfo *)stack[startSp - 3])->loader->getThisClass(this);
}

/* DEBUG: walk the saved frames (stackSaveContext pushes method,pc,lr,startSp; the caller's
 * MethodInfo is at stack[startSp-3] and its startSp at stack[startSp]) and print the chain. */
void FExec::printBacktrace(void) {
    flint->print("  --- Java call stack (exec=");
    flint->print((int64_t)(uint32_t)this);
    flint->print(" this=");
    flint->print((int64_t)(uint32_t)locals[0]);
    flint->println(") ---");
    MethodInfo *m = this->method;
    uint32_t fpc = this->pc;
    int32_t s = this->startSp;
    for(int guard = 0; m != NULL && guard < 64; guard++) {
        flint->print("    at ");
        flint->print(m->loader->getName());
        flint->print(".");
        flint->print(m->name);
        flint->print(" +");
        flint->println((int64_t)(int32_t)fpc);
        if(s < 4) break;
        fpc = stack[s - 2];               /* caller's saved pc (the call site) */
        m = (MethodInfo *)stack[s - 3];   /* caller's method */
        s = stack[s];                     /* caller's startSp */
    }
}

void FExec::throwNew(JClass *cls, const char *msg, ...) {
    va_list args;
    va_start(args, msg);
    vThrowNew(cls, msg, args);
}

void FExec::vThrowNew(JClass *cls, const char *msg, va_list args) {
    if(cls == NULL) return;
    if(((uint32_t)excp & 0x01) != 0) return; /* There was a previous fatal error. */
    JThrowable *obj = (JThrowable *)flint->newObject(NULL, cls);
    if(obj == NULL) {
        alignas(4) static const char err[] = "Cannot create Throwable object";
        excp = (JThrowable *)((uint32_t)err | 0x01);
        return;
    }
    if(msg != NULL) {
        JString *str = flint->newAscii(NULL, msg, args);
        if(str == NULL) {
            alignas(4) static const char err[] = "Cannot create java/lang/String object";
            excp = (JThrowable *)((uint32_t)err | 0x01);
            return;
        }
        obj->setDetailMessage(str);
    }
    obj->setCause(excp != NULL ? excp : obj);
    excp = obj;
}

bool FExec::hasException(void) const {
    return (excp != NULL) ? true : false;
}

void FExec::stopRequest(void) {
    opcodes = opcodeLabelsStop;
    jitLimit = NULL;
}

void FExec::terminateRequest(void) {
    opcodes = opcodeLabelsExit;
    jitLimit = NULL;
    FlintAPI::Thread::notify(getOwnerThread()->getHandle(), -1);
}

jbool FExec::hasTerminateRequest(void) {
    return (opcodes == opcodeLabelsExit);
}

JThread *FExec::getOwnerThread() {
    return ownerThread;
}

JObject *FExec::getCurrentWaiting(void) {
    return currentWaiting;
}

void FExec::setCurrentWaiting(JObject *obj) {
    currentWaiting = obj;
}
