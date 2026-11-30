
#include <new>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "flint.h"
#include "flint_utf8.h"
#include "flint_system_api.h"
#include "flint_fields_data.h"
#include "flint_jar.h"
#include "flint_file_reader.h"
#include "flint_vmstats.h"

alignas(4) static const char outOfMemoryErrorTypeName[] = "java/lang/OutOfMemoryError";

static uint32_t getDimensions(const char *typeName) {
    const char *text = typeName;
    while(*text == '[') text++;
    return (uint32_t)(text - typeName);
}

static bool isPrimitiveTypes(const char *typeName) {
    if(typeName[1] == 0) switch(typeName[0]) {
        case 'Z':
        case 'C':
        case 'F':
        case 'D':
        case 'B':
        case 'S':
        case 'I':
        case 'J':
        case 'V': return true;
        default:  return false;
    }
    return false;
}

static int32_t compareArrayClassName(const char *clsName, uint32_t dimensions, const char *arrayClsName) {
    for(uint8_t i = 0; i < dimensions; i++)
        if('[' != arrayClsName[i]) return (uint8_t)'[' - (uint8_t)arrayClsName[i];
    arrayClsName += dimensions;
    bool isObjectType = !isPrimitiveTypes(clsName) && clsName[0] != '[';
    if(isObjectType) {
        if('L' != *arrayClsName) return (uint8_t)'L' - (uint8_t)*arrayClsName;
        arrayClsName++;
    }
    while(*clsName && *arrayClsName) {
        if(*clsName != *arrayClsName) return (uint8_t)*clsName - (uint8_t)*arrayClsName;
        clsName++;
        arrayClsName++;
    }
    if(isObjectType) if(*clsName == 0) return (uint8_t)';' - (uint8_t)*arrayClsName;
    return 0;
}

Flint::Flint(void) : flintLock(), loaders(), classes(), utf8s(), constStr(), execs(), heap(), sharedCache(), globalRefs(), nativeRefs(), shutdownHook() {
    this->dbg = NULL;
    this->cwd = NULL;
    this->program = NULL;
    this->mainClass = NULL;

    this->classOfClass = NULL;
    this->stringClass = NULL;
    this->byteArrayClass = NULL;

    this->gcStress = 0;
    this->gcStressCount = 0;
    this->gcLimit = GC_SMALL_BYTES;
    this->gcRequested = 0;
    this->markStack = NULL;
    this->markTop = 0;
    this->markOverflow = false;
    this->weakCount = 0;

    this->exitCode = 0;
    this->termCb = NULL;
}

void *Flint::malloc(FExec *ctx, uint32_t size) {
    VSH_BEGIN(m);
    void *p = FlintAPI::System::malloc(size);
    VSH_END(VS_MALLOC, m);
    if(p == NULL) {
        gc();
        p = FlintAPI::System::malloc(size);
    }
    if(p == NULL) throwOutOfMemory(ctx);
    return p;
}

void *Flint::realloc(FExec *ctx, void *p, uint32_t size) {
    p = FlintAPI::System::realloc(p, size);
    if(p == NULL) throwOutOfMemory(ctx);
    return p;
}

void Flint::free(void *p) {
    VSH_BEGIN(f);
    FlintAPI::System::free(p);      /* must pair with FlintAPI::System::malloc (pooled allocator) */
    VSH_END(VS_FREE, f);
}

void Flint::throwOutOfMemory(FExec *ctx) {
    if(ctx == NULL) return;
    JClass *excpCls = Flint::findClass(NULL, outOfMemoryErrorTypeName);
    if(excpCls != NULL)
        ctx->throwNew(excpCls);
    else
        ctx->excp = (JThrowable *)((uint32_t)outOfMemoryErrorTypeName | 0x01);
}

void Flint::lock(void) {
    flintLock.lock();
}

void Flint::unlock(void) {
    flintLock.unlock();
}

FDbg *Flint::getDebugger(void) {
    return Flint::dbg;
}

void Flint::setDebugger(FDbg *dbg) {
    Flint::dbg = dbg;
}

void Flint::consoleWrite(uint8_t *utf8, uint32_t length) {
    if(dbg)
        dbg->consoleWrite(utf8, length);
    else
        FlintAPI::System::consoleWrite(utf8, length);
}

void Flint::print(int64_t num) {
    uint8_t buff[22] = {0};
    int8_t index = sizeof(buff) - 1;
    bool isNagative = num < 0;
    do {
        buff[--index] = (num % 10) + '0';
        num /= 10;
    } while(num);
    if(isNagative)
        buff[--index] = '-';
    consoleWrite(&buff[index], sizeof(buff) - index - 1);
}

void Flint::print(const char *ascii) {
    consoleWrite((uint8_t *)ascii, strlen(ascii));
}

void Flint::print(JString *str) {
    char buff[16];
    uint32_t length = str->getLength();
    uint32_t count = 0;
    for(uint32_t i = 0; i < length; i++) {
        uint16_t c = str->getCharAt(i);
        if((count + Utf8EncodeSize(c)) > sizeof(buff)) {
            consoleWrite((uint8_t *)buff, count);
            count = 0;
        }
        count += Utf8EncodeOneChar(c, &buff[count]);
    }
    if(count)
        consoleWrite((uint8_t *)buff, count);
}

void Flint::println(void) {
    consoleWrite((uint8_t *)"\n", 1);
}

void Flint::println(int64_t num) {
    print(num);
    println();
}

void Flint::println(const char *ascii) {
    print(ascii);
    println();
}

void Flint::println(JString *str) {
    print(str);
    println();
}

const char *Flint::getCwd(void) {
    return cwd;
}

void Flint::setCwd(const char *path) {
    cwd = path;
}

const char *Flint::getClassPath(uint32_t index) {
    return FlintAPI::System::getClassPath(index);
}

bool Flint::setProgram(const char *jarPath, uint16_t length) {
    if(jarPath == NULL) return false;
    if(Flint::isRunning()) return false;
    program = Flint::getUtf8(NULL, jarPath, length);
    return program != NULL;
}

const char *Flint::getProgram(void) {
    return program;
}

void Flint::setMainClass(const char *clsName) {
    mainClass = clsName;
}

static void DumpPut(const char *s) { FlintAPI::System::consoleWrite((uint8_t *)s, (uint32_t)strlen(s)); }
static void DumpNum(uint32_t v) {          /* no snprintf: may run on a Java (PSRAM) stack */
    char t[12]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while(v);
    char o[12]; int k = 0;
    while(n) o[k++] = t[--n];
    o[k] = 0;
    DumpPut(o);
}

