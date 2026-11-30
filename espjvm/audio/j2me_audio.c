/*
 * j2me_audio.c — MIDI / WAV / tone engine for the J2ME player (see j2me_audio.h).
 *
 * Synth: per-voice wavetable or 2-operator FM tone + filtered-noise component, exponential
 * ADSR, optional pitch sweep (drums). Instruments are picked by General-MIDI program family;
 * channel 10 is a synthesized drum kit. Sequencer runs at 1 ms (SLICE) resolution.
 */
#include "j2me_audio.h"

#include "esp_attr.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

extern void j2me_audio_log(const char *s);       /* flint_native_audio.cpp (visible console) */

#define SR          J2ME_AUDIO_RATE
#define BLOCK       256                         /* frames per hardware write (8 ms @ 32 kHz) */
#define SLICE       32                          /* sequencer / control-rate step (1 ms) */
#define MAX_VOICES  32
#define MAX_TRK     24
#define TBL_BITS    10
#define TBL_SIZE    (1 << TBL_BITS)
#define TBL_SHIFT   (32 - TBL_BITS)
#define MASTER      0.22f
#define ENV_OFF     0.0002f
#define PHASE_SCALE 4294967296.0f               /* 2^32: Hz -> phase increment numerator */
#define FM_SCALE    683565275.6f                /* 2^32 / (2*pi): radians -> phase units */

/* ------------------------------------------------------------------------------------------ */
/* Board hooks: real hardware only where the board says so (J2ME_AUDIO_HW). Otherwise the      */
/* engine still runs in real time so players report sane durations and END_OF_MEDIA.          */
#ifndef J2ME_AUDIO_HW
bool audio_hw_init(int sample_rate) { (void)sample_rate; return false; }
void audio_hw_write(const int16_t *lr, int frames) { (void)lr; (void)frames; }
#endif

/* ------------------------------------------------------------------------------------------ */
/* Wavetables                                                                                  */
enum { W_SINE, W_TRI, W_SAW, W_SQUARE, W_PULSE, W_ORGAN, W_BRASS, W_REED, W_COUNT, W_NONE = 255 };
/* (big tables go to PSRAM where the board allows it: internal RAM is for compiled Java code and the screen) */
EXT_RAM_BSS_ATTR static int16_t s_wave[W_COUNT][TBL_SIZE];
static float   s_note_hz[128];

static void build_table(int w, const float *amp, int nh, float duty)
{
    static float tmp[TBL_SIZE];
    float peak = 0;
    for (int i = 0; i < TBL_SIZE; i++) {
        float t = (float)i / TBL_SIZE, s = 0;
        for (int n = 1; n <= nh; n++) {
            float a = amp ? amp[n - 1] : 0;
            if (w == W_PULSE) a = sinf((float)M_PI * n * duty) / n;
            if (a != 0) s += a * sinf(2.0f * (float)M_PI * n * t);
        }
        tmp[i] = s;
        if (fabsf(s) > peak) peak = fabsf(s);
    }
    for (int i = 0; i < TBL_SIZE; i++) s_wave[w][i] = (int16_t)(tmp[i] / peak * 32000.0f);
}

static void build_tables(void)
{
    float a[32];
    memset(a, 0, sizeof a); a[0] = 1;                                   build_table(W_SINE, a, 1, 0);
    memset(a, 0, sizeof a); for (int n = 1; n <= 15; n += 2) a[n - 1] = ((n / 2) & 1 ? -1.f : 1.f) / (n * n);
                                                                        build_table(W_TRI, a, 15, 0);
    for (int n = 1; n <= 20; n++) a[n - 1] = 1.0f / n;
                                                                        build_table(W_SAW, a, 20, 0);
    memset(a, 0, sizeof a); for (int n = 1; n <= 19; n += 2) a[n - 1] = 1.0f / n;
                                                                        build_table(W_SQUARE, a, 19, 0);
                                                                        build_table(W_PULSE, NULL, 20, 0.25f);
    memset(a, 0, sizeof a); a[0] = 1; a[1] = .7f; a[2] = .5f; a[3] = .35f; a[5] = .25f; a[7] = .2f;
                                                                        build_table(W_ORGAN, a, 8, 0);
    for (int n = 1; n <= 24; n++) a[n - 1] = powf((float)n, -0.8f);
                                                                        build_table(W_BRASS, a, 24, 0);
    memset(a, 0, sizeof a); for (int n = 1; n <= 15; n++) a[n - 1] = (n & 1) ? 1.0f / n : 0.25f / n;
                                                                        build_table(W_REED, a, 15, 0);
    for (int n = 0; n < 128; n++) s_note_hz[n] = 440.0f * powf(2.0f, (n - 69) / 12.0f);
}

/* ------------------------------------------------------------------------------------------ */
/* Instruments                                                                                 */
typedef struct {
    uint8_t wave;                                   /* W_* or W_NONE (noise only) */
    float fm_ratio, fm_index, fm_decay;             /* 2-op FM; ratio 0 = off; decay = time const (s), 0 = constant */
    float attack, decay, sustain, release;          /* s, time const (s), level, time const (s) */
    float noise, noise_decay, noise_color;          /* noise level; own time const (0 = follows env); LP coef, <0 = highpass */
    float sweep, sweep_time;                        /* onset pitch multiplier (>1), time const */
    float gain;
    float fixed_hz;                                 /* >0: ignore note pitch */
} patch_t;

