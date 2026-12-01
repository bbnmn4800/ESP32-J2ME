#pragma once
/* Deterministic replay: run a game with a virtual clock (33 ms per presented frame), keys from a script
 * (by frame number) and its own empty save directory, and record a checksum of every frame. Two runs of the
 * same game must then draw exactly the same pictures, whatever the JIT, the collector or the timing did:
 * tools/dev/replay.py compares interpreter and compiled runs that way. Console command !replay. */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Take over a replay requested before the restart: "<jit threshold> <frames> <shot frame> key@frame+len ...". */
void j2me_replay_start(const char *script);
bool j2me_replay_on(void);
/* A frame was presented. */
void j2me_replay_frame(const uint8_t *fb, int w, int h);
/* The scripted key for the current frame, or -1. */
int  j2me_replay_key(void);
/* Copy of the requested frame (for !shot), or NULL. */
const uint8_t *j2me_replay_shot(void);
/* Print the frame checksums. */
void j2me_replay_dump(void (*line)(const char *));

#ifdef __cplusplus
}
#endif