void Flint::sampleThreads(void (*cb)(MethodInfo *method, bool waiting, void *arg), void *arg) {
    lock();
    for(ListNode *node = execs.root; node != NULL; node = node->next) {
        FExec *ex = (FExec *)node;
        /* count only threads that are actually running or ready (not sleeping / blocked) */
        void *h = (ex->getOwnerThread() != NULL) ? ex->getOwnerThread()->getHandle() : NULL;
        bool blocked = (h != NULL) && !FlintAPI::Thread::isRunnable(h);
        cb(ex->method, blocked || ex->getCurrentWaiting() != NULL, arg);
    }
    unlock();
}

void Flint::dumpThreads(void) {
    /* Best effort: other threads keep running, so frames are read without stopping them. */
    lock();
    DumpPut("[threads] ---- dump ----\n");
    for(ListNode *node = execs.root; node != NULL; node = node->next) {
        FExec *ex = (FExec *)node;
        DumpPut("[threads] thread");
        JObject *w = ex->getCurrentWaiting();
        if(w) { DumpPut(" (in wait() on "); DumpPut(w->getTypeName()); DumpPut(")"); }
        DumpPut("\n");
        for(uint32_t i = 0; i < 14; i++) {
            StackFrame f;
            bool end = false;
            if(!ex->getStackTrace(i, &f, &end) || f.method == NULL) break;
            DumpPut("[threads]    at "); DumpPut(f.method->loader->getName()); DumpPut(".");
            DumpPut(f.method->name); DumpPut(" pc="); DumpNum(f.pc); DumpPut("\n");
            if(end) break;
        }
    }
    DumpPut("[threads] ---- end ----\n");
    unlock();
}

char Flint::getPathSeparator(void) {
#ifdef _WIN32
    return '\\';
#else
    return '/';
#endif
}

uint16_t Flint::isAbsolutePath(const char *path, uint16_t length) {
#ifdef _WIN32
    if(length < 3) return 0;
    if(!(('a' <= path[0] && path[0] <= 'z') || ('A' <= path[0] && path[0] <= 'Z'))) return 0;
    if(path[1] != ':') return 0;
    if(path[2] != getPathSeparator()) return 0;
    return 3;
#else
    /* FatFs drive prefix ("1:/games/x.jar" = SD card): absolute, root length 3 (or 2 for "1:") */
    if((length >= 2) && (path[0] >= '0') && (path[0] <= '9') && (path[1] == ':'))
        return ((length >= 3) && (path[2] == getPathSeparator())) ? 3 : 2;
    return ((length > 0) && (path[0] == getPathSeparator())) ? 1 : 0;
#endif
}

static int16_t append(char *buff, int32_t index, uint16_t buffSize, const char *str, uint16_t len = 0xFFFF) {
    if(index >= buffSize) return -1;
    while(*str && len--) {
        buff[index++] = *str++;
        if(index >= buffSize) return -1;
    }
    buff[index] = 0;
    return index;
}

int16_t Flint::resolvePath(const char *path, uint16_t length, char *buff, uint16_t buffSize) {
    int16_t index = 0;
    if(!isAbsolutePath(path, length)) {
        const char *cwd = Flint::getCwd();
        if(cwd != NULL) {
            if(index = append(buff, index, buffSize, cwd); index == -1) return -1;
            char separatorChar = getPathSeparator();
            if(buff[index - 1] != separatorChar) {
                if(index >= buffSize) return -1;
                buff[index++] = separatorChar;
            }
        }
    }
    return append(buff, index, buffSize, path, length);
}

const char *Flint::getUtf8(FExec *ctx, const char *utf8, uint16_t length) {
    lock();

    Utf8DictNode *utf8Node = utf8s.find(utf8, length);
    if(utf8Node != NULL) { unlock(); return utf8Node->getValue(); }

    uint16_t len = strlen(utf8);
    len = (len < length) ? len : length;
    utf8Node = (Utf8DictNode *)Flint::malloc(ctx, sizeof(Utf8DictNode) + len + 1);
    if(utf8Node == NULL) { unlock(); return NULL; }
    new (utf8Node)Utf8DictNode(utf8, len);
    utf8s.add(utf8Node);

    unlock();
    return utf8Node->getValue();
}

const char *Flint::getArrayClassName(FExec *ctx, const char *clsName, uint8_t dimensions) {
    lock();

    uint32_t hash = 0;
    bool isObjectType = !isPrimitiveTypes(clsName) && clsName[0] != '[';
    Utf8DictNode *utf8Node = NULL;
    do {
        if(utf8s.root == NULL) break;
        for(uint8_t i = 0; i < dimensions; i++) hash = Hash("[", 1, hash);
        if(isObjectType) hash = Hash("L", 1, hash);
        hash = Hash(clsName, 0xFFFF, hash);
        if(isObjectType) hash = Hash(";", 1, hash);
        Utf8DictNode *node = (Utf8DictNode *)utf8s.root;
        while(node) {
            int32_t cmp = hash - node->getHashKey();
            if(cmp == 0) cmp = compareArrayClassName(clsName, dimensions, node->value);
            if(cmp == 0) { utf8Node = node; break; }
            else if(cmp < 0) node = (Utf8DictNode *)node->left;
            else node = (Utf8DictNode *)node->right;
        }
    } while(false);
    if(utf8Node != NULL) { unlock(); return utf8Node->getValue(); }

    uint32_t len = strlen(clsName);
    utf8Node = (Utf8DictNode *)Flint::malloc(ctx, sizeof(Utf8DictNode) + dimensions + len + 1 + (isObjectType ? 2 : 0));
    if(utf8Node == NULL) { unlock(); return NULL; }
    new (utf8Node)Utf8DictNode();
    utf8Node->hash = hash;
    char *txt = utf8Node->value;
    while(dimensions--) *txt++ = '[';
    if(isObjectType) *txt++ = 'L';
    while(*clsName) *txt++ = *clsName++;
    if(isObjectType) *txt++ = ';';
    *txt = 0;
    utf8s.add(utf8Node);

    unlock();
    return utf8Node->getValue();
}

bool Flint::isInstanceof(FExec *ctx, JObject *obj, JClass *type) {
    JClass *objType = (obj->type != NULL) ? obj->type : getClassOfClass(ctx);
    return isAssignableFrom(ctx, objType, type);
}

