#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>

// Runtime-synthesized sound: night ambience (wind + crickets), UI ticks, the
// GoTo motor, and a log chime. No audio assets shipped — everything is
// generated at startup. All calls no-op safely if audio failed to init.

void audio_init(float volume);          // call after InitWindow
void audio_shutdown(void);
void audio_set_volume(float volume);    // 0..1

// Per-frame: ambience plays while observing; the motor hums while slewing.
void audio_update(bool observing, bool slewing);

void audio_click(void);                 // UI button press
void audio_ding(void);                  // observation logged

#endif
