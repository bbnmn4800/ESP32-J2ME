
#ifndef __FLINT_FIELDS_DATA_H
#define __FLINT_FIELDS_DATA_H

#include "flint_const_pool.h"
#include "flint_field_info.h"

/* One 32-bit field slot (long and double take two). What a slot is for is recorded once per class:
 * ClassLoader::instFields for instances, FieldsData::infos for static fields. */
class FieldValue {
private:
    uint32_t value;
public:
    int32_t getInt32(void) const { return (int32_t)value; }
    class JObject *getObj(void) const { return (class JObject *)value; }
    int64_t getInt64(void) const { return (int64_t)(((uint64_t)this[1].value << 32) | this[0].value); }
    void setInt32(int32_t val) { value = (uint32_t)val; }
    void setObj(class JObject *obj) { value = (uint32_t)obj; }
    void setInt64(int64_t val) { this[0].value = (uint32_t)val; this[1].value = (uint32_t)((uint64_t)val >> 32); }
private:
    FieldValue(void) = delete;
    FieldValue(const FieldValue &) = delete;
    void operator=(const FieldValue &) = delete;

    friend class FieldsData;
    friend class FExec;
    friend class FJit;
    friend class JitCompiler;
};

/* The static fields of one class. */
class FieldsData {
private:
    uint16_t count;
    uint16_t objCount;

    FieldValue *fields;
    const FieldInfo **infos;        /* per slot; NULL for the second half of a long / double */
public:
    FieldsData(void);

    uint16_t hasObjField(void) const { return objCount; }

    FieldValue *getField(ConstField *field) const;
    FieldValue *getField(const char *name) const;
    FieldValue *getFieldByIndex(uint32_t index) const { return &fields[index]; }
    const FieldInfo *getFieldInfo(uint32_t index) const { return infos[index]; }

    bool init(class Flint *flint, class FExec *ctx, class ClassLoader *loader);

    void destroy(class Flint *flint);

    static uint32_t slotsOf(const FieldInfo *fi) { return (fi->desc[0] == 'J' || fi->desc[0] == 'D') ? 2 : 1; }
    static bool isRef(const FieldInfo *fi) { return fi->desc[0] == 'L' || fi->desc[0] == '['; }
private:
    FieldsData(const FieldsData &) = delete;
    void operator=(const FieldsData &) = delete;

    friend class Flint;
    friend class ClassLoader;
    friend class FExec;
    friend class FJit;
    friend class JitCompiler;
};

#endif /* __FLINT_FIELDS_DATA_H */