bool Flint::isAssignableFrom(FExec *ctx, JClass *fromType, JClass *toType) {
    if(fromType == toType) return true;

    const char *typeName1 = fromType->getTypeName();
    const char *typeName2 = toType->getTypeName();
    uint8_t dim1 = getDimensions(typeName1);
    uint8_t dim2 = getDimensions(typeName2);
    const char *compTypeName1 = &typeName1[dim1];
    const char *compTypeName2 = &typeName2[dim2];

    if(compTypeName1[0] == 'L') compTypeName1++;
    if(compTypeName2[0] == 'L') compTypeName2++;

    /* Every class and array is an Object; an array is also Cloneable (and Serializable). An array of
     * primitives is not an Object[]. */
    const char *target2 = compTypeName2;
    uint32_t tlen = 0;
    while(target2[tlen] != 0 && target2[tlen] != ';') tlen++;
    bool isObject2 = (tlen == 16 && strncmp(target2, "java/lang/Object", 16) == 0);
    if(isObject2 && dim2 == 0) return dim1 > 0 || !fromType->isPrimitive();
    if(dim1 > dim2) {
        if(isObject2) return true;
        return (tlen == 19 && strncmp(target2, "java/lang/Cloneable", 19) == 0) ||
               (tlen == 20 && strncmp(target2, "java/io/Serializable", 20) == 0);
    }
    if(dim1 == dim2 && isObject2) return !isPrimitiveTypes(compTypeName1);
    if(dim1 != dim2) return false;
    if(isPrimitiveTypes(compTypeName1) || isPrimitiveTypes(compTypeName2))
        return (compTypeName1[0] == compTypeName2[0]) && (compTypeName1[1] == compTypeName2[1]);

    uint32_t len1 = 0, len2 = 0;
    while(compTypeName1[len1] != 0 && compTypeName1[len1] != ';') len1++;
    while(compTypeName2[len2] != 0 && compTypeName2[len2] != ';') len2++;

    /* Compare classes by identity (their loaders), walking the superclasses AND the whole
     * interface hierarchy. The old name test was a prefix match (strncmp with the target's
     * length): with obfuscated names, "ab" counted as an instance of "a". */
    ClassLoader *target = Flint::findLoader(ctx, compTypeName2, len2);
    if(target == NULL) return false;
    ClassLoader *loader = Flint::findLoader(ctx, compTypeName1, len1);
    return extendsOrImplements(ctx, loader, target, 0);
}

bool Flint::extendsOrImplements(FExec *ctx, ClassLoader *loader, ClassLoader *target, uint32_t depth) {
    if(depth > 32) return false;                         /* malformed / cyclic hierarchy */
    while(loader != NULL) {
        if(loader == target) return true;
        uint16_t ifCount = loader->getInterfacesCount();
        for(uint32_t i = 0; i < ifCount; i++) {
            ClassLoader *il = Flint::findLoader(ctx, loader->getInterface(i));
            if(il != NULL && extendsOrImplements(ctx, il, target, depth + 1)) return true;
        }
        JClass *super = loader->getSuperClass(ctx);
        if(super == NULL) break;
        loader = super->getClassLoader();
    }
    return false;
}

FExec *Flint::newExecution(FExec *ctx, JThread *owner) {
    uint32_t stackSize = DEFAULT_STACK_SIZE;
    if(owner != NULL && owner->getStackSize() >= 64)
        stackSize = owner->getStackSize();

    FExec *newExec = (FExec *)Flint::malloc(ctx, sizeof(FExec) + stackSize);
    if(newExec == NULL) return NULL;

    if(owner == NULL) {
        owner = (JThread *)newObject(ctx, findClass(ctx, "java/lang/Thread"));
        if(owner == NULL) {
            Flint::free(newExec);
            return NULL;
        }
        owner->setPriority(5);
    }
    owner->setHandle(NULL);
    owner->clearInterrupt();
    owner->setStackSize(stackSize);

    new (newExec)FExec(this, owner, stackSize);
    lock();
    execs.add(newExec);
    unlock();
    return newExec;
}

void Flint::freeExecution(FExec *exec) {
    bool isDaemon = exec->getOwnerThread()->isDaemon();
    lock();

    JThread *owner = exec->getOwnerThread();
    owner->setHandle(NULL);
    execs.remove(exec);
    /* Thread.join() waits on the Thread object: wake every joiner (as if by notifyAll) */
    for(ListNode *node = execs.root; node != NULL; node = node->next) {
        if(((FExec *)node)->getCurrentWaiting() == (JObject *)owner && ((FExec *)node)->getOwnerThread()->getHandle() != NULL)
            FlintAPI::Thread::notify(((FExec *)node)->getOwnerThread()->getHandle(), (uint32_t)owner);
    }
    if(exec == FExec::current()) FExec::setCurrent(NULL);       /* from here on this is a plain native thread */
    heap.release(&exec->heapCache);
    if(exec->refs != NULL) Flint::free(exec->refs);
    if(exec->tcache != NULL) Flint::free(exec->tcache);
    Flint::free(exec);

    if(isDaemon == false) {
        bool hasNoneDaemon = false;
        for(ListNode *node = execs.root; node != NULL; node = node->next) {
            if(((FExec *)node)->getOwnerThread()->isDaemon() == false) {
                hasNoneDaemon = true;
                break;
            }
        }
        if(!hasNoneDaemon) terminateRequest();
    }

    unlock();

    if(termCb != NULL && !isRunning()) termCb(this);
}

bool Flint::addRef(RefList *list, JObject *obj) {          /* (VM lock held) */
    if(list->count == list->cap) {
        uint32_t cap = list->cap ? list->cap * 2 : 128;
        JObject **n = (JObject **)FlintAPI::System::malloc(cap * sizeof(JObject *));
        if(n == NULL) return false;
        if(list->count) memcpy(n, list->items, list->count * sizeof(JObject *));
        if(list->items != NULL) FlintAPI::System::free(list->items);
        list->items = n;
        list->cap = cap;
    }
    list->items[list->count++] = obj;
    return true;
}

/* The thread's current run of free cells is used up. */
uint8_t *Flint::allocSlow(ObjHeap::Cache *cache, uint32_t kind) {
    bool single = (gcStress != 0);          /* test mode: every allocation comes here */
    if(single && ++gcStressCount >= gcStress) {
        gcStressCount = 0;
        gc();
    }
    if(!ObjHeap::nextRun(cache, kind, single)) {
        lock();
        if(heap.smallSince >= gcLimit) gc();
        do {
            if(!heap.newPage(cache, kind)) {
                gc();
                if(!heap.newPage(cache, kind)) { unlock(); return NULL; }
            }
        } while(!ObjHeap::nextRun(cache, kind, single));
        unlock();
    }
    ObjHeap::Run *run = &cache->run[kind];
    uint8_t *cell = run->cur;
    run->cur += ObjHeap::cellOf(kind);
    return cell;
}

