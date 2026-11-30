
#ifndef __FLINT_H
#define __FLINT_H

#include <cstdarg>
#include "flint_std.h"
#include "flint_list.h"
#include "flint_hook.h"
#include "flint_mutex.h"
#include "flint_execution.h"
#include "flint_dictionary.h"
#include "flint_java_object.h"
#include "flint_java_class.h"
#include "flint_java_string.h"
#include "flint_java_throwable.h"
#include "flint_class_loader.h"
#include "flint_utf8_dict_node.h"
#include "flint_java_class_dict_node.h"
#include "flint_java_string_dict_node.h"

class Flint {
private:
    FMutex flintLock;
    FDbg *dbg;
    const char *cwd;
    const char *program;
    const char *mainClass;
    FDict<ClassLoader> loaders;
    FDict<JClassDictNode> classes;
    FDict<Utf8DictNode> utf8s;
    FDict<JStringDictNode> constStr;
    FList<FExec> execs;
    ObjHeap heap;
    ObjHeap::Cache sharedCache;     /* for threads that do not run Java code (VM lock held) */
    struct RefList { JObject **items; uint32_t count, cap; };
    RefList globalRefs;             /* classes and interned strings */
    RefList nativeRefs;             /* created by threads that do not run Java code */
    FList<Hook> shutdownHook;

    JClass *classOfClass;
    JClass *stringClass;        /* java/lang/String and [B, looked up once */
    JClass *byteArrayClass;

    uint32_t gcStress;              /* test mode: collect every N allocations (0 = off) */
    uint32_t gcStressCount;
    uint32_t gcLimit;               /* bytes of small objects that trigger a collection (adapts to the live set) */

    /* collector state (see gc()) */
    volatile uint32_t gcRequested;
    static constexpr uint32_t MARK_STACK = 8192;
    static constexpr uint32_t MAX_WEAK = 128;
    JObject **markStack;
    uint32_t markTop;
    bool markOverflow;
    JObject *weakRefs[MAX_WEAK];
    uint32_t weakCount;

    int32_t exitCode;
    void (*termCb)(Flint *);
private:
    void markPush(JObject *obj);
    void markScan(JObject *obj);
    void markDrain(void);
    void markRoots(void);
    void throwOutOfMemory(FExec *ctx);
    bool addRef(RefList *list, JObject *obj);
    JObject *allocObject(FExec *ctx, uint32_t size, bool scan, uint8_t mode);
    uint8_t *allocSlow(ObjHeap::Cache *cache, uint32_t kind);
public:
    Flint(void);
    void *malloc(FExec *ctx, uint32_t size);
    void *realloc(FExec *ctx, void *p, uint32_t size);
    void free(void *p);

    void lock(void);
    void unlock(void);

    FDbg *getDebugger(void);
    void setDebugger(FDbg *dbg);
public:
    void consoleWrite(uint8_t *utf8, uint32_t length);
    void print(int64_t num);
    void print(const char *ascii);
    void print(JString *str);
    void println(void);
    void println(int64_t num);
    void println(const char *ascii);
    void println(JString *str);

    const char *getCwd(void);
    void setCwd(const char *path);
    const char *getClassPath(uint32_t index);

    bool setProgram(const char *jarPath, uint16_t length = 0xFFFF);
    const char *getProgram(void);
    void setMainClass(const char *clsName);
    void dumpThreads(void);                   /* diagnostics: every Java thread's call stack to the console */
    /* Sampling profiler hook: calls cb with the method each live thread is executing (and
     * whether it is in Object.wait). Takes the VM lock briefly. */
    void sampleThreads(void (*cb)(class MethodInfo *method, bool waiting, void *arg), void *arg);   /* "pkg/Cls"; overrides the jar's Main-Class */

    static char getPathSeparator(void);
    static uint16_t isAbsolutePath(const char *path, uint16_t length);
    int16_t resolvePath(const char *path, uint16_t length, char *buff, uint16_t buffSize);

