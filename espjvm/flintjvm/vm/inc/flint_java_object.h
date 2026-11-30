
#ifndef __FLINT_JAVA_OBJECT_H
#define __FLINT_JAVA_OBJECT_H

#include "flint_std.h"
#include "flint_fields_data.h"

class JObject {
public:
    class JClass * const type;  /* NULL if JClass */
protected:
    const uint32_t size;        /* arrays: number of elements (otherwise unused) */
private:
    uint32_t monitorCount;      /* monitor: nesting depth and owner */
    uint32_t ownId;
protected:
    uint8_t data[];             /* array elements, or the field slots */
public:
    const char *getTypeName(void) const;

    FieldValue *getField(class FExec *ctx, ConstField *field) const;
    FieldValue *getField(class FExec *ctx, const char *name) const;
    FieldValue *getFieldByIndex(uint32_t index) const { return &((FieldValue *)data)[index]; }
    const FieldInfo *getFieldInfo(const char *name) const;

    void clearData(void);
    uint32_t byteSize(void) const;

    bool isArray(void) const;
    class ClassLoader *getClassLoader(void) const { return layout(); }
protected:
    JObject(uint32_t size, class JClass *type) : type(type), size(size), monitorCount(0), ownId(0) { }
    JObject(const JObject &) = delete;
    void operator=(const JObject &) = delete;

    /* The class whose instFields describe this object's slots. */
    class ClassLoader *layout(void) const;
    static class ClassLoader *layoutOfClass;        /* java.lang.Class */

    friend class Flint;
    friend class FExec;
    friend class FDbg;
    friend class FJit;
    friend class JitCompiler;
};

#endif /* __FLINT_JAVA_OBJECT_H */