JObject *Flint::allocObject(FExec *ctx, uint32_t size, bool scan, uint8_t mode) {
    FExec *self = FExec::current();
    uint8_t *cell = NULL;
    if(size <= ObjHeap::MAX_SMALL && self != NULL && mode <= ALLOC_NATIVE) {
        uint32_t kind = ObjHeap::kindOf(size, scan);
        ObjHeap::Run *run = &self->heapCache.run[kind];
        uint8_t *next = run->cur + ObjHeap::cellOf(kind);
        if(run->cur != NULL && next <= run->end) {
            cell = run->cur;
            run->cur = next;
        }
        else cell = allocSlow(&self->heapCache, kind);
    }
    else {
        lock();
        if(mode == ALLOC_PERMANENT) cell = (uint8_t *)heap.newPermanent(size);
        else if(size <= ObjHeap::MAX_SMALL) {
            uint32_t kind = ObjHeap::kindOf(size, scan);
            ObjHeap::Cache *cache = (self != NULL) ? &self->heapCache : &sharedCache;
            ObjHeap::Run *run = &cache->run[kind];
            if(run->cur != NULL && run->cur + ObjHeap::cellOf(kind) <= run->end) {
                cell = run->cur;
                run->cur += ObjHeap::cellOf(kind);
            }
            else cell = allocSlow(cache, kind);
        }
        else {
            if(heap.largeSince + size >= GC_BYTES) gc();
            cell = (uint8_t *)heap.newLarge(size, scan, mode == ALLOC_FAST);
            if(cell == NULL) {
                gc();
                cell = (uint8_t *)heap.newLarge(size, scan, false);
            }
        }
        if(cell != NULL && self == NULL && mode != ALLOC_PERMANENT && !addRef(&nativeRefs, (JObject *)cell)) cell = NULL;
        unlock();
    }
    if(cell == NULL) {
        throwOutOfMemory(ctx);
        return NULL;
    }
    if(self != NULL && (mode == ALLOC_NATIVE || mode == ALLOC_FAST)) self->addRef((JObject *)cell);
    return (JObject *)cell;
}

JObject *Flint::newObject(FExec *ctx, JClass *type, AllocMode mode) {
    if(type == NULL) return NULL;
    VSH_BEGIN(no);
    ClassLoader *ld = type->getClassLoader();
    if(!ld->instReady && !ld->prepareInstanceLayout(ctx)) return NULL;
    uint32_t n = ld->instCount * sizeof(FieldValue);
    JObject *newObj = allocObject(ctx, sizeof(JObject) + n, ld->instScan, mode);
    if(newObj == NULL) return NULL;
    new (newObj)JObject(0, type);
    memset(newObj->data, 0, n);
    VSH_END(VS_NEWOBJ, no);
    return newObj;
}

JObject *Flint::newArray(FExec *ctx, JClass *type, uint32_t count, AllocMode mode) {
    if(type == NULL) return NULL;
    uint8_t compSz = type->componentSize();
    if(compSz == 0) {
        if(ctx != NULL)
            ctx->throwNew(Flint::findClass(ctx, "java/lang/IllegalArgumentException"));
        return NULL;
    }
    VSH_BEGIN(na);
    /* anything bigger cannot exist (and the size must not wrap around) */
    if((uint64_t)compSz * count > 0x0FFFFFFFull) {
        throwOutOfMemory(ctx);
        return NULL;
    }
    JObject *newObj = allocObject(ctx, sizeof(JObject) + compSz * count, type->gcKind() == JClass::GC_REF_ARRAY, mode);
    if(newObj == NULL) return NULL;
    new (newObj)JObject(count, type);
    VSH_END(VS_NEWARR, na);
    return newObj;
}

JObject *Flint::newMultiArray(FExec *ctx, JClass *type, int32_t *counts, uint8_t depth) {
    JObject *array = newArray(ctx, type, *counts);
    if(array == NULL) return NULL;
    array->clearData();
    const char *compTypeName = &type->getTypeName()[1];
    depth--;
    if(compTypeName[0] == '[' && depth > 0) {
        uint32_t length = *counts;
        JObject **objData = ((JObjectArray *)array)->getData();
        JClass *compType = Flint::findClass(ctx, compTypeName);
        if(compType == NULL) { freeObject(array); return NULL; }
        counts++;
        for(uint32_t i = 0; i < length; i++) {
            JObject *tmp = newMultiArray(ctx, compType, counts, depth);
            if(tmp == NULL) {
                while(i-- > 0) freeObject(objData[i]);
                freeObject(array);
                return NULL;
            }
            objData[i] = tmp;
        }
    }
    return array;
}

JString *Flint::newString(FExec *ctx, const char *utf8) {
    JString *str = (JString *)newObject(ctx, getStringClass(ctx));
    if(str == NULL) return NULL;
    str->setUtf8(this, ctx, utf8);
    return str;
}

JString *Flint::newAscii(FExec *ctx, const char *format, ...) {
    va_list args;
    va_start(args, format);
    return newAscii(ctx, format, args);
}

JString *Flint::newAscii(FExec *ctx, const char *format, va_list args) {
    JString *str = (JString *)newObject(ctx, getStringClass(ctx));
    if(str == NULL) return NULL;
    str->setAscii(this, ctx, format, args);
    return str;
}

static bool verifyComponentType(Flint *flint, FExec *ctx, const char *clsName, uint16_t length) {
    uint16_t start = 0;
    while(start < length && clsName[start] == '[') start++;
    uint16_t end = start;
    while(end < length && clsName[end]) end++;
    int32_t len = end - start;
    bool isVaild = true;
    if(clsName[start] == 'L') {
        start++;
        if(clsName[end - 1] == ';') end--;
        else isVaild = false;
        if(isVaild == true) {
            len = end - start;
            if(len <= 0) isVaild = false;
            /* findLoader checked ClassNotFoundException can return immediately if error */
            else if(flint->findLoader(ctx, &clsName[start], len) == NULL) return false;
        }
    }
    else if(len == 1) {
        switch(clsName[start]) {
            case 'Z':
            case 'C':
            case 'F':
            case 'D':
            case 'B':
            case 'S':
            case 'I':
            case 'J':
            case 'V':
                break;
            default:
                isVaild = false;
        }
    }
    else isVaild = false;
    if(isVaild == false) {
        JClass *excpCls = flint->findClass(ctx, "java/lang/ClassNotFoundException");
        if(ctx != NULL) ctx->throwNew(excpCls, "%.*s", length, clsName);
    }
    return isVaild;
}

JClass *Flint::newClass(FExec *ctx, const char *clsName, uint16_t length, uint8_t flag) {
    ClassLoader *loader = NULL;
    if(!(flag & 0x01)) {        /* Check primitive flag - if not primitive type */
        if(clsName[0] == '[') {
            if(flag & 0x02)     /* Check verify component type name flag */
                if(verifyComponentType(this, ctx, clsName, length) == false) return NULL;
            loader = findLoader(ctx, "java/lang/Object");
        }
        else
            loader = findLoader(ctx, clsName, length);
        if(loader == NULL) return NULL;
    }

    JClass *clsOfCls = getClassOfClass(ctx);
    if(clsOfCls == NULL) return NULL;
    ClassLoader *jClsLoader = clsOfCls->getClassLoader();
    if(jClsLoader == NULL) return NULL;

    JClass *cls = (JClass *)allocObject(ctx, JClass::size(), false, ALLOC_PERMANENT);
    if(cls == NULL) return NULL;
    /* Make sure clsName string is managed */
    clsName = ((flag & 0x01) || clsName[0] == '[') ? getUtf8(ctx, clsName, length) : loader->getName();
    if(clsName == NULL) return NULL;
    new (cls)JClass(clsName, loader);

    addRef(&globalRefs, cls);
    return cls;
}