    const char *getUtf8(FExec *ctx, const char *utf8, uint16_t length = 0xFFFF);
    ClassLoader *findLoader(FExec *ctx, const char *clsName, uint16_t length = 0xFFFF);
    JClass *findClass(FExec *ctx, const char *clsName, uint16_t length = 0xFFFF, bool verify = false);
    JClass *findClassOfArray(FExec *ctx, const char *clsName, uint8_t dimensions);
    JClass *getPrimitiveClass(FExec *ctx, const char *name, uint16_t length = 0xFFFF);
    JClass *getClassOfClass(FExec *ctx);
    JClass *getStringClass(FExec *ctx) {
        if(stringClass == NULL) stringClass = findClass(ctx, "java/lang/String");
        return stringClass;
    }
    JClass *getByteArrayClass(FExec *ctx) {
        if(byteArrayClass == NULL) byteArrayClass = findClass(ctx, "[B");
        return byteArrayClass;
    }
    MethodInfo *findMethod(FExec *ctx, JClass *cls, ConstNameAndType *nameAndType);
    ClassLoader *loadedClass(const char *clsName);      /* NULL if it has not been loaded yet (never loads) */
private:
    MethodInfo *findDefaultMethod(FExec *ctx, ClassLoader *loader, ConstNameAndType *nameAndType, uint32_t depth);
public:
    JString *getConstString(FExec *ctx, const char *utf8);
    JString *getConstString(FExec *ctx, JString *str);

    bool isInstanceof(FExec *ctx, JObject *obj, JClass *type);
    bool isAssignableFrom(FExec *ctx, JClass *fromType, JClass *toType);
    bool extendsOrImplements(FExec *ctx, class ClassLoader *loader, class ClassLoader *target, uint32_t depth);

    FExec *newExecution(FExec *ctx, JThread *owner = NULL);
    void freeExecution(FExec *exec);

    /* ALLOC_NATIVE: the object stays alive until the native method that is running returns to Java code.
     * ALLOC_JAVA: the caller stores it in a Java stack at once. ALLOC_PERMANENT: it is never freed, and
     * the collector never looks inside. (Arrays are not cleared.) */
    enum AllocMode : uint8_t { ALLOC_JAVA, ALLOC_NATIVE, ALLOC_FAST, ALLOC_PERMANENT };
    JObject *newObject(FExec *ctx, JClass *type, AllocMode mode = ALLOC_NATIVE);
    JObject *newArray(FExec *ctx, JClass *type, uint32_t count, AllocMode mode = ALLOC_NATIVE);
    JObject *newMultiArray(FExec *ctx, JClass *type, int32_t *counts, uint8_t depth);
    JString *newString(FExec *ctx, const char *utf8);
    JString *newAscii(FExec *ctx, const char *format, ...);
    JString *newAscii(FExec *ctx, const char *format, va_list args);

    bool isObject(void *p);
    void gc(void);
    void stopWorld(void);           /* (VM lock held) */
    void resumeWorld(void);
    template<typename Func> void forEachExec(Func fn) { execs.forEach(fn); }
    void gcHint(void);              /* System.gc(): collects only if enough was allocated since the last time */
    void setGcStress(uint32_t n) { gcStress = n; gcStressCount = 0; }
    uint32_t heapFreeBytes(void) const { return heap.freeBytes(); }
    bool gcIsRequested(void) const { return gcRequested != 0; }

    bool start(void);

    bool isRunning(void);
    uint32_t threadCount(void);
    void stopRequest(void);
    void terminateRequest(void);
    void terminate(void);
    void freeObject(JObject *obj);
    void clearAllStaticFields(void);
    void freeAllExecution(void);
    void freeAll(void);
    void reset(void);

    void terminatedCallback(void (*cb)(Flint *));

    void setExitCode(int32_t value);
    int32_t getExitCode(void) const;

    Hook *addShutdownHook(FExec *ctx, void *handle, void (*func)(void *));
    bool removeShutdownHook(Hook *hook);

    void wait(FExec *ctx, JObject *obj, int64_t millis);
    void notify(FExec *ctx, JObject *obj);
    void notifyAll(FExec *ctx, JObject *obj);
private:
    void freeAllObject(void);
    void freeAllClassLoader(void);
    void freeAllConstUtf8(void);
private:
    const char *getArrayClassName(FExec *ctx, const char *clsName, uint8_t dimensions);
    JClass *newClass(FExec *ctx, const char *clsName, uint16_t length = 0xFFFF, uint8_t flag = 0x00);
    JClass *newClassOfArray(FExec *ctx, const char *clsName, uint8_t dimensions);
    JClass *newClassOfClass(FExec *ctx);
private:
    Flint(const Flint &) = delete;
    void operator=(const Flint &) = delete;
};

#endif /* __FLINT_H */
