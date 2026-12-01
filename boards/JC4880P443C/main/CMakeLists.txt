include(${CMAKE_CURRENT_SOURCE_DIR}/../../Common.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../FlintJVM.cmake)

# esp_lcd_touch + esp_lcd_touch_gt911 are MANAGED components (idf_component.yml), auto-required.
# No esp_wifi: the P4 has no radio (Wi-Fi would go through the ESP32-C6 over ESP-Hosted).
set(priv_requires fatfs console esp_adc esp_timer nvs_flash driver esp_lcd esp_driver_i2c esp_driver_gpio esp_driver_i2s esp_driver_sdmmc sdmmc esp_driver_usb_serial_jtag esp_hw_support esp_mm)

if(CONFIG_EXAMPLE_STORAGE_MEDIA_SPIFLASH)
    list(APPEND priv_requires wear_levelling esp_partition)
endif()

idf_component_register(
    SRCS "../../../espjvm/core/src/esp_board_esp32_p4.cpp"
    SRCS "../../../espjvm/core/src/esp_usb_serial_jtag_debugger.cpp"

    SRCS "lcd.c"
    SRCS "touch.c"
    SRCS "flint_native_lcd.cpp"
    SRCS "flint_native_touch.cpp"
    SRCS "../../../espjvm/j2me/flint_native_png.cpp"
    SRCS "audio_hw.c"
    SRCS "../../../espjvm/audio/j2me_audio.c"
    SRCS "../../../espjvm/audio/flint_native_audio.cpp"
    SRCS "sdcard.c"
    SRCS "flash_fast.c"
    SRCS "fast_mem.c"
    SRCS "../../../espjvm/j2me/j2me_jar.cpp"
    SRCS "../../../espjvm/j2me/j2me_boot.cpp"
    SRCS "../../../espjvm/j2me/flint_native_pix.cpp"
    SRCS "../../../espjvm/j2me/pix_pie_p4.S"
    SRCS "../../../espjvm/j2me/j2me_console.cpp"
    SRCS "../../../espjvm/j2me/j2me_cprof.cpp"
    SRCS "../../../espjvm/j2me/j2me_replay.cpp"
    SRCS "../../../espjvm/m3g/m3g_core.cpp"
    SRCS "../../../espjvm/m3g/flint_native_m3g.cpp"

    SRCS ${COMMON_SRCS}
    SRCS ${FLINTJVM_SRCS}

    INCLUDE_DIRS "."
    INCLUDE_DIRS "../../../espjvm/audio"
    INCLUDE_DIRS "../../../espjvm/j2me"
    INCLUDE_DIRS "../../../espjvm/m3g"
    INCLUDE_DIRS ${COMMON_INCS}
    INCLUDE_DIRS ${FLINTJVM_INCS}

    PRIV_REQUIRES "${priv_requires}"
)

add_compile_definitions(JC4880P443C)
# audio_hw.c provides the real audio_hw_init/write (ES8311 + NS4150); without it j2me_audio is silent
add_compile_definitions(J2ME_AUDIO_HW)
# sdcard.c provides board_sd_mount (SDMMC slot 0 + LDO4); without it there is no SD card
add_compile_definitions(J2ME_SD_HW)
add_compile_definitions(MULTI_HEAP_FREERTOS)
# interpreter loop and its label table in internal RAM (~26 KB; the P4 has plenty)
add_compile_definitions(FLINT_EXEC_IRAM)
# JIT compiler for hot methods (RISC-V). Needs executable heap: CONFIG_ESP_SYSTEM_PMP_IDRAM_SPLIT=n
add_compile_definitions(FLINT_JIT)
# FLINT_JIT_SMALL=1 ./build.sh -> a JIT that runs out of memory all the time (to test reclaiming)
if(DEFINED ENV{FLINT_JIT_SMALL})
    add_compile_definitions(FLINT_JIT_SMALL)
endif()
# images and screen buffers hold native RGB565, as the DPI panel takes it (espjvm/j2me/pix565.h)
add_compile_definitions(PIX565_NATIVE)
# sprite loops on the vector unit (espjvm/j2me/pix_pie_p4.S)
add_compile_definitions(PIX_PIE)
# FLINT_OPSTAT=1 ./build.sh -> opcode/pair statistics (!opstat); slows the interpreter, profiling only
if(DEFINED ENV{FLINT_OPSTAT})
    add_compile_definitions(FLINT_OPSTAT)
endif()

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-address)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-volatile)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-uninitialized)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-strict-aliasing)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-implicit-fallthrough)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-cast-function-type)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-ignored-qualifiers)

# flash_fast.c: read the flash file system through the cache (20x faster)
foreach(f esp_partition_read esp_partition_write esp_partition_write_raw esp_partition_erase_range)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${f}" "-Wl,-u,__wrap_${f}")
endforeach()
# fast_mem.c: instead of the ROM's byte-wise versions
foreach(f memcpy memmove memset)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${f}" "-Wl,-u,__wrap_${f}")
endforeach()
