
#ifndef __FLINT_CLASS_LOADER_H
#define __FLINT_CLASS_LOADER_H

#include "flint_std.h"
#include "flint_dictionary.h"
#include "flint_const_pool.h"
#include "flint_fields_data.h"
#include "flint_field_info.h"
#include "flint_method_info.h"
#include "flint_system_api.h"
#include "flint_java_class.h"
#include "flint_java_string.h"
#include "flint_file_reader.h"

typedef enum : uint16_t {
    CLASS_PUBLIC = 0x0001,
    CLASS_FINAL = 0x0010,
    CLASS_SUPER = 0x0020,
    CLASS_INTERFACE = 0x0200,
    CLASS_ABSTRACT = 0x0400,
    CLASS_SYNTHETIC = 0x1000,
    CLASS_ANNOTATION = 0x2000,
    CLASS_ENUM = 0x4000,
    CLASS_MODULE = 0x8000
} ClassAccessFlag;

typedef enum {
    UNINITIALIZED = 0x00,
    INITIALIZING = 0x01,
    INITIALIZED = 0x02,
    INIT_FAILED = 0x03,         /* <clinit> threw: the class can never be used (JVMS 5.5) */
} StaticInitStatus;

class ClassLoader : public DictNode {
private:
    uint8_t loaderFlags;
    /*
    uint32_t magic;
    uint16_t minorVersion;
    uint16_t majorVersion;
    */
    uint16_t poolCount;
    uint16_t accessFlags;
    uint16_t thisClass;
    uint16_t superClass;
    uint16_t interfacesCount;
    uint16_t fieldsCount;
    uint16_t methodsCount;
    uint16_t nestHost;
    uint16_t nestMembersCount;
    uint16_t majorVersion;

    uint32_t hash;
public:
    uint16_t getMajorVersion(void) const { return majorVersion; }
    uint32_t monitorOwnId;
    uint32_t monitorCount;
    /* Instance-field layout of the whole hierarchy, built once (prepareInstanceLayout): the field in
     * each slot, NULL for the second half of a long / double. */
    const FieldInfo **instFields;
    uint16_t instCount;
    uint16_t instObjCount;
    uint16_t *instRefs;         /* the instObjCount slots that hold object references (collector) */
    uint8_t instScan;           /* instances may hold references (weak ones included) */
    uint8_t weakRef;            /* java.lang.ref.Reference or a subclass: slot 0 is a weak pointer */
    volatile uint8_t instReady;
    bool prepareInstanceLayout(FExec *ctx);
private:
    class Flint * const flint;
    ConstPool *poolTable;
    uint16_t *interfaces;
    FieldInfo *fields;
    MethodInfo *methods;
    uint16_t *nestMembers;
    FieldsData *staticFields;
    const uint8_t *image;       /* the class file: method code is loaded from it on the first call */
    uint32_t imageSize;
    bool imageOwned;
public:
    uint32_t getHashKey(void) const override;
    int32_t compareKey(const char *key, uint16_t length) const override;
    int32_t compareKey(DictNode *other) const override;

    ConstPoolTag getConstPoolTag(uint16_t poolIndex) const;
    int32_t getConstInteger(uint16_t poolIndex) const;
    float getConstFloat(uint16_t poolIndex) const;
    int64_t getConstLong(uint16_t poolIndex) const;
    double getConstDouble(uint16_t poolIndex) const;
    const char *getConstUtf8(uint16_t poolIndex) const;
    const char *getConstClassName(uint16_t poolIndex) const;

