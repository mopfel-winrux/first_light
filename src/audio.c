#include "audio.h"
#include "raylib.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Everything here is synthesized into 16-bit mono buffers at init. The
// register is deliberately quiet and analog: lowpassed noise, pure-ish sines
// with a touch of octave warmth, nothing brighter than a cricket. Scheduling
// of one-shots uses GetTime() — audio is presentation, never gameplay, so it
// is allowed to be wall-clock random (the LCG below is seeded once and only
// shapes sound, not outcomes).

#define RATE 22050
#define PI2 6.28318530718

static bool inited = false;

// ambience loops + rare one-shots
static Sound s_wind, s_crick, s_hum, s_owl, s_dog;
// effects
static Sound s_click, s_ding, s_motor, s_focus, s_nudge, s_scratch;
// stingers
static Sound s_first, s_best, s_trace, s_buy, s_cert, s_flight, s_dawn, s_wow;
static double duck_until = -1.0; // ambience ducked through this GetTime()
// music
static Sound m_menu, m_cer;

static float v_fx = 0.7f, v_amb = 0.8f, v_mus = 0.5f;
// layer gains, fed per frame by the session; defaults suit the sandbox
static float g_wind = 0.5f, g_crick = 0.4f, g_hum = 0.0f;
static float g_owl = 0.0f, g_dog = 0.0f;
static double next_owl = -1.0, next_dog = -1.0;

static unsigned rng = 22222;
static float frand01(void) {
    rng = rng * 1664525u + 1013904223u;
    return (rng >> 8 & 0xFFFFFF) / 16777216.0f;
}

// sine that stays accurate over long buffers (arg reduced in double)
static float osc(double freq, double t) {
    return (float)sin(fmod(freq * t, 1.0) * PI2);
}

static float sstep(float x) {
    if (x < 0) return 0;
    if (x > 1) return 1;
    return x * x * (3 - 2 * x);
}

// float scratch buffer -> raylib Sound (clamped)
static Sound from_f(const float *f, int n) {
    short *buf = malloc((size_t)n * sizeof(short));
    for (int i = 0; i < n; i++) {
        float v = f[i];
        if (v > 1) v = 1;
        if (v < -1) v = -1;
        buf[i] = (short)(v * 32000);
    }
    Wave w = { (unsigned)n, RATE, 16, 1, buf };
    Sound s = LoadSoundFromWave(w);
    free(buf);
    return s;
}

// Loops: generate n + F samples, then crossfade the overhang into the head
// so wrapping from f[n-1] to f[0] is seamless.
static Sound make_loop(float *f, int n, int F) {
    for (int k = 0; k < F; k++) {
        float t = (float)k / F;
        f[k] = f[k] * t + f[n + k] * (1 - t);
    }
    return from_f(f, n);
}

// a soft tone: attack + exponential decay, a little sub-octave/octave warmth
static void add_tone(float *f, int n, double t0, double dur, double freq,
                     float amp, double attack, float warm) {
    int i0 = (int)(t0 * RATE), len = (int)(dur * RATE);
    for (int k = 0; k < len && i0 + k < n; k++) {
        double t = (double)k / RATE;
        float env = t < attack ? (float)(t / attack)
                               : expf((float)(-(t - attack) * (3.0 / dur)));
        float v = osc(freq, t) + warm * 0.45f * osc(freq * 2, t)
                               + warm * 0.25f * osc(freq * 0.5, t);
        f[i0 + k] += v * env * amp;
    }
}

// ---------------------------------------------------------------- ambience

static Sound synth_wind(float *f, int n, int F) {
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n + F; i++) {
        double t = (double)i / RATE;
        float noise = frand01() * 2 - 1;
        lp += 0.020f * (noise - lp);    // airy hiss
        lp2 += 0.004f * (noise - lp2);  // deeper rumble underneath
        float breath = 0.55f + 0.30f * osc(0.055, t) + 0.15f * osc(0.021, t);
        f[i] = (lp * 0.9f + lp2 * 1.6f) * 0.40f * breath;
    }
    return make_loop(f, n, F);
}

static Sound synth_crickets(float *f, int n, int F) {
    memset(f, 0, (size_t)(n + F) * sizeof(float));
    // two crickets trading chirp triplets, pure field-recording cadence
    for (int c = 0; c < 2; c++) {
        double freq = c == 0 ? 4200.0 : 3600.0;
        double at = 0.3 + frand01();
        while (at < (double)n / RATE - 0.3) {
            for (int pulse = 0; pulse < 3; pulse++) {
                double p0 = at + pulse * 0.055;
                int i0 = (int)(p0 * RATE), len = (int)(0.030 * RATE);
                for (int k = 0; k < len && i0 + k < n + F; k++) {
                    float env = sinf((float)(M_PI * k / len));
                    f[i0 + k] += osc(freq, (double)k / RATE) * env * 0.16f;
                }
            }
            at += 0.45 + frand01() * 0.6;
        }
    }
    return make_loop(f, n, F);
}

