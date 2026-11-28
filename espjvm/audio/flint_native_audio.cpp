#include "flint_native_audio.h"
#include "flint_array_object.h"
#include "flint_system_api.h"
#include "j2me_audio.h"
#include <string.h>

/* consoleWrite is the only visible console channel (ESP_LOGx / esp_rom_printf are silent). */
extern "C" void j2me_audio_log(const char *s) {
    FlintAPI::System::consoleWrite((uint8_t *)s, (uint32_t)strlen(s));
}

jint NativeAudio_Load(FNIEnv *env, jobject data, jint off, jint len) {
    (void)env;
    if(data == NULL) return -1;
    jbyteArray arr = (jbyteArray)data;
    if(off < 0 || len <= 0 || (uint32_t)off + (uint32_t)len > arr->getLength()) return -1;
    return j2me_audio_load((const uint8_t *)arr->getData() + off, len);
}

jvoid NativeAudio_Start(FNIEnv *env, jint h)                 { (void)env; j2me_audio_start(h); }
jvoid NativeAudio_Stop(FNIEnv *env, jint h)                  { (void)env; j2me_audio_stop(h); }
jvoid NativeAudio_Close(FNIEnv *env, jint h)                 { (void)env; j2me_audio_close(h); }
jvoid NativeAudio_SetVolume(FNIEnv *env, jint h, jint level) { (void)env; j2me_audio_set_volume(h, level); }
jvoid NativeAudio_SetLoops(FNIEnv *env, jint h, jint count)  { (void)env; j2me_audio_set_loops(h, count); }
jlong NativeAudio_GetTime(FNIEnv *env, jint h)               { (void)env; return j2me_audio_get_time_us(h); }
jlong NativeAudio_SetTime(FNIEnv *env, jint h, jlong us)     { (void)env; return j2me_audio_set_time_us(h, (int64_t)us); }
jlong NativeAudio_Duration(FNIEnv *env, jint h)              { (void)env; return j2me_audio_duration_us(h); }
jint  NativeAudio_Status(FNIEnv *env, jint h)                { (void)env; return j2me_audio_status(h); }
jint  NativeAudio_Serial(FNIEnv *env)                        { (void)env; return j2me_audio_event_serial(); }
jvoid NativeAudio_Tone(FNIEnv *env, jint note, jint durMs, jint volume) {
    (void)env; j2me_audio_tone(note, durMs, volume);
}