#define PATCH(...) { __VA_ARGS__ }
/*                          wave      fmR  fmI  fmD    att   dec  sus  rel    noi  nD    col    swp  swT   gain  hz */
static const patch_t P_PIANO   = PATCH(W_SINE,   1,  1.8f, .6f,  .002f, 1.0f, 0,  .25f,  0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_EPIANO  = PATCH(W_SINE,   1,  1.2f, .3f,  .002f, 1.5f, 0,  .3f,   0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_HARPSI  = PATCH(W_SAW,    0,  0,    0,    .001f, .5f,  0,  .1f,   0,   0,    0,     0,   0,    .55f, 0);
static const patch_t P_GLOCK   = PATCH(W_SINE,   3.5f,1.5f,.15f, .001f, .6f,  0,  .3f,   0,   0,    0,     0,   0,    .8f,  0);
static const patch_t P_MUSICBOX= PATCH(W_SINE,   4,  1.0f, .1f,  .001f, .9f,  0,  .3f,   0,   0,    0,     0,   0,    .8f,  0);
static const patch_t P_VIBES   = PATCH(W_SINE,   4,  .8f,  .3f,  .002f, 1.2f, 0,  .4f,   0,   0,    0,     0,   0,    .8f,  0);
static const patch_t P_MARIMBA = PATCH(W_SINE,   4,  1.2f, .03f, .001f, .25f, 0,  .1f,   0,   0,    0,     0,   0,    1.1f, 0);
static const patch_t P_XYLO    = PATCH(W_SINE,   3,  1.5f, .03f, .001f, .15f, 0,  .08f,  0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_BELLS   = PATCH(W_SINE,   3.5f,2.5f,.8f,  .001f, 1.8f, 0,  .8f,   0,   0,    0,     0,   0,    .7f,  0);
static const patch_t P_ORGAN   = PATCH(W_ORGAN,  0,  0,    0,    .005f, 1.0f, 1,  .05f,  0,   0,    0,     0,   0,    .5f,  0);
static const patch_t P_ACCORD  = PATCH(W_REED,   0,  0,    0,    .03f,  1.0f, .9f,.08f,  0,   0,    0,     0,   0,    .5f,  0);
static const patch_t P_GUITAR  = PATCH(W_TRI,    1,  1.5f, .25f, .001f, .7f,  0,  .12f,  0,   0,    0,     0,   0,    .9f,  0);
static const patch_t P_EGUITAR = PATCH(W_SINE,   2,  1.0f, .4f,  .002f, 1.0f, 0,  .15f,  0,   0,    0,     0,   0,    .9f,  0);
static const patch_t P_DIST    = PATCH(W_SQUARE, 1,  1.0f, 0,    .005f, .5f,  .6f,.1f,   0,   0,    0,     0,   0,    .4f,  0);
static const patch_t P_BASS    = PATCH(W_TRI,    1,  1.0f, .2f,  .003f, .6f,  .35f,.08f, 0,   0,    0,     0,   0,    1.1f, 0);
static const patch_t P_SYNBASS = PATCH(W_SAW,    0,  0,    0,    .003f, .4f,  .4f,.06f,  0,   0,    0,     0,   0,    .6f,  0);
static const patch_t P_STRINGS = PATCH(W_SAW,    0,  0,    0,    .08f,  1.0f, 1,  .3f,   0,   0,    0,     0,   0,    .42f, 0);
static const patch_t P_PIZZ    = PATCH(W_TRI,    1,  1.0f, .05f, .001f, .2f,  0,  .1f,   0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_HARP    = PATCH(W_TRI,    1,  1.2f, .2f,  .001f, .9f,  0,  .3f,   0,   0,    0,     0,   0,    .9f,  0);
static const patch_t P_TIMPANI = PATCH(W_SINE,   1.5f,1.0f,.1f,  .002f, .6f,  0,  .4f,   .15f,.05f, .3f,   1.06f,.05f, 1.0f , 0);
static const patch_t P_CHOIR   = PATCH(W_TRI,    0,  0,    0,    .12f,  1.0f, 1,  .3f,   0,   0,    0,     0,   0,    .6f,  0);
static const patch_t P_ORCHHIT = PATCH(W_BRASS,  0,  0,    0,    .002f, .25f, 0,  .2f,   .2f, .05f, .5f,   0,   0,    .7f,  0);
static const patch_t P_BRASS   = PATCH(W_BRASS,  0,  0,    0,    .03f,  .8f,  .8f,.1f,   0,   0,    0,     0,   0,    .45f, 0);
static const patch_t P_REED    = PATCH(W_REED,   0,  0,    0,    .03f,  1.0f, .9f,.08f,  0,   0,    0,     0,   0,    .5f,  0);
static const patch_t P_FLUTE   = PATCH(W_SINE,   1,  .3f,  0,    .05f,  1.0f, .95f,.1f,  .05f,0,    .3f,   0,   0,    .9f,  0);
static const patch_t P_LEADSQ  = PATCH(W_SQUARE, 0,  0,    0,    .005f, 1.0f, .9f,.05f,  0,   0,    0,     0,   0,    .38f, 0);
static const patch_t P_LEADSAW = PATCH(W_SAW,    0,  0,    0,    .005f, 1.0f, .9f,.05f,  0,   0,    0,     0,   0,    .38f, 0);
static const patch_t P_PAD     = PATCH(W_TRI,    2,  .4f,  0,    .25f,  1.0f, .9f,.6f,   0,   0,    0,     0,   0,    .5f,  0);
static const patch_t P_FX      = PATCH(W_TRI,    0,  0,    0,    .05f,  1.0f, .6f,.6f,   0,   0,    0,     0,   0,    .5f,  0);
static const patch_t P_PLUCK   = PATCH(W_SINE,   1,  2.0f, .15f, .001f, .5f,  0,  .15f,  0,   0,    0,     0,   0,    .8f,  0);
static const patch_t P_KALIMBA = PATCH(W_SINE,   5,  1.0f, .03f, .001f, .4f,  0,  .1f,   0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_STEEL   = PATCH(W_SINE,   2,  1.0f, .2f,  .001f, .5f,  0,  .2f,   0,   0,    0,     0,   0,    .9f,  0);
static const patch_t P_WOODBLK = PATCH(W_SINE,   2.5f,.7f, .02f, .001f, .05f, 0,  .03f,  0,   0,    0,     0,   0,    1.0f, 0);
static const patch_t P_TAIKO   = PATCH(W_SINE,   0,  0,    0,    .001f, .35f, 0,  .2f,   .4f, .03f, .4f,   2.0f,.03f, .7f  , 0);
static const patch_t P_MELOTOM = PATCH(W_SINE,   0,  0,    0,    .001f, .3f,  0,  .15f,  .1f, .02f, .4f,   1.6f,.06f, .7f  , 0);
static const patch_t P_SYNDRUM = PATCH(W_TRI,    0,  0,    0,    .001f, .3f,  0,  .15f,  0,   0,    0,     2.5f,.08f, .7f  , 0);
static const patch_t P_REVCYM  = PATCH(W_NONE,   0,  0,    0,    1.2f,  9.0f, 1,  .05f,  1,   0,    -.5f,  0,   0, 1.4f , 0);
static const patch_t P_FRET    = PATCH(W_NONE,   0,  0,    0,    .01f,  .08f, 0,  .05f,  .8f, 0,    .5f,   0,   0, .7f  ,  0);
static const patch_t P_BREATH  = PATCH(W_NONE,   0,  0,    0,    .05f,  1.0f, .7f,.1f,   1,   0,    .2f,   0,   0,    .4f,  0);
static const patch_t P_SEASHORE= PATCH(W_NONE,   0,  0,    0,    .15f,  2.0f, .7f,1.0f,  1,   0,    .15f,  0,   0, 1.4f ,  0);
static const patch_t P_BIRD    = PATCH(W_SINE,   2,  .6f,  0,    .01f,  1.0f, .8f,.1f,   0,   0,    0,     0,   0,    .6f,  0);
static const patch_t P_PHONE   = PATCH(W_SQUARE, 0,  0,    0,    .002f, 1.0f, 1,  .02f,  0,   0,    0,     0,   0,    .3f,  0);
static const patch_t P_HELI    = PATCH(W_NONE,   0,  0,    0,    .3f,   1.0f, 1,  .3f,   1,   0,    .1f,   0,   0,    .6f,  0);
static const patch_t P_APPLAUSE= PATCH(W_NONE,   0,  0,    0,    .2f,   1.0f, .9f,.5f,   1,   0,    .6f,   0,   0,    .4f,  0);
static const patch_t P_GUNSHOT = PATCH(W_NONE,   0,  0,    0,    .001f, .25f, 0,  .1f,   1,   0,    .5f,   0,   0,    1.2f, 0);
static const patch_t P_TONE    = PATCH(W_PULSE,  0,  0,    0,    .002f, 1.0f, 1,  .01f,  0,   0,    0,     0,   0,    .6f,  0);

/* Drum kit (channel 10). W_NONE + noise_decay = pure noise hits; the tiny main decay just
 * retires the (silent) tone envelope. */
static const patch_t D_KICK    = PATCH(W_SINE,   0,  0,    0,    .001f, .25f, 0,  .05f,  .15f,.01f, .5f,   3.0f,.025f, 1.4f , 55);
static const patch_t D_SNARE   = PATCH(W_TRI,    0,  0,    0,    .001f, .06f, 0,  .05f,  .9f, .13f, .6f,   1.3f,.02f, 1.3f, 190);
static const patch_t D_STICK   = PATCH(W_TRI,    0,  0,    0,    .001f, .03f, 0,  .02f,  .4f, .02f, .5f,   0,   0,    .8f,  800);
static const patch_t D_CLAP    = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .1f,  .5f,   0,   0,    1.0f, 0);
static const patch_t D_HAT_C   = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .035f,-.6f,  0,   0,    .7f,  0);
static const patch_t D_HAT_P   = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .06f, -.6f,  0,   0,    .6f,  0);
static const patch_t D_HAT_O   = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .3f,  -.6f,  0,   0,    .6f,  0);
static const patch_t D_CRASH   = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   1.0f, -.4f,  0,   0,    .7f,  0);
static const patch_t D_SPLASH  = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .5f,  -.5f,  0,   0,    .6f,  0);
static const patch_t D_RIDE    = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, .6f, .7f,  -.7f,  0,   0,    .6f,  0);
static const patch_t D_TOM     = PATCH(W_SINE,   0,  0,    0,    .001f, .3f,  0,  .1f,   .25f,.03f, .4f,   1.5f,.06f, .9f  , 0);
static const patch_t D_CONGA   = PATCH(W_SINE,   0,  0,    0,    .001f, .15f, 0,  .05f,  .1f, .01f, .5f,   1.3f,.02f, 1.2f, 0);
static const patch_t D_MUTECGA = PATCH(W_SINE,   0,  0,    0,    .001f, .07f, 0,  .03f,  .1f, .01f, .5f,   1.3f,.02f, 1.2f, 0);
static const patch_t D_TAMB    = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .12f, -.5f,  0,   0,    .6f,  0);
static const patch_t D_SHAKER  = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .05f, -.5f,  0,   0,    .5f,  0);
static const patch_t D_GUIRO   = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .15f, .4f,   0,   0,    .4f,  0);
static const patch_t D_COWBELL = PATCH(W_SQUARE, 1.5f,1.0f,.1f,  .001f, .2f,  0,  .05f,  0,   0,    0,     0,   0,    .5f,  560);
static const patch_t D_CLAVES  = PATCH(W_SINE,   0,  0,    0,    .001f, .04f, 0,  .02f,  0,   0,    0,     0,   0,    .8f,  2500);
static const patch_t D_WOODBLK = PATCH(W_SINE,   2.5f,.7f, .02f, .001f, .05f, 0,  .03f,  0,   0,    0,     0,   0,    .9f,  0);
static const patch_t D_AGOGO   = PATCH(W_SINE,   2.6f,.8f, .1f,  .001f, .3f,  0,  .1f,   0,   0,    0,     0,   0,    .6f,  0);
static const patch_t D_TRI_M   = PATCH(W_SINE,   2.7f,.6f, .05f, .001f, .1f,  0,  .05f,  0,   0,    0,     0,   0,    .45f, 4200);
static const patch_t D_TRI_O   = PATCH(W_SINE,   2.7f,.6f, .3f,  .001f, .9f,  0,  .3f,   0,   0,    0,     0,   0,    .45f, 4200);
static const patch_t D_WHISTLE = PATCH(W_SINE,   0,  0,    0,    .01f,  .3f,  0,  .1f,   0,   0,    0,     0,   0,    .5f,  0);
static const patch_t D_CUICA   = PATCH(W_SINE,   0,  0,    0,    .005f, .15f, 0,  .05f,  0,   0,    0,     1.5f,.05f, .7f,  0);
static const patch_t D_DEFAULT = PATCH(W_NONE,   0,  0,    0,    .001f, .005f,0,  .005f, 1,   .1f,  .3f,   0,   0,    .6f,  0);

