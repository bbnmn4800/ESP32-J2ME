
#include <new>
#include <string.h>
#include "flint.h"
#include "flint_java_class.h"
#include "flint_java_object.h"
#include "flint_class_loader.h"
#include "flint_field_info.h"

JObject::JObject(uint32_t size, JClass *type) :
ListNode(),
size(size), prot(0x02), type(type), monitorCount(0), ownId(0) {

}

const char *JObject::getTypeName(void) const {
    if(type == NULL)
        return "java/lang/Class";
    return type->getTypeName();
}

bool JObject::initFields(Flint *flint, FExec *ctx, ClassLoader *loader) {
    FieldsData *field = (FieldsData *)data;
    new (field)FieldsData();

    return field->init(flint, ctx, loader, false);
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
    FieldValue *ret;
    const FieldInfo *declared = (!field->isResolved() && ctx != NULL && !ctx->hasException())
                                ? ResolveDeclaredField(ctx, field) : NULL;
    if(declared != NULL) ret = ((FieldsData *)data)->getField(field, declared);
    else ret = ((FieldsData *)data)->getField(field);
    if(ret == NULL && ctx != NULL)
        throwNoSuchFieldError(ctx, field->className, field->nameAndType->name);
    return ret;
}

FieldValue *JObject::getField(FExec *ctx, const char *name) const {
    FieldValue *ret = ((FieldsData *)data)->getField(name);
    if(ret == NULL && ctx != NULL)
        throwNoSuchFieldError(ctx, getTypeName(), name);
    return ret;
}

FieldValue *JObject::getFieldByIndex(uint32_t index) const {
    return ((FieldsData *)data)->getFieldByIndex(index);
}

void JObject::clearData(void) {
    memset(data, 0, size);
}

bool JObject::isArray(void) const {
    return (type != NULL && type->isArray());
}

void JObject::clearProtected(void) {
    prot = 0;
}

void JObject::setProtected(void) {
    prot = 1;
}

uint8_t JObject::getProtected(void) const {
    return prot;
}

void JObject::destroy(Flint *flint) {
    if(type == NULL || type->isArray() == false)
        ((FieldsData *)data)->destroy(flint);
}
