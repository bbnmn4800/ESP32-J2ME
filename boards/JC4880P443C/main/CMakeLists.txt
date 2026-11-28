include(${CMAKE_CURRENT_SOURCE_DIR}/../../Common.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../FlintJVM.cmake)

# esp_lcd_touch + esp_lcd_touch_gt911 are MANAGED components (idf_component.yml), auto-required.
# No esp_wifi: the P4 has no radio (Wi-Fi would go through the ESP32-C6 over ESP-Hosted).
set(priv_requires fatfs console esp_adc esp_timer nvs_flash driver esp_lcd esp_driver_i2c esp_driver_gpio esp_driver_i2s esp_driver_sdmmc sdmmc esp_driver_usb_serial_jtag esp_hw_support)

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
    SRCS "flint_native_png.cpp"
    SRCS "audio_hw.c"
    SRCS "../../../espjvm/audio/j2me_audio.c"
    SRCS "../../../espjvm/audio/flint_native_audio.cpp"
    SRCS "sdcard.c"
    SRCS "../../../espjvm/j2me/j2me_jar.cpp"
    SRCS "../../../espjvm/j2me/j2me_boot.cpp"
    SRCS "../../../espjvm/j2me/flint_native_pix.cpp"
    SRCS "../../../espjvm/j2me/j2me_console.cpp"

    SRCS ${COMMON_SRCS}
    SRCS ${FLINTJVM_SRCS}

    INCLUDE_DIRS "."
    INCLUDE_DIRS "../../../espjvm/audio"
    INCLUDE_DIRS "../../../espjvm/j2me"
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

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-address)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-volatile)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-uninitialized)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-strict-aliasing)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-implicit-fallthrough)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-cast-function-type)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-ignored-qualifiers)
