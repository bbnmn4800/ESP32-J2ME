#ifndef __FLINT_NATIVE_PIX_H
#define __FLINT_NATIVE_PIX_H

#include "flint_native.h"

/* Native pixel conversions for the MIDP Image/Graphics shim (midp/src/board/Pix.java).
 * Image pixel format (see lcdui.Image): Flint BGR-packed big-endian RGB565, w*h*2 bytes,
 * optionally followed by a 4-bit alpha plane ((w*h+1)/2 bytes, even pixel = low nibble). */

jvoid NativePix_Pack(FNIEnv *env, jobject src, jint off, jint scan, jint w, jint h, jobject dst, jbool alpha);
jvoid NativePix_Unpack(FNIEnv *env, jobject src, jint imgW, jint imgH, jbool alpha,
                       jint x, jint y, jint w, jint h, jobject dst, jint off, jint scan);
jvoid NativePix_Transform(FNIEnv *env, jobject src, jint imgW, jint imgH, jbool alpha,
                          jint sx, jint sy, jint sw, jint sh, jint t, jobject dst);

/* Drawing straight into a target buffer (screen or mutable image, RGB565 BE BGR), with the
 * caller's clip rectangle in device coordinates. */
jvoid NativePix_FillPoly(FNIEnv *env, jobject buf, jint bufW, jint bufH, jint cx, jint cy, jint cw, jint ch,
                         jint tx, jint ty, jobject xs, jint xo, jobject ys, jint yo, jint n, jint c565);
jvoid NativePix_FillTri(FNIEnv *env, jobject buf, jint bufW, jint bufH, jint cx, jint cy, jint cw, jint ch,
                        jint x1, jint y1, jint x2, jint y2, jint x3, jint y3, jint c565);
jvoid NativePix_Blit(FNIEnv *env, jobject dst, jint dstW, jint dstH, jint cx, jint cy, jint cw, jint ch,
                     jobject src, jint srcW, jint srcH, jbool alpha, jint sx, jint sy, jint sw, jint sh,
                     jint dx, jint dy);

inline constexpr NativeMethod pixMethods[] = {
    NATIVE_METHOD("fillPoly",  "([BIIIIIIII[II[IIII)V", NativePix_FillPoly),
    NATIVE_METHOD("fillTri",   "([BIIIIIIIIIIIII)V",    NativePix_FillTri),
    NATIVE_METHOD("blit",      "([BIIIIII[BIIZIIIIII)V", NativePix_Blit),
    NATIVE_METHOD("pack",      "([IIIII[BZ)V",          NativePix_Pack),
    NATIVE_METHOD("unpack",    "([BIIZIIII[III)V",      NativePix_Unpack),
    NATIVE_METHOD("transform", "([BIIZIIIII[B)V",       NativePix_Transform),
};

#endif /* __FLINT_NATIVE_PIX_H */
