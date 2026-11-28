/*
 * microSD on the Guition JC4880P443C: SDMMC slot 0 (IOMUX pins CLK 43, CMD 44, D0-D3 39-42),
 * 4-bit. The TF_VCC rail is fed from the on-chip LDO channel 4 at 3.3 V — without it the card
 * never answers (send_op_cond 0x107). Mounted at /sdcard for the VFS and as a FatFs drive
 * ("1:") for Flint, which calls FatFs directly. Implements board_sd_mount (espjvm/j2me).
 */
#include <stdbool.h>

#include "diskio_impl.h"
#include "diskio_sdmmc.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

extern void j2me_audio_log(const char *s);       /* visible console (flint_native_audio.cpp) */

bool board_sd_mount(int *pdrv)
{
    static sdmmc_card_t *card;
    if (card) { *pdrv = ff_diskio_get_pdrv_card(card); return true; }

    sd_pwr_ctrl_ldo_config_t ldo = { .ldo_chan_id = 4 };
    sd_pwr_ctrl_handle_t pwr = NULL;
    if (sd_pwr_ctrl_new_on_chip_ldo(&ldo, &pwr) != ESP_OK) {
        j2me_audio_log("[sd] LDO4 power FAILED\n");
        return false;
    }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.pwr_ctrl_handle = pwr;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = 43; slot.cmd = 44;
    slot.d0 = 39; slot.d1 = 40; slot.d2 = 41; slot.d3 = 42;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    const esp_vfs_fat_sdmmc_mount_config_t cfg = {
        .format_if_mount_failed = false,             /* never wipe the user's card */
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };
    esp_err_t e = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &cfg, &card);
    if (e != ESP_OK) {
        /* retry at default speed: some cards / sockets don't like 40 MHz */
        host.max_freq_khz = SDMMC_FREQ_DEFAULT;
        e = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &cfg, &card);
    }
    if (e != ESP_OK) {
        card = NULL;
        j2me_audio_log(e == ESP_FAIL ? "[sd] card has no FAT filesystem (format it FAT32)\n"
                                     : "[sd] no card / init failed\n");
        return false;
    }
    *pdrv = ff_diskio_get_pdrv_card(card);
    return true;
}