static Sound synth_hum(float *f, int n, int F) {
    for (int i = 0; i < n + F; i++) {
        double t = (double)i / RATE;
        float v = 0.50f * osc(60, t) + 0.28f * osc(120, t) + 0.10f * osc(180, t);
        f[i] = v * 0.055f; // barely there: the suburbs leaking in
    }
    return make_loop(f, n, F);
}

static Sound synth_owl(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    // two soft hoots, down-gliding, a little vibrato
    const double hoot_t0[2] = { 0.05, 0.62 };
    const double hoot_len[2] = { 0.34, 0.52 };
    const double hoot_f[2] = { 385, 355 };
    for (int h = 0; h < 2; h++) {
        int i0 = (int)(hoot_t0[h] * RATE), len = (int)(hoot_len[h] * RATE);
        double ph = 0;
        for (int k = 0; k < len && i0 + k < n; k++) {
            double t = (double)k / RATE, u = (double)k / len;
            double fq = hoot_f[h] * (1.0 - 0.10 * u) * (1.0 + 0.012 * sin(PI2 * 9 * t));
            ph += fq / RATE;
            float env = sinf((float)(M_PI * u));
            f[i0 + k] += (float)sin(fmod(ph, 1.0) * PI2) * env * env * 0.28f;
        }
    }
    return from_f(f, n);
}

static Sound synth_dog(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    // two distant barks: pitched-down bursts, heavily lowpassed
    const double bark_t0[2] = { 0.04, 0.38 };
    for (int bk = 0; bk < 2; bk++) {
        int i0 = (int)(bark_t0[bk] * RATE), len = (int)(0.16 * RATE);
        double ph = 0;
        float lp = 0;
        for (int k = 0; k < len && i0 + k < n; k++) {
            double t = (double)k / RATE, u = (double)k / len;
            double fq = 320.0 - 140.0 * u;
            ph += fq / RATE;
            float raw = (float)sin(fmod(ph, 1.0) * PI2) * 0.7f
                      + (frand01() * 2 - 1) * 0.5f;
            lp += 0.10f * (raw - lp); // distance
            float env = (float)(u < 0.12 ? u / 0.12 : exp(-(u - 0.12) * 5.0));
            f[i0 + k] += lp * env * 0.30f;
        }
    }
    return from_f(f, n);
}

// ----------------------------------------------------------------- effects

static Sound synth_click(float *f, int n) {
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        f[i] = osc(1250, t) * expf((float)(-t * 90.0)) * 0.16f;
    }
    return from_f(f, n);
}

static Sound synth_ding(float *f, int n) {
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        float v = osc(880, t) * 0.6f + osc(1318, t) * 0.4f;
        f[i] = v * expf((float)(-t * 6.0)) * 0.20f;
    }
    return from_f(f, n);
}

static Sound synth_motor(float *f, int n, int F) {
    float lp = 0;
    for (int i = 0; i < n + F; i++) {
        double t = (double)i / RATE;
        float saw = 2.0f * (float)(t * 92.0 - floor(t * 92.0)) - 1.0f;
        float noise = frand01() * 2 - 1;
        lp += 0.08f * (noise - lp);
        f[i] = (saw * 0.5f + lp * 0.5f) * 0.11f;
    }
    return make_loop(f, n, F);
}

static Sound synth_focus(float *f, int n) {
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        float v = osc(820, t) * 0.8f + (frand01() * 2 - 1) * 0.25f;
        f[i] = v * expf((float)(-t * 160.0)) * 0.14f;
    }
    return from_f(f, n);
}

static Sound synth_nudge(float *f, int n) {
    float lp = 0;
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        float noise = frand01() * 2 - 1;
        lp += 0.15f * (noise - lp);
        float v = osc(170, t) * 0.8f + lp * 0.6f;
        f[i] = v * expf((float)(-t * 70.0)) * 0.16f;
    }
    return from_f(f, n);
}

