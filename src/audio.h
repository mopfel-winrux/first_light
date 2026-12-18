#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>

// Runtime-synthesized sound (SPEC 14 B3): a small nocturnal ambience mixer
// (wind / crickets / site hum, plus rare owl and distant-dog one-shots),
// mechanical interaction ticks, a pencil scratch, differentiated stingers,
// and generated ambient music for the menu and the Messier 110 ceremony.
// No audio assets shipped — everything is synthesized at startup. All calls
// no-op safely if audio failed to init. Three volume groups: effects
// (sound_volume, back-compat), ambience (ambience_volume), music
// (music_volume).

void audio_init(float fx_vol, float amb_vol, float mus_vol); // after InitWindow
void audio_shutdown(void);
void audio_set_volume(float v);          // effects volume, 0..1 (back-compat)
void audio_set_ambience_volume(float v); // 0..1
void audio_set_music_volume(float v);    // 0..1

// Per-frame: ambience layers play while observing; the motor hums while
// slewing. Safe to call from both the game and the sandbox.
void audio_update(bool observing, bool slewing);

// Per-frame while in a session: layer gains, all 0..1. wind tracks seeing
// (worse = windier — diegetic), crickets track season and die under cloud,
// hum is the home site's faint mains drone. owl/dog gate + scale the rare
// one-shots (owls for dark skies, the neighbor's dog at home). Without this
// call (sandbox) the layers sit at mild defaults.
void audio_ambience(float wind01, float crickets01, float hum01,
                    float owl01, float dog01);

// Generated music, started/stopped by selection; call once per frame.
typedef enum { AUDIO_MUS_NONE, AUDIO_MUS_MENU, AUDIO_MUS_CEREMONY } AudioMusic;
void audio_music(AudioMusic which);

void audio_click(void);        // UI button press
void audio_ding(void);         // routine observation logged
void audio_focus_tick(void);   // call every frame the focuser moves (throttled)
void audio_nudge_tick(void);   // call on mount nudges (throttled internally)
void audio_log_scratch(void);  // pencil on paper: any committed log

// Stingers — short, quiet, each distinct (SPEC 14 B3):
void audio_sting_first(void);      // first-time log: warm 3-note rise
void audio_sting_best(void);       // best view yet: two-note shimmer
void audio_sting_trace(void);      // constellation learned: rising fifth
void audio_sting_purchase(void);   // shop: soft till pair
void audio_sting_certificate(void);// program/achievement: small fanfare
void audio_sting_firstlight(void); // first light with a new scope: grander
void audio_sting_dawn(void);       // the night is over: two falling notes
void audio_wow(void);              // first-wow: low pad swell + ambience duck

#endif
