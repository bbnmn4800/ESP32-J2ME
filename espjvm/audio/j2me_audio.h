#pragma once
/*
 * j2me_audio — board-independent sound engine behind javax.microedition.media.
 *
 *  - Standard MIDI files (type 0/1) played by a small built-in synth: FM / wavetable instruments
 *    chosen by General-MIDI program family, synthesized drum kit on channel 10.
 *  - PCM WAV (8/16-bit, mono/stereo, any rate) resampled to the output rate.
 *  - Manager.playTone() beeps.
 *
 * Everything is mixed in one native FreeRTOS task into 16-bit stereo blocks and handed to the
 * board's audio_hw_write(). A board without audio hardware (no strong audio_hw_init) still runs
 * the sequencer in real time, so players report correct durations / END_OF_MEDIA.
 *
 * All functions are thread-safe (one mutex; the mixer holds it for one ~8 ms block at most).
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define J2ME_AUDIO_RATE      32000
#define J2ME_AUDIO_MAX_PLAYERS 32

/* Board hooks. Weak defaults (no hardware) live in j2me_audio.c; a board overrides both. */
bool audio_hw_init(int sample_rate);                    /* bring up codec + I2S; false = no audio */
void audio_hw_write(const int16_t *lr, int frames);     /* blocking write of interleaved L/R */

bool    j2me_audio_init(void);                          /* idempotent; starts the mixer task */
bool    j2me_audio_has_output(void);                    /* true if real hardware is producing sound */

/* Players. Handles are 1..J2ME_AUDIO_MAX_PLAYERS; <=0 = failure. The data is copied. */
int     j2me_audio_load(const uint8_t *data, int len);  /* MIDI or WAV; -1 unsupported, -2 no slot */
void    j2me_audio_start(int h);                        /* resumes; restarts if at end of media */
void    j2me_audio_stop(int h);                         /* pause (keeps position) */
void    j2me_audio_close(int h);
void    j2me_audio_set_volume(int h, int level);        /* 0..100 */
void    j2me_audio_set_loops(int h, int count);         /* -1 = forever, >=1 = play count */
int64_t j2me_audio_get_time_us(int h);
int64_t j2me_audio_set_time_us(int h, int64_t us);      /* returns the time actually set */
int64_t j2me_audio_duration_us(int h);                  /* -1 unknown */
/* bit0 = playing, bits 1..31 = number of END_OF_MEDIA events so far (wraps). */
int     j2me_audio_status(int h);
/* Global counter bumped whenever any player reaches its end — lets Java skip polling cheaply. */
int     j2me_audio_event_serial(void);

void    j2me_audio_tone(int note, int duration_ms, int volume);  /* Manager.playTone */

#ifdef __cplusplus
}
#endif