static Sound synth_scratch(float *f, int n) {
    // three pencil strokes: shaped highpassed noise
    const double st0[3] = { 0.02, 0.15, 0.28 };
    const double sw[3] = { 0.07, 0.09, 0.06 };
    const float sa[3] = { 0.8f, 1.0f, 0.6f };
    float lp = 0;
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        float noise = frand01() * 2 - 1;
        lp += 0.30f * (noise - lp);
        float hp = noise - lp; // graphite on tooth of paper
        float env = 0;
        for (int sgi = 0; sgi < 3; sgi++) {
            double u = (t - st0[sgi]) / sw[sgi];
            if (u > 0 && u < 1) env += sa[sgi] * sinf((float)(M_PI * u));
        }
        f[i] = hp * env * 0.13f;
    }
    return from_f(f, n);
}

// ---------------------------------------------------------------- stingers

static Sound synth_first(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 0.55, 523.25, 0.15f, 0.010, 0.6f); // C5
    add_tone(f, n, 0.14, 0.55, 659.26, 0.15f, 0.010, 0.6f); // E5
    add_tone(f, n, 0.28, 0.95, 783.99, 0.17f, 0.010, 0.6f); // G5
    return from_f(f, n);
}

static Sound synth_best(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    // two notes, each a detuned pair -> a slow shimmer beat
    add_tone(f, n, 0.00, 1.00, 493.88, 0.09f, 0.015, 0.3f); // B4
    add_tone(f, n, 0.00, 1.00, 498.50, 0.09f, 0.015, 0.3f);
    add_tone(f, n, 0.10, 1.00, 739.99, 0.08f, 0.015, 0.3f); // F#5
    add_tone(f, n, 0.10, 1.00, 745.50, 0.08f, 0.015, 0.3f);
    return from_f(f, n);
}

static Sound synth_trace(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 0.40, 440.00, 0.14f, 0.012, 0.5f); // A4
    add_tone(f, n, 0.20, 0.85, 659.26, 0.15f, 0.012, 0.5f); // E5: ink dries
    return from_f(f, n);
}

static Sound synth_buy(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 0.20, 392.00, 0.16f, 0.004, 0.3f); // G4
    add_tone(f, n, 0.11, 0.32, 523.25, 0.17f, 0.004, 0.3f); // C5
    return from_f(f, n);
}

static Sound synth_cert(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 0.45, 523.25, 0.14f, 0.010, 0.5f);  // C5
    add_tone(f, n, 0.17, 0.55, 783.99, 0.14f, 0.010, 0.5f);  // G5
    add_tone(f, n, 0.34, 1.05, 1046.50, 0.15f, 0.010, 0.4f); // C6
    return from_f(f, n);
}

// the first-wow pad: one soft low swell, long attack, no percussion —
// the world holds its breath for a second (SPEC 14 B4)
static Sound synth_wow(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 2.50, 65.41, 0.10f, 0.900, 0.5f);  // C2
    add_tone(f, n, 0.30, 2.20, 98.00, 0.07f, 0.900, 0.4f);  // G2
    add_tone(f, n, 0.60, 1.90, 130.81, 0.05f, 0.800, 0.3f); // C3
    return from_f(f, n);
}

static Sound synth_firstlight(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 2.40, 130.81, 0.12f, 0.300, 0.4f);  // C3 ground
    add_tone(f, n, 0.50, 0.70, 523.25, 0.12f, 0.012, 0.5f);  // C5
    add_tone(f, n, 0.80, 0.70, 659.26, 0.12f, 0.012, 0.5f);  // E5
    add_tone(f, n, 1.10, 0.95, 783.99, 0.13f, 0.012, 0.5f);  // G5
    add_tone(f, n, 1.42, 1.30, 1046.50, 0.14f, 0.012, 0.4f); // C6
    return from_f(f, n);
}

static Sound synth_dawn(float *f, int n) {
    memset(f, 0, (size_t)n * sizeof(float));
    add_tone(f, n, 0.00, 0.80, 659.26, 0.10f, 0.020, 0.6f); // E5
    add_tone(f, n, 0.38, 1.25, 493.88, 0.12f, 0.020, 0.6f); // B4: day coming
    return from_f(f, n);
}

// ------------------------------------------------------------------- music

static Sound synth_menu_music(float *f, int n, int F) {
    // a slow-evolving drone on A2: root, a slow beat against it, fifth,
    // octave, twelfth — each breathing on its own long LFO, over a faint
    // noise bed. Very quiet; it should sit under the menu, not on it.
    float lp = 0;
    for (int i = 0; i < n + F; i++) {
        double t = (double)i / RATE;
        float l1 = 0.5f + 0.5f * osc(0.0334, t);
        float l2 = 0.5f + 0.5f * (float)sin(fmod(0.0207 * t, 1.0) * PI2 + 1.7);
        float l3 = 0.5f + 0.5f * (float)sin(fmod(0.0075 * t, 1.0) * PI2 + 4.0);
        float noise = frand01() * 2 - 1;
        lp += 0.006f * (noise - lp);
        float v = osc(110.0, t) * (0.26f + 0.22f * l1)
                + osc(110.6, t) * 0.18f * l2
                + osc(165.0, t) * 0.13f * l3
                + osc(220.0, t) * 0.10f * l1 * l3
                + osc(331.5, t) * 0.05f * l2
                + lp * 1.2f * l3;
        f[i] = v * 0.24f;
    }
    return make_loop(f, n, F);
}