JClass *Flint::newClassOfArray(FExec *ctx, const char *clsName, uint8_t dimensions) {
    clsName = getArrayClassName(ctx, clsName, dimensions);
    if(clsName == NULL) return NULL;
    return newClass(ctx, clsName);
}

JClass *Flint::newClassOfClass(FExec *ctx) {
    ClassLoader *jClsLoader = findLoader(ctx, "java/lang/Class");
    if(jClsLoader == NULL) return NULL;

    JClass *cls = (JClass *)allocObject(ctx, JClass::size(), false, ALLOC_PERMANENT);
    if(cls == NULL) return NULL;
    new (cls)JClass(jClsLoader->getName(), jClsLoader);

    if(!jClsLoader->prepareInstanceLayout(ctx) || jClsLoader->instCount > JClass::MAX_FIELDS) return NULL;
    JObject::layoutOfClass = jClsLoader;

    addRef(&globalRefs, cls);
    return cls;
}

ClassLoader *Flint::findLoader(FExec *ctx, const char *clsName, uint16_t length) {
    VS_INC(VS_FINDLOADER, 1);
    lock();
    ClassLoader *loader = loaders.find(clsName, length);
    if(loader == NULL) {
        loader = ClassLoader::load(this, ctx, clsName, length);
        if(loader == NULL) {
            unlock();
            if(ctx != NULL) {
                JClass *excpCls = Flint::findClass(NULL, "java/lang/ClassNotFoundException");
                if(excpCls == NULL) {
                    alignas(4) static const char *errMsg = "Cannot load java/lang/ClassNotFoundException";
                    ctx->excp = (JThrowable *)((uint32_t)errMsg | 0x01);
                }
                else
                    ctx->throwNew(excpCls, "%.*s", length, clsName);
            }
            return NULL;
        }
        loaders.add(loader);
    }
    unlock();
    return loader;
}

ClassLoader *Flint::loadedClass(const char *clsName) {
    lock();
    ClassLoader *loader = loaders.find(clsName);
    unlock();
    return loader;
}

JClass *Flint::findClass(FExec *ctx, const char *clsName, uint16_t length, bool verify) {
    VS_INC(VS_FINDCLASS, 1);
    lock();

    JClassDictNode *clsNode = classes.find(clsName, length);
    if(clsNode != NULL) { unlock(); return clsNode->getClass(); }

    JClass *newCls = newClass(ctx, clsName, length, verify ? 0x02 : 0x00);
    if(newCls == NULL) { unlock(); return NULL; }

    clsNode = (JClassDictNode *)Flint::malloc(ctx, sizeof(JClassDictNode));
    if(clsNode == NULL) { unlock(); freeObject(newCls); return NULL; }
    new (clsNode)JClassDictNode(newCls);
    classes.add(clsNode);

    unlock();
    return newCls;
}

JClass *Flint::findClassOfArray(FExec *ctx, const char *clsName, uint8_t dimensions) {
    lock();

    JClassDictNode *clsNode = NULL;
    do {
        if(classes.root == NULL) break;
        uint32_t hash = 0;
        bool isObjectType = !isPrimitiveTypes(clsName) && clsName[0] != '[';
        for(uint8_t i = 0; i < dimensions; i++) hash = Hash("[", 1, hash);
        if(isObjectType) hash = Hash("L", 1, hash);
        hash = Hash(clsName, 0xFFFF, hash);
        if(isObjectType) hash = Hash(";", 1, hash);
        JClassDictNode *node = (JClassDictNode *)classes.root;
        while(node) {
            int32_t cmp = hash - node->getHashKey();
            if(cmp == 0) cmp = compareArrayClassName(clsName, dimensions, node->cls->getTypeName());
            if(cmp == 0) { clsNode = node; break; }
            else if(cmp < 0) node = (JClassDictNode *)node->left;
            else node = (JClassDictNode *)node->right;
        }
    } while(false);
    if(clsNode != NULL) { unlock(); return clsNode->getClass(); }

    JClass *newCls = newClassOfArray(ctx, clsName, dimensions);
    if(newCls == NULL) { unlock(); return NULL; }

    clsNode = (JClassDictNode *)Flint::malloc(ctx, sizeof(JClassDictNode));
    if(clsNode == NULL) { unlock(); freeObject(newCls); return NULL; }
    new (clsNode)JClassDictNode(newCls);
    classes.add(clsNode);

    unlock();
    return newCls;
}

JClass *Flint::getPrimitiveClass(FExec *ctx, const char *name, uint16_t length) {
    if(JClass::isPrimitive(name, length) == 0) {
        JClass *excpCls = Flint::findClass(ctx, "java/lang/IllegalArgumentException");
        if(ctx != NULL) ctx->throwNew(excpCls, "primitive type name is invalid");
    }
    lock();

    JClassDictNode *clsNode = classes.find(name, length);
    if(clsNode != NULL) { unlock(); return clsNode->getClass(); }

    JClass *newCls = newClass(ctx, name, length, 0x01);
    if(newCls == NULL) { unlock(); return NULL; }

    clsNode = (JClassDictNode *)Flint::malloc(ctx, sizeof(JClassDictNode));
    if(clsNode == NULL) { unlock(); freeObject(newCls); return NULL; }
    new (clsNode)JClassDictNode(newCls);
    classes.add(clsNode);

    unlock();
    return newCls;
}

JClass *Flint::getClassOfClass(FExec *ctx) {
    if(classOfClass != NULL) return classOfClass;

    /* Reimplement JClass creation instead of using findClass or newClass to avoid infinite recursion */
    do {
        lock();

        JClassDictNode *clsNode = classes.find("java/lang/Class");
        if(clsNode != NULL) { unlock(); classOfClass = clsNode->getClass(); break; }

        JClass *newCls = newClassOfClass(ctx);
        if(newCls == NULL) { unlock(); break; }

        clsNode = (JClassDictNode *)Flint::malloc(ctx, sizeof(JClassDictNode));
        if(clsNode == NULL) { unlock(); freeObject(newCls); break; }
        new (clsNode)JClassDictNode(newCls);
        classes.add(clsNode);

        unlock();
        classOfClass = newCls;
    } while(false);

    return classOfClass;
}

