#pragma once
#include "flint_native.h"

/* board.M3g: see midp/src/board/M3g.java */
jvoid NativeM3g_Target(FNIEnv *env, jobject color, jint w, jint h, jint cx0, jint cy0, jint cx1, jint cy1, jbool depth);
jvoid NativeM3g_Viewport(FNIEnv *env, jint x, jint y, jint w, jint h, jobject range);
jvoid NativeM3g_Clear(FNIEnv *env, jint x0, jint y0, jint x1, jint y1, jbool color, jint rgb, jbool depth);
jint  NativeM3g_Draw(FNIEnv *env, jobject st, jobject f, jobject o);
jvoid NativeM3g_Rect(FNIEnv *env, jobject st, jobject f, jobject r, jobject o);
jvoid NativeM3g_Finish(FNIEnv *env, jbool last);
jvoid NativeM3g_Mul(FNIEnv *env, jobject dst, jobject a, jobject b);
jbool NativeM3g_Invert(FNIEnv *env, jobject dst, jobject m);
jvoid NativeM3g_Apply(FNIEnv *env, jobject m, jobject v, jint n);
jvoid NativeM3g_Compose(FNIEnv *env, jobject m, jobject trs, jobject generic);
jvoid NativeM3g_Quat(FNIEnv *env, jobject q, jint off, jfloat angle, jfloat x, jfloat y, jfloat z);
jvoid NativeM3g_Axis(FNIEnv *env, jobject q, jint off, jobject out);
jvoid NativeM3g_Slerp(FNIEnv *env, jobject o, jobject a, jint ai, jobject b, jint bi, jfloat t);
jvoid NativeM3g_LogDiff(FNIEnv *env, jobject o, jint oi, jobject a, jint ai, jobject b, jint bi);
jvoid NativeM3g_ExpMul(FNIEnv *env, jobject o, jint oi, jobject a, jint ai, jobject e, jint ei);
jvoid NativeM3g_Projection(FNIEnv *env, jobject m, jbool perspective, jobject p);
jvoid NativeM3g_NormalMatrix(FNIEnv *env, jobject out, jint off, jobject m);
jvoid NativeM3g_Bounds(FNIEnv *env, jobject a, jobject out);
jvoid NativeM3g_Range(FNIEnv *env, jobject idx, jobject minMax);
jobject NativeM3g_Inflate(FNIEnv *env, jobject src, jint off, jint len, jint size);
jvoid NativeM3g_To565(FNIEnv *env, jobject src, jint off, jint kind, jint n, jobject dst, jint dOff);
jvoid NativeM3g_ToARGB(FNIEnv *env, jobject src, jint off, jint kind, jint n, jobject dst, jint dOff);
jvoid NativeM3g_ScreenTo565(FNIEnv *env, jobject src, jobject dst, jint n);
jvoid NativeM3g_RgbToScreen(FNIEnv *env, jobject src, jobject dst, jint n);
jobject NativeM3g_Optimize(FNIEnv *env, jobject px, jobject pal, jobject info, jbool alpha);
jvoid NativeM3g_Morph(FNIEnv *env, jobject base, jobject targets, jobject w, jobject out);
jvoid NativeM3g_MorphColors(FNIEnv *env, jobject base, jobject targets, jobject w, jobject out);
jvoid NativeM3g_Skin(FNIEnv *env, jobject pos, jobject sb, jobject bones, jobject mats, jobject out, jbool normal);
jbool NativeM3g_Pick(FNIEnv *env, jobject pos, jobject idx, jint first, jobject strips, jobject ray, jobject res, jobject tri, jint cull);

inline constexpr NativeMethod m3gMethods[] = {
    NATIVE_METHOD("target",        "([BIIIIIIZ)V",                                 NativeM3g_Target),
    NATIVE_METHOD("viewport",      "(IIII[F)V",                                    NativeM3g_Viewport),
    NATIVE_METHOD("clear",         "(IIIIZIZ)V",                                   NativeM3g_Clear),
    NATIVE_METHOD("draw",          "([I[F[Ljava/lang/Object;)I",                   NativeM3g_Draw),
    NATIVE_METHOD("rect",          "([I[F[F[Ljava/lang/Object;)V",                 NativeM3g_Rect),
    NATIVE_METHOD("finish",        "(Z)V",                                         NativeM3g_Finish),
    NATIVE_METHOD("mul",           "([F[F[F)V",                                    NativeM3g_Mul),
    NATIVE_METHOD("invert",        "([F[F)Z",                                      NativeM3g_Invert),
    NATIVE_METHOD("apply",         "([F[FI)V",                                     NativeM3g_Apply),
    NATIVE_METHOD("compose",       "([F[F[F)V",                                    NativeM3g_Compose),
    NATIVE_METHOD("quat",          "([FIFFFF)V",                                   NativeM3g_Quat),
    NATIVE_METHOD("axis",          "([FI[F)V",                                     NativeM3g_Axis),
    NATIVE_METHOD("slerp",         "([F[FI[FIF)V",                                 NativeM3g_Slerp),
    NATIVE_METHOD("logDiff",       "([FI[FI[FI)V",                                 NativeM3g_LogDiff),
    NATIVE_METHOD("expMul",        "([FI[FI[FI)V",                                 NativeM3g_ExpMul),
    NATIVE_METHOD("projection",    "([FZ[F)V",                                     NativeM3g_Projection),
    NATIVE_METHOD("normalMatrix",  "([FI[F)V",                                     NativeM3g_NormalMatrix),
    NATIVE_METHOD("bounds",        "(Ljava/lang/Object;[F)V",                      NativeM3g_Bounds),
    NATIVE_METHOD("range",         "([S[I)V",                                      NativeM3g_Range),
    NATIVE_METHOD("inflate",       "([BIII)[B",                                    NativeM3g_Inflate),
    NATIVE_METHOD("to565",         "([BIII[SI)V",                                  NativeM3g_To565),
    NATIVE_METHOD("toARGB",        "([BIII[II)V",                                  NativeM3g_ToARGB),
    NATIVE_METHOD("screenTo565",   "([B[SI)V",                                     NativeM3g_ScreenTo565),
    NATIVE_METHOD("rgbToScreen",   "(Ljava/lang/Object;[BI)V",                     NativeM3g_RgbToScreen),
    NATIVE_METHOD("optimize",      "(Ljava/lang/Object;[I[IZ)Ljava/lang/Object;",  NativeM3g_Optimize),
    NATIVE_METHOD("morph",         "(Ljava/lang/Object;[Ljava/lang/Object;[F[F)V", NativeM3g_Morph),
    NATIVE_METHOD("morphColors",   "([B[Ljava/lang/Object;[F[B)V",                 NativeM3g_MorphColors),
    NATIVE_METHOD("skin",          "(Ljava/lang/Object;[F[I[F[FZ)V",               NativeM3g_Skin),
    NATIVE_METHOD("pick",          "(Ljava/lang/Object;[SI[I[F[F[II)Z",            NativeM3g_Pick),
};
