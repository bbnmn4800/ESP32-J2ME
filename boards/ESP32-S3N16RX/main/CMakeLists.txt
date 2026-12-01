include(${CMAKE_CURRENT_SOURCE_DIR}/../../Common.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../FlintJVM.cmake)

# NOTE: esp_lcd_touch + esp_lcd_axs15231b are MANAGED components (idf_component.yml) and are
# auto-required — do NOT name them here. esp_driver_i2c provides the NEW i2c_master driver that the
# touch needs (touch.c). flint.io still uses the LEGACY i2c driver, so the two are reconciled by
# CONFIG_I2C_SKIP_LEGACY_CONFLICT_CHECK=y (sdkconfig) — they never touch the same port at runtime.
set(priv_requires fatfs console esp_adc esp_driver_dac esp_timer nvs_flash driver esp_wifi esp_lcd esp_driver_i2c nvs_flash)

if(CONFIG_EXAMPLE_STORAGE_MEDIA_SPIFLASH)
    list(APPEND priv_requires wear_levelling esp_partition)
endif()

idf_component_register(
    SRCS "../../../espjvm/core/src/esp_board_esp32_s3.cpp"
    SRCS "../../../espjvm/core/src/esp_usb_serial_jtag_debugger.cpp"

    SRCS "lcd.c"
    SRCS "touch.c"
    SRCS "flint_native_lcd.cpp"
    SRCS "flint_native_touch.cpp"
    SRCS "../../../espjvm/j2me/flint_native_png.cpp"
    SRCS "../../../espjvm/audio/j2me_audio.c"
    SRCS "../../../espjvm/audio/flint_native_audio.cpp"
    SRCS "../../../espjvm/j2me/j2me_jar.cpp"
    SRCS "../../../espjvm/j2me/j2me_boot.cpp"
    SRCS "../../../espjvm/j2me/flint_native_pix.cpp"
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

add_compile_definitions(ESP32_S3N16RX)
add_compile_definitions(MULTI_HEAP_FREERTOS)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-address)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-volatile)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-uninitialized)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-strict-aliasing)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-implicit-fallthrough)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-cast-function-type)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-ignored-qualifiers)