static Sound synth_ceremony_music(float *f, int n) {
    // ~38s for the Messier 110 moment: a D drone that gathers its fifth,
    // octave, ninth and high voices, swells, then thins back to the root.
    double dur = (double)n / RATE;
    for (int i = 0; i < n; i++) {
        double t = (double)i / RATE;
        float master = sstep((float)(t / 4.0))
                     * sstep((float)((dur - t) / 6.0));
        float breathe = 0.85f + 0.15f * osc(0.045, t);
        float v = osc(73.42, t) * 0.30f                      // D2
                + osc(73.90, t) * 0.14f                      // slow beat
                + osc(110.10, t) * 0.20f * sstep((float)((t - 6) / 6))   // A2
                + osc(146.83, t) * 0.16f * sstep((float)((t - 12) / 6))  // D3
                + osc(164.81, t) * 0.10f * sstep((float)((t - 18) / 5))
                      * sstep((float)((34 - t) / 8))                      // E3
                + osc(220.20, t) * 0.08f * sstep((float)((t - 20) / 6))
                      * sstep((float)((33 - t) / 8))                      // A3
                + osc(293.66, t) * 0.06f * sstep((float)((t - 24) / 5))
                      * sstep((float)((32 - t) / 7));                     // D4
        f[i] = v * master * breathe * 0.34f;
    }
    return from_f(f, n);
}

// -------------------------------------------------------------------- init

void audio_init(float fx_vol, float amb_vol, float mus_vol) {
    InitAudioDevice();
    if (!IsAudioDeviceReady()) return;
    v_fx = fx_vol;
    v_amb = amb_vol;
    v_mus = mus_vol;

    int cap = (RATE * 39) + RATE; // largest buffer + loop overhang
    float *f = malloc((size_t)cap * sizeof(float));
    if (!f) return;

    s_wind = synth_wind(f, RATE * 12, RATE);
    s_crick = synth_crickets(f, RATE * 9, RATE / 2);
    s_hum = synth_hum(f, RATE * 3, RATE / 4);
    s_owl = synth_owl(f, (int)(RATE * 1.6f));
    s_dog = synth_dog(f, (int)(RATE * 1.1f));

    s_click = synth_click(f, RATE / 12);
    s_ding = synth_ding(f, RATE / 2);
    s_motor = synth_motor(f, RATE, RATE / 8);
    s_focus = synth_focus(f, (int)(RATE * 0.06f));
    s_nudge = synth_nudge(f, (int)(RATE * 0.09f));
    s_scratch = synth_scratch(f, (int)(RATE * 0.40f));

    s_first = synth_first(f, (int)(RATE * 1.4f));
    s_best = synth_best(f, (int)(RATE * 1.3f));
    s_trace = synth_trace(f, (int)(RATE * 1.2f));
    s_buy = synth_buy(f, (int)(RATE * 0.6f));
    s_cert = synth_cert(f, (int)(RATE * 1.6f));
    s_flight = synth_firstlight(f, (int)(RATE * 3.0f));
    s_dawn = synth_dawn(f, (int)(RATE * 1.8f));
    s_wow = synth_wow(f, (int)(RATE * 3.2f));

    m_menu = synth_menu_music(f, RATE * 30, RATE);
    m_cer = synth_ceremony_music(f, RATE * 38);

    free(f);
    inited = true;
}

void audio_shutdown(void) {
    if (!inited) return;
    Sound *all[] = { &s_wind, &s_crick, &s_hum, &s_owl, &s_dog,
                     &s_click, &s_ding, &s_motor, &s_focus, &s_nudge,
                     &s_scratch, &s_first, &s_best, &s_trace, &s_buy,
                     &s_cert, &s_flight, &s_dawn, &s_wow, &m_menu, &m_cer };
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++)
        UnloadSound(*all[i]);
    CloseAudioDevice();
    inited = false;
}

void audio_set_volume(float v) { v_fx = v; }
void audio_set_ambience_volume(float v) { v_amb = v; }
void audio_set_music_volume(float v) { v_mus = v; }

// --------------------------------------------------------------- per frame