    ConstNameAndType *getConstNameAndType(FExec *ctx, uint16_t poolIndex);
    ConstField *getConstField(FExec *ctx, uint16_t poolIndex);
    /* Inline fast paths for the interpreter: a resolved pool entry is returned without a call;
     * unresolved ones (tag bit 0x80) go through the locked slow path. */
    ConstMethod *constMethodFast(FExec *ctx, uint16_t poolIndex) {
        const ConstPool &p = poolTable[poolIndex - 1];
        return (p.tag & 0x80) ? getConstMethod(ctx, poolIndex) : (ConstMethod *)p.value;
    }
    ConstInterfaceMethod *constInterfaceMethodFast(FExec *ctx, uint16_t poolIndex) {
        const ConstPool &p = poolTable[poolIndex - 1];
        return (p.tag & 0x80) ? getConstInterfaceMethod(ctx, poolIndex) : (ConstInterfaceMethod *)p.value;
    }
    ConstField *constFieldFast(FExec *ctx, uint16_t poolIndex) {
        const ConstPool &p = poolTable[poolIndex - 1];
        return (p.tag & 0x80) ? getConstField(ctx, poolIndex) : (ConstField *)p.value;
    }
    bool isConstResolved(uint16_t poolIndex) const { return !(poolTable[poolIndex - 1].tag & 0x80); }
    ConstPoolTag constTag(uint16_t poolIndex) const { return poolTable[poolIndex - 1].tag; }
    uint32_t constValue(uint16_t poolIndex) const { return poolTable[poolIndex - 1].value; }
    /* Already-resolved field reference (quickened instructions only: no checks, no lock). */
    ConstField *quickConstField(uint16_t poolIndex) const { return (ConstField *)poolTable[poolIndex - 1].value; }
    ConstMethod *getConstMethod(FExec *ctx, uint16_t poolIndex);
    ConstInterfaceMethod *getConstInterfaceMethod(FExec *ctx, uint16_t poolIndex);

    JString *getConstString(FExec *ctx, uint16_t poolIndex);
    JClass *getConstClass(FExec *ctx, uint16_t poolIndex);

    ClassAccessFlag getAccessFlag(void) const;

    const char *getName(void) const;
    const char *getSuperClassName(void) const;

    JClass *getThisClass(FExec *ctx);
    JClass *getSuperClass(FExec *ctx);

    uint16_t getInterfacesCount(void) const;
    const char *getInterface(uint16_t interfaceIndex) const;

    uint16_t getFieldsCount(void) const;
    FieldInfo *getFieldInfo(uint16_t fieldIndex) const;

    uint16_t getMethodsCount(void) const;
    MethodInfo *getMethodInfo(FExec *ctx, uint16_t methodIndex);
    MethodInfo *getMethodInfo(FExec *ctx, ConstNameAndType *nameAndType);
    MethodInfo *getMethodInfo(FExec *ctx, const char *name, const char *desc);
    MethodInfo *getMainMethodInfo(FExec *ctx);
    MethodInfo *getStaticCtor(FExec *ctx);

    bool hasStaticField(void) const;
    bool hasStaticCtor(void) const;

    JClass *getNestHost(FExec *ctx);

    uint16_t getNestMembersCount(void) const;
    JClass *getNestMember(FExec *ctx, uint16_t index);

    uint16_t hasStaticObjField(void) const;
    FieldValue *getStaticField(FExec *ctx, ConstField *field) const;
    FieldValue *getStaticField(FExec *ctx, const char *name) const;
    FieldValue *getStaticFieldByIndex(uint32_t index) const;
    const FieldInfo *getStaticFieldInfo(uint32_t index) const { return staticFields->getFieldInfo(index); }

    StaticInitStatus getStaticInitStatus(void) const;
    void staticInitialized(void);
    void staticInitFailed(void);
    /* JVMS 5.4.3.2: the class that really declares a static field (this class, its
     * superinterfaces, then its superclasses), or NULL. */
    ClassLoader *findStaticFieldOwner(FExec *ctx, const ConstNameAndType *nameAndType, uint32_t depth = 0);
    MethodInfo *findDeclaredMethod(const ConstNameAndType *nameAndType) const;   /* no code loading */
    bool initStaticFields(FExec *ctx);
    void clearStaticFields(void);
private:
    ClassLoader(Flint *flint);
    ClassLoader(const ClassLoader &) = delete;
    void operator=(const ClassLoader &) = delete;

    bool load(FileReader *reader);
    CodeAttribute *readAttributeCode(FileReader *reader);
public:
    static ClassLoader *load(Flint *flint, FExec *ctx, const char *clsName, uint16_t length = 0xFFFF);

    ~ClassLoader(void);
};

#endif /* __FLINT_CLASS_LOADER_H */
