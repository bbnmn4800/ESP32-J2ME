#ifndef __FLINT_NATIVE_PIX_H
#define __FLINT_NATIVE_PIX_H

#include "flint_native.h"

/* Native drawing for the MIDP Image/Graphics layer (midp/src/board/Pix.java).
 * Image pixel format (see lcdui.Image): Flint BGR-packed big-endian RGB565, w*h*2 bytes,
 * optionally followed by a 4-bit alpha plane ((w*h+1)/2 bytes, even pixel = low nibble). */

jvoid NativePix_Pack(FNIEnv *env, jobject src, jint off, jint scan, jint w, jint h, jobject dst, jbool alpha);
jvoid NativePix_Unpack(FNIEnv *env, jobject src, jint imgW, jint imgH, jbool alpha,
                       jint x, jint y, jint w, jint h, jobject dst, jint off, jint scan);
jvoid NativePix_Transform(FNIEnv *env, jobject src, jint imgW, jint imgH, jbool alpha,
                          jint sx, jint sy, jint sw, jint sh, jint t, jobject dst);

/* Drawing into a target buffer (screen or mutable image); `st` is lcdui.Graphics.st: buffer size, clip
 * in device coordinates, translation, colour. Coordinates are user coordinates. */
jvoid NativePix_FillPoly(FNIEnv *env, jobject buf, jobject st, jobject xs, jint xo, jobject ys, jint yo, jint n);
jvoid NativePix_FillTri(FNIEnv *env, jobject buf, jobject st, jint x1, jint y1, jint x2, jint y2, jint x3, jint y3);
jvoid NativePix_DrawShorts(FNIEnv *env, jobject buf, jobject st, jobject px, jint off, jint scan, jint dx, jint dy, jint w, jint h, jint format, jbool alpha);
jbool NativePix_Overlap(FNIEnv *env, jobject a, jobject b, jobject params);
jobject NativePix_Spans(FNIEnv *env, jobject src, jint w, jint h);
jvoid NativePix_DrawRegion(FNIEnv *env, jobject buf, jobject st, jobject src, jobject spans, jint srcW, jint srcH,
                           jint sx, jint sy, jint sw, jint sh, jint xf, jint dx, jint dy, jint anchor);
jvoid NativePix_DrawRGB(FNIEnv *env, jobject buf, jobject st, jobject rgb, jint off, jint scan, jint dx, jint dy, jint w, jint h, jbool alpha);
jvoid NativePix_FillRect(FNIEnv *env, jobject buf, jobject st, jint x, jint y, jint w, jint h);
jvoid NativePix_DrawRect(FNIEnv *env, jobject buf, jobject st, jint x, jint y, jint w, jint h);
jvoid NativePix_DrawLine(FNIEnv *env, jobject buf, jobject st, jint x1, jint y1, jint x2, jint y2);
jvoid NativePix_FillArc(FNIEnv *env, jobject buf, jobject st, jint x, jint y, jint w, jint h, jint start, jint arc);
jvoid NativePix_DrawArc(FNIEnv *env, jobject buf, jobject st, jint x, jint y, jint w, jint h, jint start, jint arc);
jvoid NativePix_RoundRect(FNIEnv *env, jobject buf, jobject st, jint x, jint y, jint w, jint h, jint aw, jint ah, jbool fill);
jint  NativePix_TextWidth(FNIEnv *env, jobject font, jobject str, jint off, jint len);
jvoid NativePix_DrawText(FNIEnv *env, jobject buf, jobject st, jobject font, jobject str, jint x, jint y);
jobject NativePix_NewScreen(FNIEnv *env, jint bytes);

inline constexpr NativeMethod pixMethods[] = {
    NATIVE_METHOD("drawShorts", "([B[I[SIIIIIIIZ)V",                NativePix_DrawShorts),
    NATIVE_METHOD("overlap",    "([B[B[I)Z",                         NativePix_Overlap),
    NATIVE_METHOD("spans",      "([BII)[I",                         NativePix_Spans),
    NATIVE_METHOD("drawRegion", "([B[I[B[IIIIIIIIIII)V",           NativePix_DrawRegion),
    NATIVE_METHOD("fillRect",   "([B[IIIII)V",                     NativePix_FillRect),
    NATIVE_METHOD("fillTri",    "([B[IIIIIII)V",                   NativePix_FillTri),
    NATIVE_METHOD("fillPoly",   "([B[I[II[III)V",                  NativePix_FillPoly),
    NATIVE_METHOD("drawLine",   "([B[IIIII)V",                     NativePix_DrawLine),
    NATIVE_METHOD("drawRect",   "([B[IIIII)V",                     NativePix_DrawRect),
    NATIVE_METHOD("drawRGB",    "([B[I[IIIIIIIZ)V",                NativePix_DrawRGB),
    NATIVE_METHOD("fillArc",    "([B[IIIIIII)V",                   NativePix_FillArc),
    NATIVE_METHOD("drawArc",    "([B[IIIIIII)V",                   NativePix_DrawArc),
    NATIVE_METHOD("roundRect",  "([B[IIIIIIIZ)V",                  NativePix_RoundRect),
    NATIVE_METHOD("drawText",   "([B[I[BLjava/lang/String;II)V",   NativePix_DrawText),
    NATIVE_METHOD("textWidth",  "([BLjava/lang/String;II)I",       NativePix_TextWidth),
    NATIVE_METHOD("newScreen",  "(I)[B",                           NativePix_NewScreen),
    NATIVE_METHOD("pack",       "([IIIII[BZ)V",                    NativePix_Pack),
    NATIVE_METHOD("unpack",     "([BIIZIIII[III)V",                NativePix_Unpack),
    NATIVE_METHOD("transform",  "([BIIZIIIII[B)V",                 NativePix_Transform),
};

#endif /* __FLINT_NATIVE_PIX_H */
