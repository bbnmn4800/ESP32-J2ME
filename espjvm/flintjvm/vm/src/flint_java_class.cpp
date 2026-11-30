
#include <string.h>
#include "flint_common.h"
#include "flint_execution.h"
#include "flint_java_class.h"


JClass::JClass(const char *typeName, ClassLoader *loader) : JObject(sizeof(FieldValue) * MAX_FIELDS, NULL) {
    memset(data, 0, sizeof(InternalData));
    ((InternalData *)data)->typeName = typeName;
    ((InternalData *)data)->classLoader = loader;
    uint8_t kind = GC_OBJECT, size = 0;
    if(typeName[0] == '[') {
        kind = (typeName[1] == 'L' || typeName[1] == '[') ? GC_REF_ARRAY : GC_PRIM_ARRAY;
        switch(typeName[1]) {
            case 'Z': case 'B': size = 1; break;
            case 'C': case 'S': size = 2; break;
            case 'J': case 'D': size = 8; break;
            default: size = 4; break;
        }
    }
    ((InternalData *)data)->gcKind = kind;
    ((InternalData *)data)->compSize = size;
}


const char *JClass::getTypeName(void) const {
    return ((InternalData *)data)->typeName;
}


char JClass::isPrimitive(const char *typeName, uint16_t length) {
    switch(Hash(typeName, length)) {
        case Hash("int"): return strncmp(typeName, "int", length) == 0 ? 'I' : 0;
        case Hash("void"): return strncmp(typeName, "void", length) == 0 ? 'V' : 0;
        case Hash("byte"): return strncmp(typeName, "byte", length) == 0 ? 'B' : 0;
        case Hash("char"): return strncmp(typeName, "char", length) == 0 ? 'C' : 0;
        case Hash("long"): return strncmp(typeName, "long", length) == 0 ? 'J' : 0;
        case Hash("float"): return strncmp(typeName, "float", length) == 0 ? 'F' : 0;
        case Hash("short"): return strncmp(typeName, "short", length) == 0 ? 'S' : 0;
        case Hash("double"): return strncmp(typeName, "double", length) == 0 ? 'D' : 0;
        case Hash("boolean"): return strncmp(typeName, "boolean", length) == 0 ? 'Z' : 0;
        default: return 0;
    }
}

bool JClass::isPrimitive(void) const {
    return getClassLoader() == NULL;
}

bool JClass::isArray(void) const {
    const char *typeName = getTypeName();
    return typeName[0] == '[';
}

JClass *JClass::getNestHost(FExec *ctx) {
    if(isArray() || isPrimitive()) return this;
    return getClassLoader()->getNestHost(ctx);
}

uint16_t JClass::getNestMembersCount(void) const {
    return getClassLoader()->getNestMembersCount();
}

JClass *JClass::getNestMember(FExec *ctx, uint16_t index) {
    return getClassLoader()->getNestMember(ctx, index);
}


uint32_t JClass::size(void) {
    return sizeof(JClass) + sizeof(InternalData);
}
