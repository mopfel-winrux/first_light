#include "audio.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool inited = false;
static Sound s_amb, s_click, s_ding, s_motor;

static unsigned rng = 22222;
static float frand01(void) {
    rng = rng * 1664525u + 1013904223u;
    return (rng >> 8 & 0xFFFFFF) / 16777216.0f;
}

static Sound make_sound(int frames, int rate, void (*fill)(short *, int, int)) {
    short *buf = calloc(frames, sizeof(short));
    fill(buf, frames, rate);
    Wave w = { (unsigned)frames, (unsigned)rate, 16, 1, buf };
    Sound s = LoadSoundFromWave(w);
    free(buf);
    return s;
}

// Night at the pad: soft wind + two crickets trading chirps.
static void fill_ambience(short *b, int n, int rate) {
    float lp = 0;
    // cricket chirp schedule: bursts of 3 pulses
    for (int i = 0; i < n; i++) {
        float t = (float)i / rate;
        // wind: lowpassed noise, slowly breathing
        float noise = frand01() * 2 - 1;
        lp += 0.02f * (noise - lp);
        float breath = 0.6f + 0.4f * sinf(t * 0.35f);
        float s = lp * 0.30f * breath;
        b[i] = (short)(s * 6500);
    }
    // overlay crickets deterministically
    rng = 777;
    for (int c = 0; c < 2; c++) {
        float freq = c == 0 ? 4200.0f : 3600.0f;
        float at = 0.3f + frand01();
        while (at < (float)n / rate - 0.3f) {
            for (int pulse = 0; pulse < 3; pulse++) {
                float p0 = at + pulse * 0.055f;
                int i0 = (int)(p0 * rate), len = (int)(0.030f * rate);
                for (int k = 0; k < len && i0 + k < n; k++) {
                    float env = sinf(3.14159f * k / len);
                    float v = sinf(2 * 3.14159f * freq * k / rate) * env * 0.16f;
                    int acc = b[i0 + k] + (int)(v * 8000);
                    if (acc > 32000) acc = 32000;
                    if (acc < -32000) acc = -32000;
                    b[i0 + k] = (short)acc;
                }
            }
            at += 0.45f + frand01() * 0.6f;
        }
    }
}

static void fill_click(short *b, int n, int rate) {
    for (int i = 0; i < n; i++) {
        float t = (float)i / rate;
        float env = expf(-t * 90.0f);
        b[i] = (short)(sinf(2 * 3.14159f * 1250 * t) * env * 5200);
    }
}

static void fill_ding(short *b, int n, int rate) {
    for (int i = 0; i < n; i++) {
        float t = (float)i / rate;
        float env = expf(-t * 6.0f);
        float v = sinf(2 * 3.14159f * 880 * t) * 0.6f
                + sinf(2 * 3.14159f * 1318 * t) * 0.4f;
        b[i] = (short)(v * env * 6500);
    }
}

static void fill_motor(short *b, int n, int rate) {
    float lp = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / rate;
        float saw = 2.0f * (t * 92.0f - floorf(t * 92.0f)) - 1.0f;
        float noise = frand01() * 2 - 1;
        lp += 0.08f * (noise - lp);
        b[i] = (short)((saw * 0.5f + lp * 0.5f) * 3600);
    }
}

void audio_init(float volume) {
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    s_amb = make_sound(22050 * 9, 22050, fill_ambience);
    s_click = make_sound(22050 / 12, 22050, fill_click);
    s_ding = make_sound(22050 / 2, 22050, fill_ding);
    s_motor = make_sound(22050, 22050, fill_motor);
    SetMasterVolume(volume);
    inited = true;
}

void audio_shutdown(void) {
    if (!inited) return;
    UnloadSound(s_amb);
    UnloadSound(s_click);
    UnloadSound(s_ding);
    UnloadSound(s_motor);
    CloseAudioDevice();
    inited = false;
}

void audio_set_volume(float volume) {
    if (inited) SetMasterVolume(volume);
}

void audio_update(bool observing, bool slewing) {
    if (!inited) return;
    if (observing && !IsSoundPlaying(s_amb)) PlaySound(s_amb);
    if (!observing && IsSoundPlaying(s_amb)) StopSound(s_amb);
    if (slewing && !IsSoundPlaying(s_motor)) PlaySound(s_motor);
    if (!slewing && IsSoundPlaying(s_motor)) StopSound(s_motor);
}

void audio_click(void) {
    if (inited) PlaySound(s_click);
}

void audio_ding(void) {
    if (inited) PlaySound(s_ding);
}
