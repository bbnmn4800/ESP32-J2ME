
#include <new>
#include <string.h>
#include "flint.h"
#include "flint_java_class.h"
#include "flint_java_object.h"
#include "flint_class_loader.h"
#include "flint_field_info.h"

const char *JObject::getTypeName(void) const {
    if(type == NULL)
        return "java/lang/Class";
    return type->getTypeName();
}

ClassLoader *JObject::layoutOfClass = NULL;

ClassLoader *JObject::layout(void) const {
    return (type != NULL) ? type->getClassLoader() : layoutOfClass;
}

static void throwNoSuchFieldError(FExec *ctx, const char *clsName, const char *name) {
    Flint *flint = ctx->getFlint();
    JClass *excpCls = flint->findClass(ctx, "java/lang/NoSuchFieldError");
    ctx->throwNew(excpCls, "Could not find the field %s.%s", clsName, name);
}

/* Resolve an instance-field reference to the FieldInfo that declares it: start at the class
 * named in the reference and walk up the superclasses (JVMS 5.4.3.2). */
static const FieldInfo *ResolveDeclaredField(FExec *ctx, ConstField *field) {
    Flint *flint = ctx->getFlint();
    ClassLoader *ld = flint->findLoader(ctx, field->className);
    for(int depth = 0; ld != NULL && depth < 64; depth++) {
        uint16_t n = ld->getFieldsCount();
        for(uint16_t i = 0; i < n; i++) {
            FieldInfo *fi = ld->getFieldInfo(i);
            if((fi->accessFlag & FIELD_STATIC) == 0 &&
               fi->hash == field->nameAndType->hash &&
               strcmp(fi->name, field->nameAndType->name) == 0 &&
               strcmp(fi->desc, field->nameAndType->desc) == 0)
                return fi;
        }
        const char *superName = ld->getSuperClassName();
        if(superName == NULL) break;
        ld = flint->findLoader(ctx, superName);
    }
    return NULL;
}

FieldValue *JObject::getField(FExec *ctx, ConstField *field) const {
    if(!field->isResolved()) {
        /* A subclass field that hides a superclass field with the same name and type has its own slot:
         * look for the declaration the reference resolves to, by name only if that fails. */
        const FieldInfo *declared = (ctx != NULL && !ctx->hasException()) ? ResolveDeclaredField(ctx, field) : NULL;
        ClassLoader *ld = layout();
        for(uint16_t i = 0; i < ld->instCount; i++) {
            const FieldInfo *fi = ld->instFields[i];
            if(fi == NULL) continue;
            if(declared != NULL ? (fi == declared)
                                : (fi->hash == field->nameAndType->hash && strcmp(fi->name, field->nameAndType->name) == 0 &&
                                   strcmp(fi->desc, field->nameAndType->desc) == 0)) {
                field->fieldIndex = i | 0x80000000;
                break;
            }
        }
        if(!field->isResolved()) {
            if(ctx != NULL) throwNoSuchFieldError(ctx, field->className, field->nameAndType->name);
            return NULL;
        }
    }
    return getFieldByIndex(field->slot());
}

FieldValue *JObject::getField(FExec *ctx, const char *name) const {
    ClassLoader *ld = layout();
    uint16_t hash = Hash(name);
    for(uint16_t i = 0; i < ld->instCount; i++) {
        const FieldInfo *fi = ld->instFields[i];
        if(fi != NULL && hash == (uint16_t)fi->hash && strcmp(name, fi->name) == 0) return getFieldByIndex(i);
    }
    if(ctx != NULL) throwNoSuchFieldError(ctx, getTypeName(), name);
    return NULL;
}

const FieldInfo *JObject::getFieldInfo(const char *name) const {
    ClassLoader *ld = layout();
    uint16_t hash = Hash(name);
    for(uint16_t i = 0; i < ld->instCount; i++) {
        const FieldInfo *fi = ld->instFields[i];
        if(fi != NULL && hash == (uint16_t)fi->hash && strcmp(name, fi->name) == 0) return fi;
    }
    return NULL;
}

uint32_t JObject::byteSize(void) const {
    if(type != NULL && type->gcKind() != JClass::GC_OBJECT) return size * type->componentSize();
    return layout()->instCount * sizeof(FieldValue);
}

void JObject::clearData(void) {
    memset(data, 0, byteSize());
}

bool JObject::isArray(void) const {
    return (type != NULL && type->isArray());
}

