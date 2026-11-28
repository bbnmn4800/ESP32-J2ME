/* ESP32-P4 board init (Guition JC4880P443C). Same as the S3 board minus WiFi_Init: the P4 has no
 * built-in radio (Wi-Fi lives on the ESP32-C6 co-processor via ESP-Hosted, not wired up yet).
 * Console + Flint debugger use the native USB-Serial-JTAG, same as on the S3. */

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "flint_conf.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_board.h"

static void GPIO_Init(void) {

}

static void NVS_Init(void) {
    esp_err_t err = nvs_flash_init();
    if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

static void USBSerialJtag_Init() {
    usb_serial_jtag_driver_config_t usb_serial_jtag_config = {};
    usb_serial_jtag_config.rx_buffer_size = 256;
    usb_serial_jtag_config.tx_buffer_size = DBG_TX_BUFFER_SIZE;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb_serial_jtag_config));
}


void Board_Init(void) {
    GPIO_Init();
    NVS_Init();
    USBSerialJtag_Init();
}