static const patch_t *program_patch(int prog)
{
    switch (prog) {
    case 0: case 1: case 3:                     return &P_PIANO;
    case 2: case 4: case 5:                     return &P_EPIANO;
    case 6: case 7:                             return &P_HARPSI;
    case 8: case 9:                             return &P_GLOCK;
    case 10:                                    return &P_MUSICBOX;
    case 11:                                    return &P_VIBES;
    case 12:                                    return &P_MARIMBA;
    case 13:                                    return &P_XYLO;
    case 14: case 112: case 113:                return &P_BELLS;
    case 15:                                    return &P_PLUCK;
    case 21: case 22: case 23:                  return &P_ACCORD;
    case 24: case 25:                           return &P_GUITAR;
    case 26: case 27: case 28:                  return &P_EGUITAR;
    case 29: case 30: case 31: case 84:         return &P_DIST;
    case 38: case 39:                           return &P_SYNBASS;
    case 45:                                    return &P_PIZZ;
    case 46:                                    return &P_HARP;
    case 47:                                    return &P_TIMPANI;
    case 52: case 53: case 54: case 85:         return &P_CHOIR;
    case 55:                                    return &P_ORCHHIT;
    case 80:                                    return &P_LEADSQ;
    case 81: case 86: case 87:                  return &P_LEADSAW;
    case 82: case 83:                           return &P_FLUTE;
    case 104: case 105: case 106: case 107:     return &P_PLUCK;
    case 108:                                   return &P_KALIMBA;
    case 109:                                   return &P_ACCORD;
    case 110:                                   return &P_STRINGS;
    case 111:                                   return &P_REED;
    case 114:                                   return &P_STEEL;
    case 115:                                   return &P_WOODBLK;
    case 116:                                   return &P_TAIKO;
    case 117:                                   return &P_MELOTOM;
    case 118:                                   return &P_SYNDRUM;
    case 119:                                   return &P_REVCYM;
    case 120:                                   return &P_FRET;
    case 121:                                   return &P_BREATH;
    case 122:                                   return &P_SEASHORE;
    case 123:                                   return &P_BIRD;
    case 124:                                   return &P_PHONE;
    case 125:                                   return &P_HELI;
    case 126:                                   return &P_APPLAUSE;
    case 127:                                   return &P_GUNSHOT;
    }
    switch (prog >> 3) {                        /* remaining programs by GM family */
    case 2:  return &P_ORGAN;
    case 4:  return &P_BASS;
    case 5:  case 6: return &P_STRINGS;
    case 7:  return &P_BRASS;
    case 8:  return &P_REED;
    case 9:  return &P_FLUTE;
    case 10: return &P_LEADSQ;
    case 11: return &P_PAD;
    case 12: return &P_FX;
    default: return &P_PIANO;
    }
}