MethodInfo *Flint::findMethod(FExec *ctx, JClass *cls, ConstNameAndType *nameAndType) {
    if(cls == NULL) return NULL;
    VS_INC(VS_FINDMETHOD, 1);
    ClassLoader *loader = cls->getClassLoader();
    MethodInfo *abstractMethod = NULL;
    while(loader != NULL) {
        MethodInfo *mtInfo = loader->getMethodInfo(ctx, nameAndType);
        if(mtInfo != NULL) {
            if(!(mtInfo->accessFlag & METHOD_ABSTRACT)) return mtInfo;
            abstractMethod = mtInfo;
            break;
        }
        if(ctx != NULL && ctx->excp != NULL) return NULL;
        JClass *super = loader->getSuperClass(ctx);
        if(super == NULL) break;
        loader = super->getClassLoader();
    }
    /* not in the superclasses: a default method of one of the interfaces (class files >= 52) */
    for(loader = cls->getClassLoader(); loader != NULL; ) {
        MethodInfo *mtInfo = findDefaultMethod(ctx, loader, nameAndType, 0);
        if(mtInfo != NULL) return mtInfo;
        if(ctx != NULL && ctx->excp != NULL) return NULL;
        JClass *super = loader->getSuperClass(ctx);
        if(super == NULL) break;
        loader = super->getClassLoader();
    }
    if(abstractMethod != NULL) return abstractMethod;
    if(ctx != NULL && !ctx->hasException())
        ctx->throwNew(Flint::findClass(ctx, "java/lang/NoSuchMethodError"), "%s.%s", cls->getTypeName(), nameAndType->name);
    return NULL;
}

MethodInfo *Flint::findDefaultMethod(FExec *ctx, ClassLoader *loader, ConstNameAndType *nameAndType, uint32_t depth) {
    if(depth > 32) return NULL;
    uint16_t n = loader->getInterfacesCount();
    for(uint16_t i = 0; i < n; i++) {
        ClassLoader *il = findLoader(ctx, loader->getInterface(i));
        if(il == NULL) return NULL;
        MethodInfo *mtInfo = il->getMethodInfo(ctx, nameAndType);
        if(mtInfo != NULL && !(mtInfo->accessFlag & (METHOD_ABSTRACT | METHOD_STATIC))) return mtInfo;
        mtInfo = findDefaultMethod(ctx, il, nameAndType, depth + 1);
        if(mtInfo != NULL) return mtInfo;
    }
    return NULL;
}

JString *Flint::getConstString(FExec *ctx, const char *utf8) {
    lock();

    JStringDictNode *strNode = constStr.find(utf8);
    if(strNode != NULL) { unlock(); return strNode->getString(); }

    JString *newStr = (JString *)newObject(ctx, getStringClass(ctx), ALLOC_PERMANENT);
    if(newStr == NULL || !newStr->setUtf8(this, ctx, utf8, true)) { unlock(); return NULL; }

    strNode = (JStringDictNode *)Flint::malloc(ctx, sizeof(JStringDictNode));
    if(strNode == NULL) { unlock(); return NULL; }
    new (strNode)JStringDictNode(newStr);
    constStr.add(strNode);

    unlock();
    return newStr;
}

JString *Flint::getConstString(FExec *ctx, JString *str) {
    JStringDictNode tmp(str);
    lock();

    JStringDictNode *strNode = constStr.find(&tmp);
    if(strNode != NULL) { unlock(); return strNode->getString(); }

    strNode = (JStringDictNode *)Flint::malloc(ctx, sizeof(JStringDictNode));
    if(strNode == NULL) { unlock(); return NULL; }
    new (strNode)JStringDictNode(str);

    addRef(&globalRefs, str);
    constStr.add(strNode);

    unlock();
    return str;
}

/* ---- Garbage collector: stop-the-world mark & sweep -------------------------------------------
 * Marking uses an explicit stack: recursion overflowed the native stack on long linked lists. When that
 * stack is full, the marked objects are simply scanned again until nothing new turns up. */
void Flint::markPush(JObject *obj) {
    if(!heap.mark(obj)) return;
    if(markTop < MARK_STACK && markStack != NULL) markStack[markTop++] = obj;
    else markOverflow = true;
}

void Flint::markScan(JObject *obj) {
    JClass *type = obj->type;
    JClass::GcKind kind = (type != NULL) ? type->gcKind() : JClass::GC_OBJECT;
    if(kind == JClass::GC_PRIM_ARRAY) return;
    if(kind == JClass::GC_REF_ARRAY) {
        JObject **data = ((JObjectArray *)obj)->getData();
        uint32_t count = ((JObjectArray *)obj)->getLength();
        for(uint32_t i = 0; i < count; i++)
            if(data[i] != NULL) markPush(data[i]);
        return;
    }
    ClassLoader *ld = obj->layout();
    FieldValue *fields = (FieldValue *)obj->data;
    uint16_t n = ld->instObjCount;
    for(uint16_t i = 0; i < n; i++) {
        JObject *tmp = fields[ld->instRefs[i]].getObj();
        if(tmp != NULL) markPush(tmp);
    }
    if(ld->weakRef) {
        JObject *referent = fields[0].getObj();
        if(referent != NULL) {
            if(weakCount < MAX_WEAK) weakRefs[weakCount++] = obj;
            else markPush(referent);                    /* too many: treat it as a strong reference */
        }
    }
}

void Flint::markDrain(void) {
    while(1) {
        while(markTop > 0) markScan(markStack[--markTop]);
        if(!markOverflow) return;
        markOverflow = false;
        weakCount = 0;                  /* (found again) */
        heap.forEachMarked([this](JObject *obj) {
            markScan(obj);
            while(markTop > 0) markScan(markStack[--markTop]);
        });
        markRoots();
    }
}

bool Flint::isObject(void *p) {
    return heap.lookup((uint32_t)p) != NULL;
}

/* Permanent objects are not traced like the others: java.lang.Class objects and interned strings. */
void Flint::markRoots(void) {
    for(uint32_t i = 0; i < globalRefs.count; i++) {
        JObject *obj = globalRefs.items[i];
        if(obj->type == NULL) markScan(obj);
        else markPush(obj);
    }
}

void Flint::gcHint(void) {
    if(heap.smallSince + heap.largeSince >= GC_HINT_BYTES) gc();
}

/* Wait until every other Java thread is blocked or at a safepoint (VM lock held). The request is repeated
 * because a thread may only just be entering the interpreter. */
