#include "touch.h"
#include "lcd.h"

#include "esp_err.h"
#include "esp_system.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_gt911.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* GT911 on the Guition JC4880P443C (guition-jc4880p4-bsp board_p4_pins.h, verified on hardware).
 * The bus is shared with the ES8311 audio codec (audio_hw.c) — see board_i2c_bus(). */
#define TOUCH_I2C_PORT   I2C_NUM_0
#define PIN_TOUCH_SDA     7
#define PIN_TOUCH_SCL     8
#define PIN_TOUCH_RST     3
#define PIN_TOUCH_INT    -1      /* not wired: polled */
#define TOUCH_I2C_HZ     (400 * 1000)

extern void touch_log(const char *s);
extern void touch_log_xy(int x, int y, int idx);

static esp_lcd_touch_handle_t s_tp = NULL;
static volatile int s_touch_key = -1;   /* key code under the finger, or -1 — read by the Java poll */

bool touch_get_point(int *x, int *y)
{
    if (!s_tp) return false;
    esp_lcd_touch_point_data_t point = {0};
    uint8_t cnt = 0;
    esp_lcd_touch_read_data(s_tp);
    esp_lcd_touch_get_data(s_tp, &point, &cnt, 1);
    if (cnt > 0) {
        if (x) *x = point.x;
        if (y) *y = point.y;
        return true;
    }
    return false;
}

/* Dedicated polling task (core 1, prio 5) so a slow I2C read never stalls the Java threads. */
static void touch_task(void *arg)
{
    touch_log("[touch task started]\n");
    int prevIdx = -1;
    TickType_t pressedAt = 0;
    while (1) {
        int x = -1, y = -1, idx = -1;
        if (touch_get_point(&x, &y)) idx = lcd_keypad_hit(x, y);
        if (idx != prevIdx) {
            if (idx >= 0) touch_log_xy(x, y, idx);
            lcd_keypad_set_active(idx);
            s_touch_key = (idx >= 0) ? lcd_keypad_key(idx) : -1;
            prevIdx = idx;
            pressedAt = xTaskGetTickCount();
        }
        /* Hold the red soft key (BK) for 3 s: leave the game and restart into the launcher.
         * Game saves are written through immediately (RecordStore), so nothing is lost. */
        if (idx >= 0 && lcd_keypad_key(idx) == -7 && xTaskGetTickCount() - pressedAt > pdMS_TO_TICKS(3000)) {
            touch_log("[touch] BK held 3 s -> back to the game menu\n");
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* The one I2C bus of this board (GT911 touch + ES8311 codec). Created on first use by either
 * driver; the i2c_master driver serialises transactions of different devices on the bus. */
i2c_master_bus_handle_t board_i2c_bus(void)
{
    static i2c_master_bus_handle_t bus = NULL;
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    static volatile bool creating = false;
    taskENTER_CRITICAL(&mux);
    bool mine = !bus && !creating;
    if (mine) creating = true;
    taskEXIT_CRITICAL(&mux);
    if (!mine) {
        while (!bus && creating) vTaskDelay(1);
        return bus;
    }
    const i2c_master_bus_config_t i2c_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port   = TOUCH_I2C_PORT,
        .sda_io_num = PIN_TOUCH_SDA,
        .scl_io_num = PIN_TOUCH_SCL,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t b = NULL;
    if (i2c_new_master_bus(&i2c_cfg, &b) != ESP_OK) b = NULL;
    bus = b;
    creating = false;
    return bus;
}

bool touch_init(void)
{
    if (s_tp) return true;

    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) { touch_log("[touch] i2c_new_master_bus FAIL\n"); return false; }

    /* Release the GT911 from reset so it answers on the bus before we probe it. */
    gpio_config_t rst = { .pin_bit_mask = 1ULL << PIN_TOUCH_RST, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&rst);
    gpio_set_level(PIN_TOUCH_RST, 0); esp_rom_delay_us(10 * 1000);
    gpio_set_level(PIN_TOUCH_RST, 1); esp_rom_delay_us(50 * 1000);

    uint8_t addr;
    if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 100) == ESP_OK)
        addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS;            /* 0x5D */
    else if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP, 100) == ESP_OK)
        addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;     /* 0x14 */
    else { touch_log("[touch] no GT911 at 0x5D/0x14\n"); return false; }

    esp_lcd_panel_io_handle_t tp_io = NULL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.dev_addr     = addr;
    io_cfg.scl_speed_hz = TOUCH_I2C_HZ;
    if (esp_lcd_new_panel_io_i2c(bus, &io_cfg, &tp_io) != ESP_OK) { touch_log("[touch] panel_io_i2c FAIL\n"); return false; }

    /* Native portrait coordinates (480x800) == the panel space lcd_keypad_hit() expects. */
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = LCD_PANEL_W,
        .y_max = LCD_PANEL_H,
        .rst_gpio_num = PIN_TOUCH_RST,
        .int_gpio_num = PIN_TOUCH_INT,
        .levels = { .reset = 0, .interrupt = 0 },
        .flags  = { .swap_xy = 0, .mirror_x = 0, .mirror_y = 0 },
    };
    if (esp_lcd_touch_new_i2c_gt911(tp_io, &tp_cfg, &s_tp) != ESP_OK) {
        touch_log("[touch] gt911 init FAIL\n"); s_tp = NULL; return false;
    }

    xTaskCreatePinnedToCore(touch_task, "touch", 4096, NULL, 5, NULL, 1);
    return true;
}

int touch_poll_key(void) { return s_touch_key; }