static const patch_t *drum_patch(int note, float *hz)
{
    *hz = 0;
    switch (note) {
    case 35: case 36:   return &D_KICK;
    case 37:            return &D_STICK;
    case 38: case 40:   return &D_SNARE;
    case 39:            return &D_CLAP;
    case 41: *hz = 80;  return &D_TOM;
    case 43: *hz = 95;  return &D_TOM;
    case 45: *hz = 110; return &D_TOM;
    case 47: *hz = 130; return &D_TOM;
    case 48: *hz = 155; return &D_TOM;
    case 50: *hz = 180; return &D_TOM;
    case 42:            return &D_HAT_C;
    case 44:            return &D_HAT_P;
    case 46:            return &D_HAT_O;
    case 49: case 52: case 57: return &D_CRASH;
    case 55:            return &D_SPLASH;
    case 51: case 53: case 59: return &D_RIDE;
    case 54:            return &D_TAMB;
    case 56:            return &D_COWBELL;
    case 58:            return &D_GUIRO;
    case 60: *hz = 420; return &D_CONGA;
    case 61: *hz = 320; return &D_CONGA;
    case 62: *hz = 300; return &D_MUTECGA;
    case 63: *hz = 280; return &D_CONGA;
    case 64: *hz = 210; return &D_CONGA;
    case 65: *hz = 380; return &D_CONGA;
    case 66: *hz = 300; return &D_CONGA;
    case 67: *hz = 900; return &D_AGOGO;
    case 68: *hz = 700; return &D_AGOGO;
    case 69: case 70: case 82: return &D_SHAKER;
    case 71: *hz = 2200; return &D_WHISTLE;
    case 72: *hz = 1900; return &D_WHISTLE;
    case 73: case 74:   return &D_GUIRO;
    case 75:            return &D_CLAVES;
    case 76: *hz = 900; return &D_WOODBLK;
    case 77: *hz = 700; return &D_WOODBLK;
    case 78: *hz = 600; return &D_CUICA;
    case 79: *hz = 400; return &D_CUICA;
    case 80:            return &D_TRI_M;
    case 81:            return &D_TRI_O;
    case 83:            return &D_TAMB;
    case 86: *hz = 90;  return &D_TOM;
    case 87: *hz = 70;  return &D_TOM;
    default:
        if (note < 35) return &D_KICK;
        return &D_DEFAULT;
    }
}

/* ------------------------------------------------------------------------------------------ */
/* Voices                                                                                      */
typedef struct {
    uint8_t  active, player, ch, note, stage, sustained;   /* stage: 0 attack, 1 decay/sustain, 2 release */
    uint32_t age;
    const patch_t *pt;
    const int16_t *wave;
    uint32_t phase, mphase, rng;
    float base_inc;                                          /* Hz * 2^32 / SR */
    float env, atk_inc, dec_mul, sus, rel_mul;
    float fm_idx, fm_mul;
    float sweep_cur, sweep_mul;
    float noise_env, noise_mul, lp, color;
    uint8_t hp;
    float vel_gain;
    int32_t remaining;                                       /* samples until auto note-off; <0 none */
} voice_t;

typedef struct {
    uint8_t program, vol, expr, sustain;
    float gain, bend_mul;
} chan_t;

typedef struct {
    const uint8_t *start, *p, *end;
    uint32_t next_tick;
    uint8_t rs, done;
} track_t;

enum { K_NONE, K_MIDI, K_WAV };

typedef struct {
    uint8_t  used, kind;
    volatile uint8_t playing;
    uint8_t  at_end;
    volatile uint32_t eom;
    uint8_t *data;                                           /* owned copy (MIDI) or decoded PCM (WAV) */
    int      loops, loops_left;
    float    vol;
    uint64_t pos;                                            /* samples into the current pass */
    int64_t  dur_us;
    /* MIDI */
    int ntrk;
    track_t trk[MAX_TRK];
    uint32_t division, tempo;
    double tick, ticks_per_sample;
    chan_t ch[16];
    /* WAV: 16-bit signed interleaved */
    const int16_t *pcm;
    uint32_t frames, rate;
    int channels;
    uint64_t wpos, wstep;                                    /* 32.32 frame position / step */
} player_t;

static voice_t   s_voice[MAX_VOICES];
EXT_RAM_BSS_ATTR static player_t  s_pl[J2ME_AUDIO_MAX_PLAYERS];
static uint32_t  s_age;
static volatile int s_serial;
static SemaphoreHandle_t s_mtx;
static bool      s_inited, s_hw;

#define LOCK()   xSemaphoreTake(s_mtx, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(s_mtx)

static inline float tc_mul(float seconds, int samples)       /* exp decay multiplier over `samples` */
{
    if (seconds <= 0) return 1.0f;
    return expf(-(float)samples / (seconds * SR));
}

static voice_t *alloc_voice(void)
{
    voice_t *best = NULL;
    float bestScore = 1e9f;
    for (int i = 0; i < MAX_VOICES; i++) {
        voice_t *v = &s_voice[i];
        if (!v->active) return v;
        /* steal: quietest releasing voice first, then the oldest */
        float score = (v->stage == 2 ? 0.0f : 2.0f) + v->env + (float)(s_age - v->age) * -1e-6f;
        if (score < bestScore) { bestScore = score; best = v; }
    }
    return best;
}

static void voice_release(voice_t *v, bool force)
{
    v->stage = 2;
    v->sustained = 0;
    if (force) {
        v->rel_mul = tc_mul(0.01f, 1);
        v->noise_mul = tc_mul(0.01f, SLICE);
    }
}

