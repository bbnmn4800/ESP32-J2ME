#include "lcd.h"

#include <string.h>

#include "pix_pie.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "driver/gpio.h"
#include "esp_ldo_regulator.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

/* ST7701S init table (board_p4_panel_init_cmds[]), verified on this exact panel by the
 * ultramcu guition-jc4880p4-bsp (MIT). The stock esp_lcd_st7701 component leaves it black. */
#include "board_p4_st7701_init.h"

/* ── Board wiring (guition-jc4880p4-bsp board_p4_pins.h, verified on hardware) ─────────── */
#define PIN_LCD_RST        5
#define PIN_LCD_BL         23     /* backlight enable -> MP3202 boost, active high */
#define DSI_LDO_CHAN       3      /* MIPI-DSI PHY supply: on-chip LDO VO3 @ 2.5 V */
#define DSI_LDO_MV         2500
#define DSI_LANES          2
#define DSI_LANE_MBPS      500
#define DPI_CLK_MHZ        34

/* Visible logging goes through consoleWrite (flint_native_touch.cpp); ESP_LOG is silent here. */
extern void touch_log(const char *s);

static esp_ldo_channel_handle_t  s_ldo_phy = NULL;
static esp_lcd_dsi_bus_handle_t  s_dsi_bus = NULL;
static esp_lcd_panel_io_handle_t s_dbi_io  = NULL;
static esp_lcd_panel_handle_t    s_panel   = NULL;
static uint16_t                 *s_fb[2]   = { NULL, NULL };
static int                       s_back    = 1;       /* DPI scans fb[0] after init */
static SemaphoreHandle_t         s_vsync   = NULL;    /* given by the DPI refresh-done ISR */
static bool                      s_swap_pending = false;
static bool                      s_inited  = false;

/* Keypad strip, native RGB565 (LCD_PANEL_W x KEYPAD_H). s_kp_gen bumps on every redraw;
 * each framebuffer remembers which generation it holds so the strip is only re-copied
 * into a back buffer when it actually changed. */
static uint16_t         *s_keypad    = NULL;
static volatile uint32_t s_kp_gen    = 1;
static uint32_t          s_fb_kp_gen[2] = { 0, 0 };
static int               s_kp_active = -1;
static void              lcd_keypad_draw(void);

static bool on_refresh_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *e, void *ctx)
{
    BaseType_t hpw = pdFALSE;
    xSemaphoreGiveFromISR(s_vsync, &hpw);
    return hpw == pdTRUE;
}

static bool send_init_seq(void)
{
    for (size_t i = 0; i < BOARD_P4_PANEL_INIT_CMDS_SIZE; i++) {
        const board_p4_panel_init_cmd_t *c = &board_p4_panel_init_cmds[i];
        if (esp_lcd_panel_io_tx_param(s_dbi_io, c->cmd, c->data, c->len) != ESP_OK) return false;
        if (c->delay_ms) vTaskDelay(pdMS_TO_TICKS(c->delay_ms));
    }
    return true;
}

#define LCD_CHECK(expr, msg) do { if ((expr) != ESP_OK) { touch_log("[lcd] " msg " FAILED\n"); return; } } while (0)

