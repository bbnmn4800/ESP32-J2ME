
#ifndef __FLINT_JAVA_CLASS_H
#define __FLINT_JAVA_CLASS_H

#include "flint_java_object.h"
#include "flint_class_loader.h"

class JClass : public JObject {
private:
    static constexpr uint32_t MAX_FIELDS = 12;
    struct InternalData {
        FieldValue fields[MAX_FIELDS];      /* instance fields of java.lang.Class, like in any other object */
        const char *typeName;
        ClassLoader *classLoader;
        uint8_t gcKind;
        uint8_t compSize;
    };
public:
    const char *getTypeName(void) const;
    ClassLoader *getClassLoader(void) const { return ((const InternalData *)data)->classLoader; }

    static char isPrimitive(const char *typeName, uint16_t length = 0xFFFF);

    bool isPrimitive(void) const;
    bool isArray(void) const;

    JClass *getNestHost(class FExec *ctx);

    uint16_t getNestMembersCount(void) const;
    JClass *getNestMember(class FExec *ctx, uint16_t index);

    uint8_t componentSize() const { return ((const InternalData *)data)->compSize; }

    /* What the collector has to trace in an instance of this class. */
    enum GcKind : uint8_t { GC_OBJECT = 0, GC_PRIM_ARRAY = 1, GC_REF_ARRAY = 2 };
    GcKind gcKind(void) const { return (GcKind)((const InternalData *)data)->gcKind; }
private:
    JClass(const char *typeName, ClassLoader *loader);
    JClass(const JClass &) = delete;
    void operator=(const JClass &) = delete;

    static uint32_t size(void);

    friend class Flint;
    friend class FJit;
    friend class JitCompiler;
};

#endif /* __FLINT_JAVA_CLASS_H */