static void voice_start(voice_t *v, const patch_t *pt, int player, int ch, int note, float hz, float vel_gain)
{
    memset(v, 0, sizeof *v);
    v->active = 1;
    v->player = (uint8_t)player;
    v->ch = (uint8_t)ch;
    v->note = (uint8_t)note;
    v->age = ++s_age;
    v->pt = pt;
    v->wave = pt->wave == W_NONE ? NULL : s_wave[pt->wave];
    v->base_inc = hz * PHASE_SCALE / SR;
    /* Melodic noise instruments (seashore, reverse cymbal...) are samples on a real phone: a
     * higher note plays them faster and brighter. Mimic that with key-tracked times/colour. */
    float kt = 1.0f;
    if (pt->wave == W_NONE && ch != 9 && pt->fixed_hz <= 0) {
        kt = powf(2.0f, (60 - note) / 12.0f);
        if (kt < 0.0625f) kt = 0.0625f; else if (kt > 4.0f) kt = 4.0f;
    }
    float att = pt->attack * kt, dec = pt->decay * kt, rel = pt->release * kt;
    v->atk_inc = 1.0f / ((att > 0.001f ? att : 0.001f) * SR);
    v->dec_mul = tc_mul(dec > 0.001f ? dec : 0.001f, 1);
    v->sus = pt->sustain;
    v->rel_mul = tc_mul(rel > 0.005f ? rel : 0.005f, 1);
    v->hp = pt->noise_color < 0;
    v->color = v->hp ? -pt->noise_color : pt->noise_color;
    if (v->color <= 0) v->color = 1.0f;
    v->color /= kt;
    if (v->color > 1.0f) v->color = 1.0f;
    v->fm_idx = pt->fm_index;
    v->fm_mul = tc_mul(pt->fm_decay, SLICE);
    v->sweep_cur = pt->sweep > 1.0f ? pt->sweep - 1.0f : 0.0f;
    v->sweep_mul = tc_mul(pt->sweep_time > 0.001f ? pt->sweep_time : 0.001f, SLICE);
    v->noise_env = 1.0f;
    v->noise_mul = tc_mul(pt->noise_decay, SLICE);
    v->rng = 0x9E3779B9u ^ (v->age * 2654435761u);
    v->vel_gain = vel_gain;
    v->remaining = -1;
}

/* Render one slice of one voice into out[0..n). Returns false when the voice has finished. */
static bool voice_render(voice_t *v, float *out, int n)
{
    const patch_t *pt = v->pt;
    float bend = 1.0f, g = v->vel_gain * pt->gain * MASTER;
    if (v->player) {
        player_t *pl = &s_pl[v->player - 1];
        chan_t *c = &pl->ch[v->ch];
        bend = c->bend_mul;
        g *= c->gain * pl->vol;
    }
    float f = v->base_inc * bend * (1.0f + v->sweep_cur);
    if (f > 2.1e9f) f = 2.1e9f;
    v->sweep_cur *= v->sweep_mul;
    uint32_t inc = (uint32_t)f;
    bool fm = pt->fm_ratio > 0 && v->fm_idx > 0.001f;
    float mf = f * pt->fm_ratio;
    if (mf > 2.1e9f) mf = 2.1e9f;
    uint32_t minc = fm ? (uint32_t)mf : 0;
    float fmscale = v->fm_idx * FM_SCALE * (1.0f / 32768.0f);
    v->fm_idx *= v->fm_mul;

    bool noise = pt->noise > 0;
    float nfix = (noise && pt->noise_decay > 0) ? pt->noise * v->noise_env : 0.0f;
    float nfollow = (noise && pt->noise_decay <= 0) ? pt->noise : 0.0f;
    float color = v->color;
    bool hp = v->hp;
    v->noise_env *= v->noise_mul;

    const int16_t *w = v->wave, *sine = s_wave[W_SINE];
    float env = v->env;
    uint32_t phase = v->phase, mphase = v->mphase, rng = v->rng;
    float lp = v->lp;
    const float k = 1.0f / 32768.0f;
    for (int i = 0; i < n; i++) {
        if (v->stage == 0) { env += v->atk_inc; if (env >= 1.0f) { env = 1.0f; v->stage = 1; } }
        else if (v->stage == 1) env = v->sus + (env - v->sus) * v->dec_mul;
        else env *= v->rel_mul;

        float s = 0;
        if (w) {
            uint32_t ph = phase;
            if (fm) { ph += (uint32_t)(int32_t)((float)sine[mphase >> TBL_SHIFT] * fmscale); mphase += minc; }
            s = (float)w[ph >> TBL_SHIFT] * k * env;
            phase += inc;
        }
        if (noise) {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            float wn = (float)(int32_t)rng * (1.0f / 2147483648.0f);
            lp += color * (wn - lp);
            float nv = hp ? wn - lp : lp;
            s += nv * (nfix + nfollow * env);
        }
        out[i] += s * g;
    }
    v->env = env; v->phase = phase; v->mphase = mphase; v->rng = rng; v->lp = lp;

    if (v->remaining >= 0) {
        v->remaining -= n;
        if (v->remaining <= 0 && v->stage < 2) voice_release(v, false);
    }
    bool toneDone = (w == NULL) || ((v->stage == 2 || v->sus <= 0.0f) && v->stage != 0 && env < ENV_OFF);
    bool noiseDone = !noise || (pt->noise_decay > 0 ? v->noise_env < ENV_OFF
                                                    : ((v->stage == 2 || v->sus <= 0.0f) && v->stage != 0 && env < ENV_OFF));
    return !(toneDone && noiseDone);
}

static void release_player_voices(int h, bool force)
{
    for (int i = 0; i < MAX_VOICES; i++)
        if (s_voice[i].active && s_voice[i].player == h) voice_release(&s_voice[i], force);
}

/* ------------------------------------------------------------------------------------------ */
/* MIDI sequencer                                                                              */
static uint32_t read_vlq(const uint8_t **pp, const uint8_t *end)
{
    uint32_t v = 0;
    const uint8_t *p = *pp;
    for (int i = 0; i < 4 && p < end; i++) {
        uint8_t c = *p++;
        v = (v << 7) | (c & 0x7F);
        if (!(c & 0x80)) break;
    }
    *pp = p;
    return v;
}

static void chan_update_gain(chan_t *c)
{
    float v = c->vol / 127.0f, e = c->expr / 127.0f;
    c->gain = v * v * e * e;
}

static void chan_reset(chan_t *c)
{
    c->program = 0; c->vol = 100; c->expr = 127; c->sustain = 0; c->bend_mul = 1.0f;
    chan_update_gain(c);
}

static void midi_set_tempo(player_t *pl, uint32_t tempo)
{
    if (tempo == 0) tempo = 500000;
    pl->tempo = tempo;
    pl->ticks_per_sample = (double)pl->division * 1e6 / ((double)tempo * SR);
}

static void midi_rewind(player_t *pl)
{
    for (int i = 0; i < pl->ntrk; i++) {
        track_t *t = &pl->trk[i];
        t->p = t->start; t->rs = 0; t->done = 0; t->next_tick = 0;
        if (t->p >= t->end) t->done = 1;
        else t->next_tick = read_vlq(&t->p, t->end);
    }
    midi_set_tempo(pl, 500000);
    pl->tick = 0;
    pl->pos = 0;
    for (int c = 0; c < 16; c++) chan_reset(&pl->ch[c]);
}

static void note_off(int h, int ch, int note)
{
    player_t *pl = &s_pl[h - 1];
    for (int i = 0; i < MAX_VOICES; i++) {
        voice_t *v = &s_voice[i];
        if (v->active && v->player == h && v->ch == ch && v->note == note && v->stage < 2) {
            if (ch == 9) continue;                          /* drums ring out on their own */
            if (pl->ch[ch].sustain) v->sustained = 1;
            else voice_release(v, false);
        }
    }
}

