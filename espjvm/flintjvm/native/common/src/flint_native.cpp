
#include <string.h>
#include "flint_method_info.h"
#include "flint_system_api.h"
#include "flint_class_loader.h"
#include "flint_native.h"
#include "flint_native_math.h"
#include "flint_native_class.h"
#include "flint_native_array.h"
#include "flint_native_float.h"
#include "flint_native_double.h"
#include "flint_native_object.h"
#include "flint_native_string.h"
#include "flint_native_system.h"
#include "flint_native_thread.h"
#include "flint_native_method.h"
#include "flint_native_character.h"
#include "flint_native_reflection.h"
#include "flint_native_constructor.h"
#include "flint_native_file.h"
#include "flint_native_file_descriptor.h"
#include "flint_native_file_input_stream.h"
#include "flint_native_file_output_stream.h"

#if FLINT_API_NET_ENABLED
#include "flint_native_flint_socket_impl.h"
#include "flint_native_flint_inet_address_impl.h"
#include "flint_native_flint_socket_input_stream.h"
#include "flint_native_flint_socket_output_stream.h"
#include "flint_native_flint_datagram_socket_impl.h"
#endif /* FLINT_API_NET_ENABLED */

#if FLINT_API_DRAW_ENABLED
#include "flint_native_rgb565_graphics.h"
#endif /* FLINT_API_DRAW_ENABLED */

/* Board-specific: LCD framebuffer present bridge (JC3248W535EN). */
#include "flint_native_lcd.h"
/* Board-specific: on-screen I2C touch keypad bridge. */
#include "flint_native_touch.h"
/* Native PNG decoder (ROM miniz inflate) for the MIDP image path. */
#include "flint_native_png.h"
/* Sound: MIDI/WAV/tone engine behind javax.microedition.media (espjvm/audio). */
#include "flint_native_audio.h"
/* J2ME player: SD card, game launching, jar entries (espjvm/j2me). */
#include "flint_native_sys.h"
#include "flint_native_pix.h"
/* Mobile 3D Graphics (JSR-184), espjvm/m3g. */
#include "flint_native_m3g.h"

static constexpr NativeClass BASE_NATIVE_CLASS_LIST[] = {
    NATIVE_CLASS("java/lang/Math",                    mathMethods),
    NATIVE_CLASS("java/lang/Class",                   classMethods),
    NATIVE_CLASS("java/lang/reflect/Array",           arrayMethods),
    NATIVE_CLASS("java/lang/Float",                   floatMethods),
    NATIVE_CLASS("java/lang/Double",                  doubleMethods),
    NATIVE_CLASS("java/lang/Object",                  objectMethods),
    NATIVE_CLASS("java/lang/String",                  stringMethods),
    NATIVE_CLASS("java/lang/AbstractStringBuilder",   builderMethods),
    NATIVE_CLASS("java/lang/System",                  systemMethods),
    NATIVE_CLASS("java/lang/Thread",                  threadMethods),
    NATIVE_CLASS("java/lang/Runtime",                 runtimeMethods),
    NATIVE_CLASS("java/lang/ref/Reference",           referenceMethods),
    NATIVE_CLASS("java/lang/Character",               characterMethods),
    NATIVE_CLASS("java/lang/reflect/Method",          methodMethods),
    NATIVE_CLASS("java/lang/reflect/Constructor",     constructorMethods),
    NATIVE_CLASS("java/io/File",                      fileMethods),
    NATIVE_CLASS("java/io/FileDescriptor",            fileDescriptorMethods),
    NATIVE_CLASS("java/io/FileInputStream",           fileInputStreamMethods),
    NATIVE_CLASS("java/io/FileOutputStream",          fileOutputStreamMethods),
    NATIVE_CLASS("jdk/internal/reflect/Reflection",   reflectionMethods),

#if FLINT_API_NET_ENABLED
    NATIVE_CLASS("flint/net/FlintSocketImpl",         flintSocketImplMethods),
    NATIVE_CLASS("flint/net/FlintInetAddressImpl",    flintInetAddressImplMethods),
    NATIVE_CLASS("flint/net/FlintSocketInputStream",  flintSocketInputStreamMethods),
    NATIVE_CLASS("flint/net/FlintSocketOutputStream", flintSocketOutputStreamMethods),
    NATIVE_CLASS("flint/net/FlintDatagramSocketImpl", flintDatagramSocketImplMethods),
#endif /* FLINT_API_NET_ENABLED */

#if FLINT_API_DRAW_ENABLED
    NATIVE_CLASS("flint/drawing/Rgb565Graphics",      rgb565GraphicsMethods),
#endif /* FLINT_API_DRAW_ENABLED */

    NATIVE_CLASS("board/Lcd",                         lcdMethods),
    NATIVE_CLASS("board/Touch",                       touchMethods),
    NATIVE_CLASS("board/Png",                         pngMethods),
    NATIVE_CLASS("board/Audio",                       audioMethods),
    NATIVE_CLASS("board/Sys",                         sysMethods),
    NATIVE_CLASS("java/lang/Throwable",               throwableMethods),
    NATIVE_CLASS("board/Pix",                         pixMethods),
    NATIVE_CLASS("board/M3g",                         m3gMethods),
};

JNMPtr NativeClass::findNativeMethod(MethodInfo *methodInfo) {
    uint32_t classNameHash = methodInfo->loader->getHashKey();
    for(uint32_t i = 0; i < LENGTH(BASE_NATIVE_CLASS_LIST); i++) {
        const NativeClass *nativeCls = &BASE_NATIVE_CLASS_LIST[i];
        if(
            classNameHash == nativeCls->hash &&
            strcmp(nativeCls->className, methodInfo->loader->getName()) == 0
        ) {
            for(uint32_t k = 0; k < nativeCls->methodCount; k++) {
                if(
                    nativeCls->methods[k].hash == methodInfo->hash &&
                    strcmp(nativeCls->methods[k].name, methodInfo->name) == 0 &&
                    strcmp(nativeCls->methods[k].desc, methodInfo->desc) == 0
                ) {
                    return (JNMPtr)nativeCls->methods[k].methodPtr;
                }
            }
            break;
        }
    }
    return FlintAPI::System::findNativeMethod(methodInfo);
}
