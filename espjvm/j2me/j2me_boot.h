#pragma once
#include <stdbool.h>

class Flint;

/* Board hook (boards/<BOARD>/main/sdcard.c when the board defines J2ME_SD_HW): mount the SD
 * card's FAT and return its FatFs drive number. Without it there is no SD card. */
extern "C" bool board_sd_mount(int *pdrv);

/* Mount the SD card and choose what the VM runs: the launcher, a game (consuming the launch
 * request left in NVS by the launcher) or the built-in FlintApp.jar. */
void j2me_boot_select(Flint *flint, bool afterPanic);

/* Restart into `what`: a jar path, "bench" (JVM micro-benchmark), "builtin", or NULL for the
 * launcher. Does not return. */
void j2me_boot_request(const char *what);
Flint *j2me_boot_flint(void);
const char *j2me_boot_sd_root(void);           /* "1:/" or "" */