void lcd_init(void)
{
    if (s_inited) return;

    /* 1. MIPI-DSI PHY power */
    esp_ldo_channel_config_t ldo_cfg = { .chan_id = DSI_LDO_CHAN, .voltage_mv = DSI_LDO_MV };
    LCD_CHECK(esp_ldo_acquire_channel(&ldo_cfg, &s_ldo_phy), "ldo");

    /* 2. DSI bus, 3. DBI command channel */
    esp_lcd_dsi_bus_config_t bus_cfg = {
        .bus_id = 0, .num_data_lanes = DSI_LANES,
        .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT, .lane_bit_rate_mbps = DSI_LANE_MBPS,
    };
    LCD_CHECK(esp_lcd_new_dsi_bus(&bus_cfg, &s_dsi_bus), "dsi_bus");
    esp_lcd_dbi_io_config_t dbi_cfg = { .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
    LCD_CHECK(esp_lcd_new_panel_io_dbi(s_dsi_bus, &dbi_cfg, &s_dbi_io), "dbi_io");

    /* 4. DPI video stream: 480x800 RGB565, two framebuffers in PSRAM (ping-pong) */
    esp_lcd_dpi_panel_config_t dpi_cfg = {
        .virtual_channel    = 0,
        .dpi_clk_src        = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = DPI_CLK_MHZ,
        .pixel_format       = LCD_COLOR_PIXEL_FORMAT_RGB565,
        .in_color_format    = LCD_COLOR_FMT_RGB565,
        .out_color_format   = LCD_COLOR_FMT_RGB565,
        .num_fbs            = 2,
        .video_timing = {
            .h_size = LCD_PANEL_W, .v_size = LCD_PANEL_H,
            .hsync_pulse_width = 12, .hsync_back_porch = 42, .hsync_front_porch = 42,
            .vsync_pulse_width = 2,  .vsync_back_porch = 8,  .vsync_front_porch = 166,
        },
    };
    LCD_CHECK(esp_lcd_new_panel_dpi(s_dsi_bus, &dpi_cfg, &s_panel), "dpi_panel");

    /* 5. Panel reset AFTER the DPI is created, BEFORE the init table (BSP order) */
    gpio_config_t rst = { .pin_bit_mask = 1ULL << PIN_LCD_RST, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&rst);
    gpio_set_level(PIN_LCD_RST, 0); vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_LCD_RST, 1); vTaskDelay(pdMS_TO_TICKS(120));

    /* 6. ST7701S init table (ends with its own SLPOUT + DISPON), then start the DPI stream */
    if (!send_init_seq()) { touch_log("[lcd] st7701 init table FAILED\n"); return; }
    LCD_CHECK(esp_lcd_panel_init(s_panel), "panel_init");

    /* 7. Framebuffers: clear both; fb[0] is being scanned, draw into fb[1] first */
    void *fb0 = NULL, *fb1 = NULL;
    LCD_CHECK(esp_lcd_dpi_panel_get_frame_buffer(s_panel, 2, &fb0, &fb1), "get_frame_buffer");
    s_fb[0] = fb0; s_fb[1] = fb1;
    for (int i = 0; i < 2; i++) {
        memset(s_fb[i], 0, (size_t)LCD_PANEL_W * LCD_PANEL_H * 2);
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, LCD_PANEL_W, LCD_PANEL_H, s_fb[i]);  /* cache write-back */
    }
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, LCD_PANEL_W, LCD_PANEL_H, s_fb[0]);      /* scan fb[0] */
    s_back = 1;

    s_vsync = xSemaphoreCreateBinary();
    const esp_lcd_dpi_panel_event_callbacks_t cbs = { .on_refresh_done = on_refresh_done };
    esp_lcd_dpi_panel_register_event_callbacks(s_panel, &cbs, NULL);

    s_keypad = heap_caps_malloc((size_t)LCD_PANEL_W * KEYPAD_H * 2, MALLOC_CAP_SPIRAM);
    if (s_keypad) memset(s_keypad, 0, (size_t)LCD_PANEL_W * KEYPAD_H * 2);

    /* 8. Backlight */
    gpio_config_t bl = { .pin_bit_mask = 1ULL << PIN_LCD_BL, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&bl);
    gpio_set_level(PIN_LCD_BL, 1);

    s_inited = true;
    touch_log("[lcd] ST7701S 480x800 DSI up\n");
}

int lcd_width(void)  { return LCD_W; }
int lcd_height(void) { return GAME_H; }

/* ── On-screen touch keypad ────────────────────────────────────────────────
 * Bottom strip, 480x160 panel pixels, 4 columns of 120:
 *      1 2 3 | OK      idx 0..11 numpad (phone order), label == key code
 *      4 5 6 |         idx 12 OK -> -6 (left soft key / select)
 *      7 8 9 | BK      idx 13 BK -> -7 (right soft key / back)
 *      * 0 # |
 * Number rows are taller than the * 0 # row (they carry the D-pad 2/4/6/8 and fire 5). */
static const char KP_KEYS[12] = { '1','2','3', '4','5','6', '7','8','9', '*','0','#' };

#define KP_COL_W        (LCD_PANEL_W / 4)          /* 120 */
#define KP_NUM_W        (3 * KP_COL_W)             /* 360: numpad block width */
#define KP_DIGIT_ROW_H  42
#define KP_BOTTOM_Y     (3 * KP_DIGIT_ROW_H)       /* 126 */
#define KP_BOTTOM_H     (KEYPAD_H - KP_BOTTOM_Y)   /* 34 */
#define SK_H            (KEYPAD_H / 2)             /* 80: OK on top, BK below */

static const uint8_t *glyph5x7(char c) {
    static const uint8_t G[10][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    };
    static const uint8_t STAR[7] = {0x00,0x15,0x0E,0x1F,0x0E,0x15,0x00};
    static const uint8_t HASH[7] = {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A};
    static const uint8_t O[7]    = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const uint8_t K[7]    = {0x11,0x12,0x14,0x18,0x14,0x12,0x11};
    static const uint8_t B[7]    = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
    if (c >= '0' && c <= '9') return G[c - '0'];
    switch (c) { case '*': return STAR; case '#': return HASH; case 'O': return O;
                 case 'K': return K;    case 'B': return B; }
    return NULL;
}

