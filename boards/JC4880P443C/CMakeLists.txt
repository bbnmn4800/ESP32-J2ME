# Guition JC4880P443C_I_W (ESP32-P4). Flash images are merged by build.sh from build/flasher_args.json
# (the P4 bootloader offset is 0x2000, so nothing here hard-codes offsets).
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(JC4880P443C_FlintJVM)