void audio_update(bool observing, bool slewing) {
    if (!inited) return;
    if (observing) {
        if (!IsSoundPlaying(s_wind)) PlaySound(s_wind);
        if (!IsSoundPlaying(s_crick)) PlaySound(s_crick);
        if (!IsSoundPlaying(s_hum)) PlaySound(s_hum);
        // the wow moment ducks the world for a breath, then it eases back
        float duck = 1.0f;
        if (duck_until > 0) {
            double left = duck_until - GetTime();
            if (left <= 0) duck_until = -1.0;
            else duck = left > 1.0 ? 0.25f : 1.0f - 0.75f * (float)left;
        }
        SetSoundVolume(s_wind, g_wind * v_amb * duck);
        SetSoundVolume(s_crick, g_crick * v_amb * duck);
        SetSoundVolume(s_hum, g_hum * v_amb * duck);
        // rare one-shots on a wall-clock timer (presentation only)
        double now = GetTime();
        if (next_owl < 0) next_owl = now + 15 + frand01() * 35;
        if (next_dog < 0) next_dog = now + 25 + frand01() * 45;
        if (now > next_owl) {
            next_owl = now + 35 + frand01() * 60;
            if (g_owl > 0.01f) {
                SetSoundVolume(s_owl, g_owl * v_amb);
                PlaySound(s_owl);
            }
        }
        if (now > next_dog) {
            next_dog = now + 45 + frand01() * 75;
            if (g_dog > 0.01f) {
                SetSoundVolume(s_dog, g_dog * v_amb);
                PlaySound(s_dog);
            }
        }
    } else {
        if (IsSoundPlaying(s_wind)) StopSound(s_wind);
        if (IsSoundPlaying(s_crick)) StopSound(s_crick);
        if (IsSoundPlaying(s_hum)) StopSound(s_hum);
        next_owl = next_dog = -1.0;
    }
    if (slewing && !IsSoundPlaying(s_motor)) {
        SetSoundVolume(s_motor, v_fx);
        PlaySound(s_motor);
    }
    if (!slewing && IsSoundPlaying(s_motor)) StopSound(s_motor);
}

void audio_ambience(float wind01, float crickets01, float hum01,
                    float owl01, float dog01) {
    g_wind = wind01;
    g_crick = crickets01;
    g_hum = hum01;
    g_owl = owl01;
    g_dog = dog01;
}

void audio_music(AudioMusic which) {
    if (!inited) return;
    static AudioMusic cur = AUDIO_MUS_NONE;
    Sound *s = which == AUDIO_MUS_MENU ? &m_menu
             : which == AUDIO_MUS_CEREMONY ? &m_cer : NULL;
    if (which != cur) {
        if (IsSoundPlaying(m_menu)) StopSound(m_menu);
        if (IsSoundPlaying(m_cer)) StopSound(m_cer);
        cur = which;
        if (s) {
            SetSoundVolume(*s, v_mus);
            PlaySound(*s);
        }
    }
    if (s) {
        SetSoundVolume(*s, v_mus);
        if (!IsSoundPlaying(*s)) PlaySound(*s); // loop around
    }
}

// ----------------------------------------------------------------- effects

static void play_fx(Sound s, float gain) {
    if (!inited) return;
    SetSoundVolume(s, gain * v_fx);
    PlaySound(s);
}

void audio_click(void) { play_fx(s_click, 1.0f); }
void audio_ding(void) { play_fx(s_ding, 1.0f); }
void audio_log_scratch(void) { play_fx(s_scratch, 0.9f); }

void audio_focus_tick(void) {
    static double last = -1.0;
    if (!inited) return;
    double t = GetTime();
    if (t - last < 0.09) return;
    last = t;
    play_fx(s_focus, 0.8f);
}

void audio_nudge_tick(void) {
    static double last = -1.0;
    if (!inited) return;
    double t = GetTime();
    if (t - last < 0.15) return;
    last = t;
    play_fx(s_nudge, 0.7f);
}

void audio_sting_first(void) { play_fx(s_first, 1.0f); }
void audio_sting_best(void) { play_fx(s_best, 1.0f); }
void audio_sting_trace(void) { play_fx(s_trace, 1.0f); }
void audio_sting_purchase(void) { play_fx(s_buy, 1.0f); }
void audio_sting_certificate(void) { play_fx(s_cert, 1.0f); }
void audio_sting_firstlight(void) { play_fx(s_flight, 1.0f); }
void audio_sting_dawn(void) { play_fx(s_dawn, 0.9f); }
void audio_wow(void) {
    play_fx(s_wow, 0.8f);
    duck_until = GetTime() + 4.0; // hold the hush while the line fades
}
