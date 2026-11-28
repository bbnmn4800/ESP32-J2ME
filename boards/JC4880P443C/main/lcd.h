#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Display port for the Guition JC4880P443C_I_W (ESP32-P4, ST7701S 480x800 MIPI-DSI, portrait).
 *
 * Same API as the ESP32-S3N16RX board's lcd.h so flint_native_lcd.cpp / the MIDP shim are shared.
 *
 * The game renders at its native 240x320 (lcd_width()/lcd_height()). lcd_present() scales it
 * 2x into the top 480x640 of the panel; the bottom 480x160 is the on-screen touch keypad:
 *
 *      +------------------+  y=0
 *      |  game 240x320    |
 *      |  shown 2x =      |
 *      |  480x640         |
 *      +------------------+  y=640 (GAME_PANEL_H)
 *      |  keypad 480x160  |
 *      +------------------+  y=800
 *
 * Touch coordinates (native 480x800 panel space) go through lcd_keypad_hit(). */

#define LCD_PANEL_W   480                  /* native glass, portrait */
#define LCD_PANEL_H   800
#define GAME_SCALE    2
#define LCD_W         240                  /* what the game / Java framebuffer sees */
#define GAME_H        320
#define GAME_PANEL_H  (GAME_H * GAME_SCALE)          /* 640 */
#define KEYPAD_H      (LCD_PANEL_H - GAME_PANEL_H)   /* 160 */

#ifdef __cplusplus
extern "C" {
#endif

void lcd_init(void);                                  /* DSI + ST7701S + framebuffers + backlight; idempotent */
int  lcd_width(void);                                 /* 240 */
int  lcd_height(void);                                /* 320 */
void lcd_present(const uint8_t *fb, uint32_t len);    /* 2x-scale game + keypad -> back FB, then swap */

/* On-screen touch keypad (panel coordinates). */
void lcd_keypad_init(void);            /* draw all buttons; safe to call after lcd_init */
int  lcd_keypad_hit(int x, int y);     /* panel coords -> button index 0..13, or -1 */
int  lcd_keypad_key(int idx);          /* button index -> key code, or -1 */
void lcd_keypad_set_active(int idx);   /* highlight button idx (-1 = none) */

#ifdef __cplusplus
}
#endif