static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));   /* native RGB565 */
}
static void kp_fill(int x0, int y0, int w, int h, uint16_t v) {
    for (int y = y0; y < y0 + h; y++) {
        if ((unsigned)y >= KEYPAD_H) continue;
        uint16_t *row = s_keypad + (size_t)y * LCD_PANEL_W;
        for (int x = x0; x < x0 + w; x++) if ((unsigned)x < LCD_PANEL_W) row[x] = v;
    }
}
static void kp_border(int x0, int y0, int w, int h, uint16_t v) {
    kp_fill(x0, y0, w, 1, v); kp_fill(x0, y0 + h - 1, w, 1, v);
    kp_fill(x0, y0, 1, h, v); kp_fill(x0 + w - 1, y0, 1, h, v);
}
static void kp_glyph(char ch, int x0, int y0, int sc, uint16_t v) {
    const uint8_t *g = glyph5x7(ch); if (!g) return;
    for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++)
        if (g[r] & (1 << (4 - c))) kp_fill(x0 + c * sc, y0 + r * sc, sc, sc, v);
}
static void kp_button(int x0, int y0, int w, int h, uint16_t face, uint16_t border,
                      const char *lbl, int sc, uint16_t ink) {
    const int m = 3;
    kp_fill(x0 + m, y0 + m, w - 2 * m, h - 2 * m, face);
    kp_border(x0 + m, y0 + m, w - 2 * m, h - 2 * m, border);
    int n = (int)strlen(lbl), cw = 5 * sc, gap = sc, tw = n * cw + (n - 1) * gap;
    int gx = x0 + (w - tw) / 2, gy = y0 + (h - 7 * sc) / 2;
    for (int i = 0; i < n; i++) kp_glyph(lbl[i], gx + i * (cw + gap), gy, sc, ink);
}

static void lcd_keypad_draw(void) {
    if (!s_keypad) return;
    const uint16_t bg = rgb(16,16,24), face = rgb(56,56,76), faceA = rgb(120,170,255),
                   border = rgb(95,95,125), ink = rgb(240,240,240), inkA = rgb(10,12,30),
                   white = rgb(255,255,255);
    kp_fill(0, 0, LCD_PANEL_W, KEYPAD_H, bg);
    for (int idx = 0; idx < 12; idx++) {
        int r = idx / 3, c = idx % 3, on = (idx == s_kp_active);
        int y0 = (r < 3) ? r * KP_DIGIT_ROW_H : KP_BOTTOM_Y;
        int h  = (r < 3) ? KP_DIGIT_ROW_H : KP_BOTTOM_H;
        char lbl[2] = { KP_KEYS[idx], 0 };
        kp_button(c * KP_COL_W, y0, KP_COL_W, h, on ? faceA : face, border, lbl, r < 3 ? 4 : 3, on ? inkA : ink);
    }
    int okOn = (s_kp_active == 12), bkOn = (s_kp_active == 13);
    kp_button(KP_NUM_W, 0,    KP_COL_W, SK_H, rgb(0, okOn ? 235 : 150, 40),   white, "OK", 4, white);
    kp_button(KP_NUM_W, SK_H, KP_COL_W, SK_H, rgb(bkOn ? 255 : 190, 35, 35), white, "BK", 4, white);
    s_kp_gen++;
}

void lcd_keypad_init(void) { lcd_keypad_draw(); }

int lcd_keypad_hit(int x, int y) {
    if (x < 0 || x >= LCD_PANEL_W || y < GAME_PANEL_H || y >= LCD_PANEL_H) return -1;
    int ly = y - GAME_PANEL_H;
    if (x >= KP_NUM_W) return (ly < SK_H) ? 12 : 13;
    int c = x / KP_COL_W;
    int r = (ly < KP_BOTTOM_Y) ? (ly / KP_DIGIT_ROW_H) : 3;
    return r * 3 + c;
}
int lcd_keypad_key(int idx) {
    if (idx == 12) return -6;   /* OK -> LEFT soft key  */
    if (idx == 13) return -7;   /* BK -> RIGHT soft key */
    if (idx < 0 || idx >= 12) return -1;
    return (unsigned char)KP_KEYS[idx];
}
void lcd_keypad_set_active(int idx) {
    if (idx == s_kp_active) return;
    s_kp_active = idx;
    lcd_keypad_draw();
}

/* ── Present ────────────────────────────────────────────────────────────────
 * fb = LCD_W x GAME_H native RGB565 (Java byte[], see espjvm/j2me/pix565.h). Each source pixel becomes a 2x2 block
 * in the back framebuffer; the keypad strip is copied only when the back buffer's copy is
 * stale. Then the back buffer is handed to the DPI (no copy, just a cache write-back of the
 * rows we touched + scan-out retarget) and the buffers swap. */
