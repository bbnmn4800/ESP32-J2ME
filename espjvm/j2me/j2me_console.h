#pragma once
/*
 * Serial console control for the J2ME player (USB-Serial-JTAG, same port as the log).
 *
 * Lines starting with '!' are commands (anything else that is not a Flint debugger packet is
 * ignored). Used by tools/console.py to launch games, press keys, take screenshots and read
 * profiler output without touching the board:
 *
 *   !help                      list commands
 *   !launch <name|path>        start a game (name = part of a .jar file name on the SD card)
 *   !menu                      back to the launcher
 *   !bench                     run the JVM micro-benchmark (j2me.Bench)
 *   !tap <key> [holdMs]        press + release a key (default hold 200 ms)
 *   !hold <key> <ms>           hold a key
 *   !seq <tok> <tok> ...       taps in order; tokens: <key>, <key>:<holdMs>, w<ms> (wait)
 *   !shot                      dump the game framebuffer (base64, decoded by console.py)
 *   !prof <0|1|2>              0 off, 1 fps line every 3 s, 2 fps + per-call breakdown (kept in NVS)
 *   !dump                      Java thread dump
 *   !mem                       heap statistics
 *
 * Keys: 0-9 * #, L / R (soft keys -6 / -7), F (-5 select), or up/down/left/right/fire.
 */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Feed bytes that are not part of a debugger packet. */
void j2me_console_feed(const uint8_t *data, uint32_t len);

/* Key currently injected from the console, or -1. Polled by board.Touch.poll(). */
int  j2me_console_key(void);

/* Latest presented game framebuffer (RGB565 BE BGR), for !shot. */
void j2me_console_set_fb(const uint8_t *fb, int w, int h);

/* Profiler level requested from the console (persisted in NVS). */
int  j2me_console_prof_level(void);

#ifdef __cplusplus
}
#endif