void Flint::stopWorld(void) {
    FExec *self = FExec::current();
    __atomic_store_n(&gcRequested, 1, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for(uint32_t spin = 0; ; spin++) {
        bool allSafe = true;
        for(ListNode *node = execs.root; node != NULL; node = node->next) {
            FExec *exec = (FExec *)node;
            if(exec == self || __atomic_load_n(&exec->gcState, __ATOMIC_SEQ_CST) == FExec::GC_SAFE) continue;
            exec->gcStopRequest();
            allSafe = false;
        }
        if(allSafe) break;
        if(spin >= 50) FlintAPI::Thread::pause();
    }
}

void Flint::resumeWorld(void) {
    execs.forEach([](FExec *exec) { exec->gcResume(); });
    __atomic_store_n(&gcRequested, 0, __ATOMIC_SEQ_CST);
}

void Flint::gc(void) {
    VS_BEGIN(gc);
    lock();
    if(markStack == NULL) markStack = (JObject **)FlintAPI::System::malloc(MARK_STACK * sizeof(JObject *));
    stopWorld();

    markTop = 0;
    markOverflow = false;
    weakCount = 0;
    heap.stop(&sharedCache);
    execs.forEach([this](FExec *exec) { heap.stop(&exec->heapCache); });

    /* Roots: classes and interned strings, static fields, threads (stack, pending exception). */
    markRoots();
    markDrain();
    loaders.forEach([this](ClassLoader *ld) {
        uint16_t left = ld->hasStaticObjField();
        for(uint16_t i = 0; left > 0; i++) {
            const FieldInfo *fieldInfo = ld->getStaticFieldInfo(i);
            if(fieldInfo != NULL && FieldsData::isRef(fieldInfo)) {
                JObject *obj = ld->getStaticFieldByIndex(i)->getObj();
                left--;
                if(obj != NULL) markPush(obj);
            }
        }
    });
    markDrain();
    execs.forEach([this](FExec *exec) {
        if(exec->ownerThread != NULL) markPush(exec->ownerThread);
        if(exec->excp != NULL && ((uint32_t)exec->excp & 0x01) == 0) markPush(exec->excp);
        if(exec->currentWaiting != NULL) markPush(exec->currentWaiting);
        for(uint32_t i = 0; i < exec->refTop; i++) markPush(exec->refs[i]);
        int32_t startSp = exec->startSp;
        int32_t endSp = (exec->sp > exec->peakSp) ? exec->sp : exec->peakSp;
        /* The interpreter keeps the top-of-stack in a register, so scan the top frame's whole extent
         * (locals + max operand stack). Stale slots above the real top can only keep garbage alive
         * a little longer. The scan is conservative: any word that is the address of an object. */
        if(exec->method != NULL && !(exec->method->accessFlag & (METHOD_NATIVE | METHOD_UNLOADED)) && startSp >= 3) {
            int32_t frameEnd = startSp + (int32_t)exec->method->getMaxLocals() + (int32_t)exec->method->getMaxStack();
            if(frameEnd > endSp) endSp = frameEnd;
        }
        if(endSp >= (int32_t)exec->stackLength) endSp = (int32_t)exec->stackLength - 1;
        while(startSp >= 3) {
            for(int32_t i = startSp; i <= endSp; i++) {
                JObject *obj = heap.lookup((uint32_t)exec->stack[i]);
                if(obj != NULL) markPush(obj);
            }
            endSp = startSp - 4;
            startSp = exec->stack[startSp];
        }
        markDrain();
    });
    /* What other threads created: once Java code can reach it, it needs no special treatment. */
    uint32_t kept = 0;
    for(uint32_t i = 0; i < nativeRefs.count; i++)
        if(!heap.isMarked(nativeRefs.items[i])) nativeRefs.items[kept++] = nativeRefs.items[i];
    nativeRefs.count = kept;
    for(uint32_t i = 0; i < kept; i++) markPush(nativeRefs.items[i]);
    markDrain();

    for(uint32_t i = 0; i < weakCount; i++) {
        FieldValue *referent = weakRefs[i]->getFieldByIndex(0);
        JObject *obj = referent->getObj();
        if(obj != NULL && !heap.isMarked(obj)) referent->setInt32(0);
    }

    heap.sweep(gcStress != 0);
    gcLimit = (heap.liveSmall / 2 > GC_SMALL_BYTES) ? heap.liveSmall / 2 : GC_SMALL_BYTES;

    resumeWorld();
    unlock();
    VS_END(VS_GC, gc);
}

typedef struct {
    const char *mainCls;
} Manifest;

static bool ReadManifest(Flint *flint, const char *jarPath, Manifest *manifest) {
    char buff[FILE_NAME_BUFF_SIZE];
    JarFile *jar = JarFile::get(jarPath);
    if(jar == NULL) return false;
    JarFile::Entry *e = jar->find("META-INF/MANIFEST.MF", 20);
    if(e == NULL || e->method != 0) return true;            /* (a main class may have been set) */
    bool owned;
    const uint8_t *text = jar->data(e, &owned);
    if(text == NULL) return false;
    FileReader zip(NULL, text, e->size);
    while(true) {
        int32_t br = zip.readLine(buff, sizeof(buff));
        if(br < 2) break;
        if(strncmp(buff, "Main-Class:", 11) == 0) {
            uint32_t idx = 11;
            while(buff[idx] == ' ' && idx < sizeof(buff)) idx++;
            for(uint32_t i = idx; buff[i] && (i < sizeof(buff)); i++) {
                if(buff[i] == '.')
                    buff[i] = '/';
            }
            uint32_t len = strnlen(&buff[idx], sizeof(buff) - idx);
            manifest->mainCls = flint->getUtf8(NULL, &buff[idx], len);
        }
    }
    if(owned) FlintAPI::System::free((void *)text);
    return true;
}

bool Flint::start(void) {
    Manifest manifest = {};
    if(program == NULL) return false;
    if(!ReadManifest(this, program, &manifest)) return false;
    if(mainClass != NULL) manifest.mainCls = mainClass;     /* launcher override (J2ME boot) */
    if(manifest.mainCls == NULL) manifest.mainCls = "Main";

    FExec *exec = Flint::newExecution(NULL);
    if(exec == NULL) return false;
    JClass *mainCls = Flint::findClass(NULL, manifest.mainCls);
    if(mainCls == NULL) return false;
    MethodInfo *mt = mainCls->getClassLoader()->getMainMethodInfo(NULL);
    if(mt == NULL) return false;
    return exec->run(mt, 1, NULL);
}

uint32_t Flint::threadCount(void) {
    uint32_t n = 0;
    lock();
    for(ListNode *node = execs.root; node != NULL; node = node->next) n++;
    unlock();
    return n;
}

bool Flint::isRunning(void) {
    return (execs.root != NULL) ? true : false;
}

void Flint::stopRequest(void) {
    lock();
    execs.forEach([](FExec *exec) {
        exec->stopRequest();
    });
    unlock();
}

void Flint::terminateRequest(void) {
    lock();
    execs.forEach([](FExec *exec) {
        exec->terminateRequest();
    });
    unlock();
}

void Flint::terminate(void) {
    do {
        terminateRequest();
        FlintAPI::Thread::sleep(1);
    } while(isRunning());
}

void Flint::freeObject(JObject *obj) {
    (void)obj;                      /* the collector finds out */
}

void Flint::freeAllObject(void) {
    lock();
    shutdownHook.forEach([this](Hook *hook) { hook->invoke(); Flint::free(hook); });
    shutdownHook.clear();
    classes.forEach([this](JClassDictNode *item) { Flint::free(item); });
    classes.clear();
    constStr.forEach([this](JStringDictNode *item) { Flint::free(item); });
    constStr.clear();
    heap.freeAll();
    if(globalRefs.items != NULL) FlintAPI::System::free(globalRefs.items);
    if(nativeRefs.items != NULL) FlintAPI::System::free(nativeRefs.items);
    memset(&globalRefs, 0, sizeof(globalRefs));
    memset(&nativeRefs, 0, sizeof(nativeRefs));
    memset(&sharedCache, 0, sizeof(sharedCache));
    unlock();
}

void Flint::clearAllStaticFields(void) {
    loaders.forEach([](ClassLoader *item) {
        item->monitorOwnId = 0;
        item->clearStaticFields();
    });
}

void Flint::freeAllExecution(void) {
    lock();
    execs.forEach([this](FExec *exec) { execs.remove(exec); Flint::free(exec); });
    execs.clear();
    unlock();
}

void Flint::freeAllClassLoader(void) {
    lock();
    loaders.forEach([this](ClassLoader *item) {
        item->~ClassLoader();
        Flint::free(item);
    });
    loaders.clear();
    classOfClass = NULL;
    stringClass = NULL;
    byteArrayClass = NULL;
    unlock();
}

void Flint::freeAllConstUtf8(void) {
    lock();
    utf8s.forEach([this](Utf8DictNode *item) { Flint::free(item); });
    utf8s.clear();
    unlock();
}

void Flint::freeAll(void) {
    freeAllObject();
    freeAllExecution();
    freeAllClassLoader();
    freeAllConstUtf8();
}

void Flint::reset(void) {
    FlintAPI::System::reset();
}

void Flint::terminatedCallback(void (*cb)(Flint *)) {
    termCb = cb;
}

void Flint::setExitCode(int32_t value) {
    exitCode = value;
}

int32_t Flint::getExitCode(void) const {
    return exitCode;
}

Hook *Flint::addShutdownHook(FExec *ctx, void *handle, void (*func)(void *)) {
    Hook *hook = (Hook *)Flint::malloc(ctx, sizeof(Hook));
    if(hook == NULL) return NULL;
    new (hook)Hook(handle, func);
    lock();
    shutdownHook.add(hook);
    unlock();
    return hook;
}

bool Flint::removeShutdownHook(Hook *hook) {
    lock();
    shutdownHook.remove(hook);
    unlock();
    return false;
}

void Flint::wait(FExec *ctx, JObject *obj, int64_t millis) {
    int64_t startTime = FlintAPI::System::getTimeMillis();
    if(ctx == NULL) return;
    jthread ownerThread = ctx->getOwnerThread();
    uint32_t notifyValue;

    if(obj->monitorCount == 0 || obj->ownId != (uint32_t)ctx) {
        ctx->throwNew(findClass(ctx, "java/lang/IllegalMonitorStateException"), "current thread is not owner");
        return;
    }

    ctx->setCurrentWaiting(obj);
    uint32_t monitorCountOld = obj->monitorCount;
    obj->monitorCount = 0;
    __atomic_store_n(&obj->ownId, 0, __ATOMIC_RELEASE);       /* release (lock-free monitors) */

    if(millis > 0) {
        while((int64_t)(FlintAPI::System::getTimeMillis() - startTime) < millis) {
            int64_t remaining = millis - (FlintAPI::System::getTimeMillis() - startTime);
            if(remaining > 1000) remaining = 1000;
            else if(remaining <= 0) break;          /* wait(0) would block forever (see Thread.sleep0) */
            if(ctx->hasTerminateRequest() || ownerThread->getInterrupt()) break;
            if((FlintAPI::Thread::wait((uint32_t)remaining, &notifyValue) == true) && (notifyValue == (uint32_t)obj)) break;
        }
    }
    else {
        while(true) {
            if(ctx->hasTerminateRequest() || ownerThread->getInterrupt()) break;
            if((FlintAPI::Thread::wait(0, &notifyValue) == true) && (notifyValue == (uint32_t)obj)) break;
        }
    }

    if(!ctx->hasTerminateRequest()) {
        while(!ctx->hasTerminateRequest()) {
            uint32_t expected = 0;                              /* re-acquire with the same CAS */
            if(__atomic_compare_exchange_n(&obj->ownId, &expected, (uint32_t)ctx, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                obj->monitorCount = monitorCountOld;
                break;
            }
            FlintAPI::Thread::yield();
        }
        if(!ctx->hasTerminateRequest() && ownerThread->getInterrupt()) {
            ctx->throwNew(findClass(ctx, "java/lang/InterruptedException"), "wait interrupted");
            ownerThread->clearInterrupt();
        }
    }
    ctx->setCurrentWaiting(NULL);
}

void Flint::notify(FExec *ctx, JObject *obj) {
    if(ctx == NULL) return;
    if(obj->monitorCount == 0 || obj->ownId != (uint32_t)ctx) {
        ctx->throwNew(findClass(ctx, "java/lang/IllegalMonitorStateException"), "current thread is not owner");
        return;
    }

    lock();
    for(ListNode *node = execs.root; node != NULL;) {
        ListNode *nextNode = node->next;
        if(((FExec *)node)->getCurrentWaiting() == obj) {
            FlintAPI::Thread::notify(((FExec *)node)->getOwnerThread()->getHandle(), (uint32_t)obj);
            break;
        }
        node = nextNode;
    }
    unlock();
}

void Flint::notifyAll(FExec *ctx, JObject *obj) {
    if(ctx == NULL) return;
    if(obj->monitorCount == 0 || obj->ownId != (uint32_t)ctx) {
        if(ctx != NULL)
            ctx->throwNew(findClass(ctx, "java/lang/IllegalMonitorStateException"), "current thread is not owner");
        return;
    }

    lock();
    for(ListNode *node = execs.root; node != NULL;) {
        ListNode *nextNode = node->next;
        if(((FExec *)node)->getCurrentWaiting() == obj)
            FlintAPI::Thread::notify(((FExec *)node)->getOwnerThread()->getHandle(), (uint32_t)obj);
        node = nextNode;
    }
    unlock();
}