/* Present is pipelined: the game thread only copies its finished frame into a staging
 * buffer and returns; a present task on the other core waits for the panel's refresh, scales
 * 2x into the back framebuffer and swaps. That takes the vsync wait (up to one 16.7 ms refresh)
 * and the scaling off the game thread, which then works on the next frame in parallel. */
static uint8_t          *s_stage       = NULL;      /* LCD_W x GAME_H RGB565, copy of the game frame */
static SemaphoreHandle_t s_stage_ready = NULL;      /* game -> present task */
static SemaphoreHandle_t s_stage_free  = NULL;      /* present task -> game */

static void present_frame(const uint8_t *fb)
{
    /* Don't draw into the buffer we just handed over until the DPI has switched away from it
     * (one refresh-done after the swap). Bounded so a missed IRQ can't hang the pipeline. */
    if (s_swap_pending) {
        xSemaphoreTake(s_vsync, pdMS_TO_TICKS(50));
        s_swap_pending = false;
    }

    uint16_t *back = s_fb[s_back];
    for (int y = 0; y < GAME_H; y++) {
        const uint32_t *src = (const uint32_t *)(fb + (size_t)y * LCD_W * 2);      /* two pixels per word */
        uint32_t *dst = (uint32_t *)(back + (size_t)(y * GAME_SCALE) * LCD_PANEL_W);
        for (int x = 0; x < LCD_W; x += 4, src += 2, dst += 4) {
            uint32_t a = src[0], b = src[1];
            dst[0] = (a & 0xFFFF) | (a << 16);
            dst[1] = (a >> 16) | (a & 0xFFFF0000u);
            dst[2] = (b & 0xFFFF) | (b << 16);
            dst[3] = (b >> 16) | (b & 0xFFFF0000u);
        }
        dst -= LCD_W;
        memcpy(back + (size_t)(y * GAME_SCALE + 1) * LCD_PANEL_W, dst, LCD_PANEL_W * 2);
    }

    int y_end = GAME_PANEL_H;
    uint32_t gen = s_kp_gen;
    if (s_keypad && s_fb_kp_gen[s_back] != gen) {
        memcpy(back + (size_t)GAME_PANEL_H * LCD_PANEL_W, s_keypad, (size_t)LCD_PANEL_W * KEYPAD_H * 2);
        s_fb_kp_gen[s_back] = gen;
        y_end = LCD_PANEL_H;
    }

    xSemaphoreTake(s_vsync, 0);   /* drop a stale tick so the next wait is for a post-swap refresh */
    esp_lcd_panel_draw_bitmap(s_panel, 0, 0, LCD_PANEL_W, y_end, back);
    s_swap_pending = true;
    s_back ^= 1;
}

static void present_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_stage_ready, portMAX_DELAY);
        present_frame(s_stage);
        xSemaphoreGive(s_stage_free);
    }
}

static void copy_frame(uint8_t *dst, const uint8_t *src, size_t n)
{
    while (n >= 1024 + 32) {                         /* (the vector loop reads a little past the block) */
        uint32_t st = pie_begin();
        pie_copy16(dst, src, 1024 / 16);
        pie_end(st);
        dst += 1024; src += 1024; n -= 1024;
    }
    memcpy(dst, src, n);
}

void lcd_present(const uint8_t *fb, uint32_t len)
{
    if (!s_inited || fb == NULL) return;
    if (len < (uint32_t)LCD_W * GAME_H * 2) return;

    if (s_stage == NULL) {
        size_t n = (size_t)LCD_W * GAME_H * 2;
        /* PSRAM: the copy in and the scaling out are sequential streams (cheap through the
         * cache); internal RAM is better spent on the randomly-accessed Java screen buffer. */
        s_stage = heap_caps_aligned_alloc(16, n, MALLOC_CAP_SPIRAM);
        if (s_stage == NULL) s_stage = heap_caps_aligned_alloc(16, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        s_stage_ready = xSemaphoreCreateBinary();
        s_stage_free = xSemaphoreCreateBinary();
        if (s_stage == NULL || s_stage_ready == NULL || s_stage_free == NULL ||
            xTaskCreatePinnedToCore(present_task, "lcd_present", 4096, NULL, 4, NULL, 1) != pdPASS) {
            if (s_stage) { heap_caps_free(s_stage); s_stage = NULL; }
            present_frame(fb);                       /* fall back to presenting synchronously */
            return;
        }
        xSemaphoreGive(s_stage_free);
    }

    xSemaphoreTake(s_stage_free, portMAX_DELAY);     /* previous frame fully handed to the DPI */
    copy_frame(s_stage, fb, (size_t)LCD_W * GAME_H * 2);
    xSemaphoreGive(s_stage_ready);
}
