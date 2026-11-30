
#include <new>
#include <string.h>
#include "flint.h"
#include "flint_java_object.h"
#include "flint_class_loader.h"
#include "flint_fields_data.h"

FieldsData::FieldsData(void) : count(0), objCount(0), fields(NULL), infos(NULL) {

}

bool FieldsData::init(Flint *flint, FExec *ctx, ClassLoader *loader) {
    uint16_t fieldsCount = loader->getFieldsCount();
    uint32_t n = 0;
    for(uint16_t index = 0; index < fieldsCount; index++) {
        FieldInfo *fieldInfo = loader->getFieldInfo(index);
        if(fieldInfo->accessFlag & FIELD_STATIC) n += slotsOf(fieldInfo);
    }
    count = (uint16_t)n;
    if(n == 0) return true;

    uint8_t *mem = (uint8_t *)flint->malloc(ctx, n * (sizeof(FieldValue) + sizeof(const FieldInfo *)));
    if(mem == NULL) { count = 0; return false; }
    memset(mem, 0, n * (sizeof(FieldValue) + sizeof(const FieldInfo *)));
    fields = (FieldValue *)mem;
    infos = (const FieldInfo **)(mem + n * sizeof(FieldValue));

    uint32_t slot = 0;
    for(uint16_t index = 0; index < fieldsCount; index++) {
        FieldInfo *fieldInfo = loader->getFieldInfo(index);
        if(!(fieldInfo->accessFlag & FIELD_STATIC)) continue;
        infos[slot] = fieldInfo;
        if(isRef(fieldInfo)) objCount++;
        slot += slotsOf(fieldInfo);
    }
    return true;
}

FieldValue *FieldsData::getField(ConstField *field) const {
    if(field->fieldIndex == 0) {
        for(uint16_t i = 0; i < count; i++) {
            const FieldInfo *fieldInfo = infos[i];
            if(
                fieldInfo != NULL &&
                field->nameAndType->hash == fieldInfo->hash &&
                strcmp(field->nameAndType->name, fieldInfo->name) == 0 &&
                strcmp(field->nameAndType->desc, fieldInfo->desc) == 0
            ) {
                field->fieldIndex = i | 0x80000000;
                break;
            }
        }
        if(field->fieldIndex == 0) return NULL;
    }
    return &fields[field->fieldIndex & 0x7FFFFFFF];
}

FieldValue *FieldsData::getField(const char *name) const {
    uint16_t hash = Hash(name);
    for(uint16_t i = 0; i < count; i++) {
        const FieldInfo *fieldInfo = infos[i];
        if(fieldInfo != NULL && hash == (uint16_t)fieldInfo->hash && strcmp(name, fieldInfo->name) == 0)
            return &fields[i];
    }
    return NULL;
}

void FieldsData::destroy(Flint *flint) {
    if(fields) flint->free(fields);
    fields = NULL;
    infos = NULL;
    count = objCount = 0;
}