static void note_on(int h, int ch, int note, int vel)
{
    player_t *pl = &s_pl[h - 1];
    const patch_t *pt;
    float hz;
    if (ch == 9) {
        pt = drum_patch(note, &hz);
        if (hz <= 0) hz = pt->fixed_hz > 0 ? pt->fixed_hz : 200.0f;
        if (note == 42 || note == 44)                        /* closed / pedal hat chokes the open hat */
            for (int i = 0; i < MAX_VOICES; i++)
                if (s_voice[i].active && s_voice[i].player == h && s_voice[i].ch == 9 && s_voice[i].note == 46)
                    voice_release(&s_voice[i], true);
    } else {
        pt = program_patch(pl->ch[ch].program);
        hz = pt->fixed_hz > 0 ? pt->fixed_hz : s_note_hz[note & 127];
    }
    /* retrigger of the same key: let the old one fade */
    for (int i = 0; i < MAX_VOICES; i++) {
        voice_t *v = &s_voice[i];
        if (v->active && v->player == h && v->ch == ch && v->note == note && v->stage < 2) voice_release(v, ch == 9);
    }
    float vg = vel / 127.0f;
    voice_start(alloc_voice(), pt, h, ch, note, hz, vg * vg);
}

static void midi_cc(int h, int ch, int cc, int val)
{
    chan_t *c = &s_pl[h - 1].ch[ch];
    switch (cc) {
    case 7:  c->vol = (uint8_t)val; chan_update_gain(c); break;
    case 11: c->expr = (uint8_t)val; chan_update_gain(c); break;
    case 64:
        c->sustain = val >= 64;
        if (!c->sustain)
            for (int i = 0; i < MAX_VOICES; i++) {
                voice_t *v = &s_voice[i];
                if (v->active && v->player == h && v->ch == ch && v->sustained) voice_release(v, false);
            }
        break;
    case 120: case 123:
        for (int i = 0; i < MAX_VOICES; i++) {
            voice_t *v = &s_voice[i];
            if (v->active && v->player == h && v->ch == ch) voice_release(v, cc == 120);
        }
        break;
    case 121: c->expr = 127; c->sustain = 0; c->bend_mul = 1.0f; chan_update_gain(c); break;
    default: break;
    }
}

/* Process the event at t->p, then read the following delta-time. `silent` skips notes (seek). */
static void midi_event(int h, track_t *t, bool silent)
{
    player_t *pl = &s_pl[h - 1];
    const uint8_t *p = t->p, *e = t->end;
    if (p >= e) { t->done = 1; return; }
    uint8_t st = *p;
    if (st & 0x80) p++;
    else if (t->rs & 0x80) st = t->rs;
    else { t->done = 1; return; }

    if (st == 0xFF) {
        uint8_t ty = p < e ? *p++ : 0;
        uint32_t l = read_vlq(&p, e);
        if (l > (uint32_t)(e - p)) l = (uint32_t)(e - p);
        if (ty == 0x51 && l >= 3) midi_set_tempo(pl, ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]);
        if (ty == 0x2F) { t->done = 1; t->p = e; return; }
        p += l;
    } else if (st == 0xF0 || st == 0xF7) {
        uint32_t l = read_vlq(&p, e);
        if (l > (uint32_t)(e - p)) l = (uint32_t)(e - p);
        p += l;
    } else if (st >= 0xF1) {
        if (st == 0xF2) p += 2; else if (st == 0xF1 || st == 0xF3) p += 1;
    } else {
        t->rs = st;
        int ch = st & 15, type = st >> 4;
        int a = p < e ? *p++ : 0, b = 0;
        if (type != 0xC && type != 0xD) b = p < e ? *p++ : 0;
        switch (type) {
        case 0x8: if (!silent) note_off(h, ch, a); break;
        case 0x9: if (!silent) { if (b) note_on(h, ch, a, b); else note_off(h, ch, a); } break;
        case 0xB: midi_cc(h, ch, a, b); break;
        case 0xC: pl->ch[ch].program = (uint8_t)a; break;
        case 0xE: pl->ch[ch].bend_mul = powf(2.0f, (float)(((b << 7) | a) - 8192) / 8192.0f * (2.0f / 12.0f)); break;
        default: break;
        }
    }
    if (p > e) p = e;
    t->p = p;
    if (p >= e) t->done = 1;
    else t->next_tick += read_vlq(&t->p, e);
}

static track_t *midi_next(player_t *pl)
{
    track_t *best = NULL;
    for (int i = 0; i < pl->ntrk; i++) {
        track_t *t = &pl->trk[i];
        if (!t->done && (!best || t->next_tick < best->next_tick)) best = t;
    }
    return best;
}

/* Run the sequencer silently up to `target_us` (or to the end if <0). Returns the time reached. */
static int64_t midi_fast_forward(int h, int64_t target_us)
{
    player_t *pl = &s_pl[h - 1];
    double us = 0;
    uint32_t last = 0;
    track_t *t;
    while ((t = midi_next(pl)) != NULL) {
        double dt = (double)(t->next_tick - last) * pl->tempo / pl->division;
        if (target_us >= 0 && us + dt >= (double)target_us) {
            pl->tick = last + ((double)target_us - us) * pl->division / pl->tempo;
            return target_us;
        }
        us += dt;
        last = t->next_tick;
        midi_event(h, t, true);
    }
    pl->tick = last;
    return (int64_t)us;
}

static bool midi_parse(player_t *pl, const uint8_t *d, int len)
{
    if (len < 14 || memcmp(d, "MThd", 4)) return false;
    uint32_t hl = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
    uint16_t ntrk = (uint16_t)((d[10] << 8) | d[11]);
    uint16_t div = (uint16_t)((d[12] << 8) | d[13]);
    if (div & 0x8000) {                                       /* SMPTE: ticks per second = fps * tpf */
        int fps = -(int8_t)(div >> 8), tpf = div & 0xFF;
        pl->division = (uint32_t)(fps * tpf);                 /* with tempo 1 s per "quarter" */
    } else pl->division = div ? div : 480;
    const uint8_t *p = d + 8 + hl, *end = d + len;
    pl->ntrk = 0;
    for (int i = 0; i < ntrk && p + 8 <= end && pl->ntrk < MAX_TRK; i++) {
        uint32_t tl = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7];
        bool isTrk = !memcmp(p, "MTrk", 4);
        p += 8;
        if (tl > (uint32_t)(end - p)) tl = (uint32_t)(end - p);
        if (isTrk) { pl->trk[pl->ntrk].start = p; pl->trk[pl->ntrk].end = p + tl; pl->ntrk++; }
        p += tl;
    }
    return pl->ntrk > 0;
}

/* ------------------------------------------------------------------------------------------ */
/* WAV                                                                                         */
static inline uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static const int16_t ima_step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
    4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767 };
