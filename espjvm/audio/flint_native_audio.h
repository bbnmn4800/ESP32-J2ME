#ifndef __FLINT_NATIVE_AUDIO_H
#define __FLINT_NATIVE_AUDIO_H

#include "flint_native.h"

/* Native backing for the MIDP `board.Audio` class (midp/src/board/Audio.java), registered in
 * flint_native.cpp as NATIVE_CLASS("board/Audio", audioMethods). Engine: j2me_audio.c. */

jint  NativeAudio_Load(FNIEnv *env, jobject data, jint off, jint len);
jvoid NativeAudio_Start(FNIEnv *env, jint h);
jvoid NativeAudio_Stop(FNIEnv *env, jint h);
jvoid NativeAudio_Close(FNIEnv *env, jint h);
jvoid NativeAudio_SetVolume(FNIEnv *env, jint h, jint level);
jvoid NativeAudio_SetLoops(FNIEnv *env, jint h, jint count);
jlong NativeAudio_GetTime(FNIEnv *env, jint h);
jlong NativeAudio_SetTime(FNIEnv *env, jint h, jlong us);
jlong NativeAudio_Duration(FNIEnv *env, jint h);
jint  NativeAudio_Status(FNIEnv *env, jint h);
jint  NativeAudio_Serial(FNIEnv *env);
jvoid NativeAudio_Tone(FNIEnv *env, jint note, jint durMs, jint volume);

inline constexpr NativeMethod audioMethods[] = {
    NATIVE_METHOD("load",      "([BII)I", NativeAudio_Load),
    NATIVE_METHOD("start",     "(I)V",    NativeAudio_Start),
    NATIVE_METHOD("stop",      "(I)V",    NativeAudio_Stop),
    NATIVE_METHOD("close",     "(I)V",    NativeAudio_Close),
    NATIVE_METHOD("setVolume", "(II)V",   NativeAudio_SetVolume),
    NATIVE_METHOD("setLoops",  "(II)V",   NativeAudio_SetLoops),
    NATIVE_METHOD("getTime",   "(I)J",    NativeAudio_GetTime),
    NATIVE_METHOD("setTime",   "(IJ)J",   NativeAudio_SetTime),
    NATIVE_METHOD("duration",  "(I)J",    NativeAudio_Duration),
    NATIVE_METHOD("status",    "(I)I",    NativeAudio_Status),
    NATIVE_METHOD("serial",    "()I",     NativeAudio_Serial),
    NATIVE_METHOD("tone",      "(III)V",  NativeAudio_Tone),
};

#endif /* __FLINT_NATIVE_AUDIO_H */
