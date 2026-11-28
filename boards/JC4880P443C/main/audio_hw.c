/*
 * Audio output for the Guition JC4880P443C: ES8311 mono codec (I2C 0x18 on the touch bus,
 * GPIO7/8) fed over I2S0 (MCLK 13, BCLK 12, LRCK 10, DOUT 9), driving an NS4150 class-D
 * speaker amp enabled by GPIO11. Pins from third_party/guition-jc4880p4-bsp/src/board_p4_pins.h.
 *
 * Implements the board hooks of espjvm/audio/j2me_audio.h. The ES8311 register sequence is
 * the one Espressif's es8311 component uses for slave mode, MCLK = 256*fs, 16-bit I2S
 * (that coefficient row is identical for every fs, so the rate is free).
 */
#include "j2me_audio.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_I2S_MCLK  13
#define PIN_I2S_BCLK  12
#define PIN_I2S_LRCK  10
#define PIN_I2S_DOUT   9
#define PIN_AMP_EN    11

#define ES8311_ADDR      0x18
#define ES8311_ADDR_ALT  0x19
/* DAC digital volume: 0xBF = 0 dB, 0.5 dB per step. The synth already peaks near full scale. */
#define ES8311_VOLUME    0xBF

extern void j2me_audio_log(const char *s);
extern i2c_master_bus_handle_t board_i2c_bus(void);          /* touch.c */

static i2c_master_dev_handle_t s_codec;
static i2s_chan_handle_t s_tx;

static bool wr(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_master_transmit(s_codec, b, 2, 100) == ESP_OK;
}

static uint8_t rd(uint8_t reg)
{
    uint8_t v = 0;
    i2c_master_transmit_receive(s_codec, &reg, 1, &v, 1, 100);
    return v;
}

static bool es8311_init(void)
{
    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) { j2me_audio_log("[audio] no I2C bus\n"); return false; }
    uint8_t addr;
    if (i2c_master_probe(bus, ES8311_ADDR, 100) == ESP_OK) addr = ES8311_ADDR;
    else if (i2c_master_probe(bus, ES8311_ADDR_ALT, 100) == ESP_OK) addr = ES8311_ADDR_ALT;
    else { j2me_audio_log("[audio] ES8311 not found at 0x18/0x19\n"); return false; }

    const i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(bus, &dev, &s_codec) != ESP_OK) return false;

    /* reset, then power-on command */
    if (!wr(0x00, 0x1F)) return false;
    vTaskDelay(pdMS_TO_TICKS(20));
    wr(0x00, 0x00);
    wr(0x00, 0x80);                     /* bit6 = 0: slave mode */
    /* clocks: MCLK from the MCLK pin, all clocks on; MCLK = 256*fs -> /1 *1, osr 0x10 */
    wr(0x01, 0x3F);
    wr(0x02, (uint8_t)(rd(0x02) & 0x07));          /* pre_div 1, pre_multi x1 */
    wr(0x05, 0x00);                                /* adc_div 1, dac_div 1 */
    wr(0x03, (uint8_t)((rd(0x03) & 0x80) | 0x10)); /* fs_mode single, adc_osr 0x10 */
    wr(0x04, (uint8_t)((rd(0x04) & 0x80) | 0x10)); /* dac_osr 0x10 */
    wr(0x07, (uint8_t)(rd(0x07) & 0xC0));          /* lrck_h 0x00 */
    wr(0x08, 0xFF);                                /* lrck_l 0xFF (256) */
    wr(0x06, (uint8_t)((rd(0x06) & 0xE0) | 0x03)); /* bclk div 4, not inverted */
    /* serial port: I2S, 16-bit in and out */
    wr(0x09, 0x0C);
    wr(0x0A, 0x0C);
    /* power up analog, DAC and the output driver */
    wr(0x0D, 0x01);
    wr(0x0E, 0x02);
    wr(0x12, 0x00);
    wr(0x13, 0x10);
    wr(0x1C, 0x6A);
    wr(0x37, 0x08);                                /* bypass DAC equalizer */
    wr(0x31, 0x00);                                /* DAC unmuted */
    wr(0x32, ES8311_VOLUME);
    return true;
}

bool audio_hw_init(int sample_rate)
{
    /* I2S first: the codec needs MCLK running while it is configured. */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 4;
    chan_cfg.dma_frame_num = 256;
    chan_cfg.auto_clear = true;                    /* underrun -> silence, not a repeated buffer */
    if (i2s_new_channel(&chan_cfg, &s_tx, NULL) != ESP_OK) { j2me_audio_log("[audio] i2s_new_channel FAIL\n"); return false; }

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = PIN_I2S_MCLK,
            .bclk = PIN_I2S_BCLK,
            .ws   = PIN_I2S_LRCK,
            .dout = PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    if (i2s_channel_init_std_mode(s_tx, &std_cfg) != ESP_OK ||
        i2s_channel_enable(s_tx) != ESP_OK) {
        j2me_audio_log("[audio] i2s std init FAIL\n");
        i2s_del_channel(s_tx); s_tx = NULL;
        return false;
    }

    if (!es8311_init()) {
        j2me_audio_log("[audio] ES8311 init FAIL\n");
        i2s_channel_disable(s_tx); i2s_del_channel(s_tx); s_tx = NULL;
        return false;
    }

    gpio_config_t pa = { .pin_bit_mask = 1ULL << PIN_AMP_EN, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&pa);
    gpio_set_level(PIN_AMP_EN, 1);
    j2me_audio_log("[audio] ES8311 + NS4150 ready\n");
    return true;
}

void audio_hw_write(const int16_t *lr, int frames)
{
    size_t done = 0;
    if (s_tx) i2s_channel_write(s_tx, lr, (size_t)frames * 4, &done, portMAX_DELAY);
}