static const int8_t ima_index[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

static inline int16_t ima_nibble(int nib, int *pred, int *idx)
{
    int step = ima_step[*idx], diff = step >> 3;
    if (nib & 1) diff += step >> 2;
    if (nib & 2) diff += step >> 1;
    if (nib & 4) diff += step;
    if (nib & 8) diff = -diff;
    int v = *pred + diff;
    if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
    *pred = v;
    *idx += ima_index[nib];
    if (*idx < 0) *idx = 0; else if (*idx > 88) *idx = 88;
    return (int16_t)v;
}

/* Decodes PCM8/PCM16/IMA-ADPCM into a malloc'd int16 interleaved buffer. */
static bool wav_parse(player_t *pl, const uint8_t *d, int len)
{
    if (len < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return false;
    int fmt = 0, ch = 0, bits = 0, align = 0;
    uint32_t rate = 0;
    const uint8_t *data = NULL;
    uint32_t dlen = 0;
    const uint8_t *p = d + 12, *end = d + len;
    while (p + 8 <= end) {
        uint32_t cl = le32(p + 4);
        const uint8_t *c = p + 8;
        if (cl > (uint32_t)(end - c)) cl = (uint32_t)(end - c);
        if (!memcmp(p, "fmt ", 4) && cl >= 16) {
            fmt = le16(c); ch = le16(c + 2); rate = le32(c + 4); align = le16(c + 12); bits = le16(c + 14);
        } else if (!memcmp(p, "data", 4)) { data = c; dlen = cl; }
        p = c + cl + (cl & 1);
    }
    if (!data || ch < 1 || ch > 2 || rate < 1000 || rate > 96000) return false;

    int16_t *out = NULL;
    uint32_t frames = 0;
    if (fmt == 1 && (bits == 8 || bits == 16)) {
        frames = dlen / (uint32_t)(ch * bits / 8);
        out = (int16_t *)malloc((size_t)frames * ch * 2 + 2);
        if (!out) return false;
        for (uint32_t i = 0; i < frames * ch; i++)
            out[i] = bits == 8 ? (int16_t)((data[i] - 128) << 8) : (int16_t)le16(data + 2 * i);
    } else if (fmt == 0x11 && bits == 4 && align > 4 * ch) {
        uint32_t spb = (uint32_t)(align - 4 * ch) * 2 / ch + 1;   /* samples per block per channel */
        uint32_t blocks = dlen / align;
        frames = blocks * spb;
        out = (int16_t *)malloc((size_t)frames * ch * 2 + 2);
        if (!out) return false;
        for (uint32_t b = 0; b < blocks; b++) {
            const uint8_t *blk = data + b * align;
            int16_t *o = out + (size_t)b * spb * ch;
            int pred[2], idx[2];
            for (int c = 0; c < ch; c++) {
                pred[c] = (int16_t)le16(blk + 4 * c);
                idx[c] = blk[4 * c + 2] > 88 ? 88 : blk[4 * c + 2];
                o[c] = (int16_t)pred[c];
            }
            const uint8_t *q = blk + 4 * ch;
            if (ch == 1) {
                for (uint32_t s = 1; s < spb; s += 2, q++) {
                    o[s] = ima_nibble(*q & 15, &pred[0], &idx[0]);
                    if (s + 1 < spb) o[s + 1] = ima_nibble(*q >> 4, &pred[0], &idx[0]);
                }
            } else {                                          /* stereo: 4 bytes (8 samples) per channel, interleaved */
                for (uint32_t s = 1; s < spb; s += 8) {
                    for (int c = 0; c < 2; c++, q += 4)
                        for (int k = 0; k < 8; k++) {
                            int16_t v = ima_nibble((q[k >> 1] >> ((k & 1) * 4)) & 15, &pred[c], &idx[c]);
                            if (s + k < spb) o[(s + k) * 2 + c] = v;
                        }
                }
            }
        }
    } else return false;

    pl->data = (uint8_t *)out;
    pl->pcm = out;
    pl->frames = frames;
    pl->channels = ch;
    pl->rate = rate;
    pl->wstep = ((uint64_t)rate << 32) / SR;
    pl->wpos = 0;
    pl->dur_us = (int64_t)frames * 1000000 / rate;
    return frames > 1;
}

static void wav_render(player_t *pl, float *out, int n, int h);

/* ------------------------------------------------------------------------------------------ */
/* Player life cycle (call with the lock held)                                                 */
static void pass_end(int h)
{
    player_t *pl = &s_pl[h - 1];
    if (pl->loops_left < 0 || pl->loops_left > 1) {             /* loop: rewind, keep playing */
        if (pl->loops_left > 1) pl->loops_left--;
        release_player_voices(h, false);
        if (pl->kind == K_MIDI) midi_rewind(pl); else { pl->wpos = 0; pl->pos = 0; }
        return;
    }
    pl->playing = 0;
    pl->at_end = 1;
    release_player_voices(h, false);
    pl->eom++;
    s_serial++;
}

static void player_rewind(player_t *pl)
{
    if (pl->kind == K_MIDI) midi_rewind(pl);
    else { pl->wpos = 0; pl->pos = 0; }
    pl->at_end = 0;
    pl->loops_left = pl->loops;
}

static void player_tick(int h, float *mix, int n)
{
    player_t *pl = &s_pl[h - 1];
    if (pl->kind == K_WAV) { wav_render(pl, mix, n, h); return; }
    track_t *t;
    int guard = 0;
    while ((t = midi_next(pl)) != NULL && t->next_tick <= pl->tick && guard++ < 4096) midi_event(h, t, false);
    if (midi_next(pl) == NULL) { pass_end(h); return; }
    pl->tick += n * pl->ticks_per_sample;
    pl->pos += n;
}

static void wav_render(player_t *pl, float *out, int n, int h)
{
    float g = pl->vol * 0.9f * (1.0f / 32768.0f);
    for (int i = 0; i < n; i++) {
        uint32_t idx = (uint32_t)(pl->wpos >> 32);
        if (idx + 1 >= pl->frames) { pass_end(h); if (!pl->playing) return; idx = 0; }
        float fr = (float)(uint32_t)pl->wpos * (1.0f / 4294967296.0f);
        float a, b;
        if (pl->channels == 2) {
            a = 0.5f * ((float)pl->pcm[2 * idx] + pl->pcm[2 * idx + 1]);
            b = 0.5f * ((float)pl->pcm[2 * idx + 2] + pl->pcm[2 * idx + 3]);
        } else { a = pl->pcm[idx]; b = pl->pcm[idx + 1]; }
        out[i] += (a + (b - a) * fr) * g;
        pl->wpos += pl->wstep;
    }
    pl->pos += n;
}

/* ------------------------------------------------------------------------------------------ */
/* Mixer task                                                                                  */
static inline int16_t limit(float x)
{
    float a = fabsf(x);
    if (a > 0.75f) {                                         /* soft knee above -2.5 dBFS */
        float y = 0.75f + 0.25f * tanhf((a - 0.75f) * 4.0f);
        x = x < 0 ? -y : y;
    }
    int v = (int)(x * 32767.0f);
    if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
    return (int16_t)v;
}

static void audio_task(void *arg)
{
    static float mix[BLOCK];
    static int16_t out[BLOCK * 2];
    (void)arg;
    for (;;) {
        memset(mix, 0, sizeof mix);
        for (int off = 0; off < BLOCK; off += SLICE) {
            LOCK();
            for (int h = 1; h <= J2ME_AUDIO_MAX_PLAYERS; h++)
                if (s_pl[h - 1].used && s_pl[h - 1].playing) player_tick(h, mix + off, SLICE);
            for (int i = 0; i < MAX_VOICES; i++)
                if (s_voice[i].active && !voice_render(&s_voice[i], mix + off, SLICE)) s_voice[i].active = 0;
            UNLOCK();
        }
        for (int i = 0; i < BLOCK; i++) out[2 * i] = out[2 * i + 1] = limit(mix[i]);
        if (s_hw) audio_hw_write(out, BLOCK);
        else vTaskDelay(pdMS_TO_TICKS(BLOCK * 1000 / SR));
    }
}

/* ------------------------------------------------------------------------------------------ */
/* Public API                                                                                  */
bool j2me_audio_init(void)
{
    if (s_inited) return true;
    s_mtx = xSemaphoreCreateMutex();
    if (!s_mtx) return false;
    build_tables();
    s_hw = audio_hw_init(SR);
    j2me_audio_log(s_hw ? "[audio] output up (32 kHz)\n" : "[audio] no audio hardware - silent timing only\n");
    s_inited = true;
    /* core 0, above the Java threads (prio 1) and the touch task (prio 5, core 1) */
    if (xTaskCreatePinnedToCore(audio_task, "j2me_audio", 6144, NULL, 6, NULL, 1) != pdPASS) {
        j2me_audio_log("[audio] task create FAILED\n");
        return false;
    }
    return true;
}

bool j2me_audio_has_output(void) { return s_hw; }

static player_t *get(int h) { return (h >= 1 && h <= J2ME_AUDIO_MAX_PLAYERS && s_pl[h - 1].used) ? &s_pl[h - 1] : NULL; }

int j2me_audio_load(const uint8_t *data, int len)
{
    if (!j2me_audio_init() || !data || len <= 0) return -1;
    bool midi = len >= 4 && !memcmp(data, "MThd", 4);
    bool wav = len >= 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WAVE", 4);
    if (!midi && !wav) return -1;

    /* Reserve a slot under the lock, then parse without it: the mixer only touches playing
     * players and their voices, and this one is neither yet (so a long file can't stall audio). */
    LOCK();
    int h = 0;
    for (int i = 0; i < J2ME_AUDIO_MAX_PLAYERS; i++) if (!s_pl[i].used) { h = i + 1; break; }
    if (h) {
        memset(&s_pl[h - 1], 0, sizeof s_pl[0]);
        s_pl[h - 1].used = 1;
    }
    UNLOCK();
    if (!h) return -2;

    player_t *pl = &s_pl[h - 1];
    pl->vol = 1.0f; pl->loops = pl->loops_left = 1;
    bool ok;
    if (midi) {
        pl->data = (uint8_t *)malloc((size_t)len);
        ok = pl->data != NULL;
        if (ok) {
            memcpy(pl->data, data, (size_t)len);
            ok = midi_parse(pl, pl->data, len);
        }
        if (ok) {
            pl->kind = K_MIDI;
            midi_rewind(pl);
            pl->dur_us = midi_fast_forward(h, -1);
            midi_rewind(pl);
        }
    } else {
        ok = wav_parse(pl, data, len);
        if (ok) pl->kind = K_WAV;
    }
    if (!ok) {
        LOCK();
        free(pl->data);
        memset(pl, 0, sizeof *pl);
        UNLOCK();
        return -1;
    }
    return h;
}

void j2me_audio_start(int h)
{
    LOCK();
    player_t *pl = get(h);
    if (pl && !pl->playing) {
        if (pl->at_end) player_rewind(pl);
        pl->playing = 1;
    }
    UNLOCK();
}

void j2me_audio_stop(int h)
{
    LOCK();
    player_t *pl = get(h);
    if (pl && pl->playing) { pl->playing = 0; release_player_voices(h, false); }
    UNLOCK();
}

void j2me_audio_close(int h)
{
    LOCK();
    player_t *pl = get(h);
    if (pl) {
        for (int i = 0; i < MAX_VOICES; i++) if (s_voice[i].player == h) s_voice[i].active = 0;
        free(pl->data);
        memset(pl, 0, sizeof *pl);
    }
    UNLOCK();
}

void j2me_audio_set_volume(int h, int level)
{
    if (level < 0) level = 0; else if (level > 100) level = 100;
    LOCK();
    player_t *pl = get(h);
    if (pl) { float v = level / 100.0f; pl->vol = v * v; }
    UNLOCK();
}

void j2me_audio_set_loops(int h, int count)
{
    LOCK();
    player_t *pl = get(h);
    if (pl) { pl->loops = count; if (!pl->playing) pl->loops_left = count; }
    UNLOCK();
}

int64_t j2me_audio_get_time_us(int h)
{
    player_t *pl = get(h);
    if (!pl) return -1;
    if (pl->at_end) return pl->dur_us;
    return (int64_t)(pl->pos * 1000000ULL / SR);
}

int64_t j2me_audio_set_time_us(int h, int64_t us)
{
    LOCK();
    player_t *pl = get(h);
    int64_t r = -1;
    if (pl) {
        if (us < 0) us = 0;
        if (pl->dur_us > 0 && us > pl->dur_us) us = pl->dur_us;
        release_player_voices(h, true);
        int keep = pl->at_end ? pl->loops : pl->loops_left;
        player_rewind(pl);
        pl->loops_left = keep;
        if (pl->kind == K_MIDI) r = midi_fast_forward(h, us);
        else { pl->wpos = ((uint64_t)us * pl->rate / 1000000ULL) << 32; r = us; }
        pl->pos = (uint64_t)r * SR / 1000000ULL;
    }
    UNLOCK();
    return r;
}

int64_t j2me_audio_duration_us(int h)
{
    player_t *pl = get(h);
    return pl ? pl->dur_us : -1;
}

int j2me_audio_status(int h)
{
    player_t *pl = get(h);
    if (!pl) return 0;
    return (int)((pl->eom << 1) | (pl->playing ? 1u : 0u));
}

int j2me_audio_event_serial(void) { return s_serial; }

void j2me_audio_tone(int note, int duration_ms, int volume)
{
    if (!j2me_audio_init()) return;
    if (note < 0) note = 0; else if (note > 127) note = 127;
    if (duration_ms <= 0) return;
    if (volume < 0) volume = 0; else if (volume > 100) volume = 100;
    LOCK();
    voice_t *v = alloc_voice();
    float g = volume / 100.0f;
    voice_start(v, &P_TONE, 0, 0, note, s_note_hz[note], g * g);
    v->remaining = (int32_t)((int64_t)duration_ms * SR / 1000);
    UNLOCK();
}
