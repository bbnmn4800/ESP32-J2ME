#ifndef __FLINT_NATIVE_SYS_H
#define __FLINT_NATIVE_SYS_H

#include "flint_native.h"

/* Native backing for `board.Sys` (midp/src/board/Sys.java): SD card, game launching, jar
 * entries. Registered in flint_native.cpp as NATIVE_CLASS("board/Sys", sysMethods).
 * Implementation: espjvm/j2me/j2me_boot.cpp. */

jstring NativeSys_SdRoot(FNIEnv *env);
jstring NativeSys_GameJar(FNIEnv *env);
jstring NativeSys_BootMessage(FNIEnv *env);
jstring NativeSys_RunArg(FNIEnv *env);
jobject NativeSys_ReadJarEntry(FNIEnv *env, jstring jar, jstring name);
jstring NativeSys_Prepare(FNIEnv *env, jstring jar);
jvoid   NativeSys_Launch(FNIEnv *env, jstring jar);
jvoid   NativeSys_ExitToMenu(FNIEnv *env);
jvoid   NativeSys_DumpThreads(FNIEnv *env);
jint    NativeSys_ProfLevel(FNIEnv *env);
jvoid   NativeSys_Vmstat(FNIEnv *env, jstring label);

/* java.lang.Class.readResource0 — registered in flint_native_class.h's classMethods */
jobject NativeClass_ReadResource0(FNIEnv *env, jstring name);

/* java.lang.Throwable.traceString0(int[]): formats the frames recorded by FExec::captureTrace */
jstring NativeThrowable_TraceString0(FNIEnv *env, jobject trace);

inline constexpr NativeMethod throwableMethods[] = {
    NATIVE_METHOD("traceString0", "([I)Ljava/lang/String;", NativeThrowable_TraceString0),
};

inline constexpr NativeMethod sysMethods[] = {
    NATIVE_METHOD("sdRoot",       "()Ljava/lang/String;",                      NativeSys_SdRoot),
    NATIVE_METHOD("gameJar",      "()Ljava/lang/String;",                      NativeSys_GameJar),
    NATIVE_METHOD("runArg",       "()Ljava/lang/String;",                      NativeSys_RunArg),
    NATIVE_METHOD("bootMessage",  "()Ljava/lang/String;",                      NativeSys_BootMessage),
    NATIVE_METHOD("readJarEntry", "(Ljava/lang/String;Ljava/lang/String;)[B",  NativeSys_ReadJarEntry),
    NATIVE_METHOD("prepare",      "(Ljava/lang/String;)Ljava/lang/String;",    NativeSys_Prepare),
    NATIVE_METHOD("launch",       "(Ljava/lang/String;)V",                     NativeSys_Launch),
    NATIVE_METHOD("exitToMenu",   "()V",                                       NativeSys_ExitToMenu),
    NATIVE_METHOD("dumpThreads",  "()V",                                       NativeSys_DumpThreads),
    NATIVE_METHOD("profLevel",    "()I",                                       NativeSys_ProfLevel),
    NATIVE_METHOD("vmstat",       "(Ljava/lang/String;)V",                     NativeSys_Vmstat),
};

#endif /* __FLINT_NATIVE_SYS_H */
