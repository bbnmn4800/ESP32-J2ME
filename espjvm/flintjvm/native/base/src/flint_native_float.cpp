
#include "flint_native_float.h"

jint NativeFloat_FloatToRawIntBits(FNIEnv *env, jfloat value) {
    (void)env;
    return __builtin_bit_cast(jint, (float)value);
}

jfloat NativeFloat_IntBitsToFloat(FNIEnv *env, jint bits) {
    (void)env;
    return __builtin_bit_cast(float, bits);
}
