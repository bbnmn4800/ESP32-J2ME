#ifndef __FLINT_NATIVE_PNG_H
#define __FLINT_NATIVE_PNG_H

#include "flint_native.h"

/* Native PNG decoder behind board.Png.decode(byte[] data, int off, int len, int[] wh): pixels in the
 * screen format (pix565.h), with a 4-bit alpha plane appended if the image has any transparency.
 * wh = { width, height, format } (2 = no alpha, 3 = alpha). Null on failure. All colour types, bit
 * depths and interlacing. Inflate is the ROM's miniz. */
jobject NativePng_Decode(FNIEnv *env, jobject data, jint off, jint len, jobject wh);

inline constexpr NativeMethod pngMethods[] = {
    NATIVE_METHOD("decode", "([BII[I)[B", NativePng_Decode),
};

#endif /* __FLINT_NATIVE_PNG_H */
