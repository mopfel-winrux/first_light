#include "incidents.h"
#include "save.h"
#include "util.h"
#include <math.h>

// Deck tuning. Times ride the same night conventions as weather.c:
// night + 0.17 is ~local noon, night + 0.45 ~early evening.
#define INC_EVENING 0.45

static float u8f(unsigned h, int shift) { return (h >> shift & 0xFF) / 255.0f; }

Incident incident_for_night(long night, unsigned world_seed, const Weather *w,
                            bool home_site, int mount_level, unsigned owned_acc) {
    Incident inc = { INC_NONE, false, 0, 0, 0, 1.0f };

    unsigned h = fl_hash2((unsigned)night, world_seed ^ 0x1DECu);
    if (h % 3u != 0) return inc; // ~1 in 3 nights draws a card

    // Conditions gate the deck. Humidity proxy: the Carolinas summer (same
    // seasonal term as weather.c) or a hazy night — hazy air is damp air.
    float doy = (float)fmod((double)night - 2451545.0 + 1.0, 365.25);
    float summer = sinf((doy - 81.0f) / 365.25f * 6.28318f);
    bool humid = summer > 0.25f || w->transparency < 0.72f;
    bool cold = summer < -0.15f;

    IncidentKind deck[5];
    int n = 0;
    if (humid) deck[n++] = INC_DEW;
    if (cold && mount_level >= 2) deck[n++] = INC_BATTERY; // motor/GoTo only
    if (home_site) deck[n++] = INC_HEADLIGHTS;
    deck[n++] = INC_SATELLITE;
    deck[n++] = INC_WILDLIFE;
    inc.kind = deck[(h >> 8 & 0xFFF) % (unsigned)n];

    unsigned h2 = fl_hash2(h, 0x9u);
    float u1 = u8f(h2, 0), u2 = u8f(h2, 8);
    switch (inc.kind) {
        case INC_DEW:
            // 2-4h into the evening the optics slowly fog: the limit slides
            // down over ~an hour and stays down. A dew heater ends the story
            // before it starts (the strip hums; SPEC 5 accessories).
            inc.prevented = ACC_HAS(owned_acc, ACC_DEW_HEATER);
            inc.onset_jd = night + INC_EVENING + (2.0 + u1 * 2.0) / 24.0;
            inc.duration_days = 1.0; // until dawn
            inc.peak_mag = 0.55f + u2 * 0.25f; // up to -0.8 mag
            break;
        case INC_BATTERY:
            inc.onset_jd = night + INC_EVENING + (3.0 + u1) / 24.0;
            inc.duration_days = 1.0; // the cold doesn't let up
            inc.drift_mult = 2.0f;
            break;
        case INC_HEADLIGHTS:
            // once, at a hashed time: 10 minutes of ruined dark adaption
            inc.onset_jd = night + INC_EVENING + u1 * 0.25;
            inc.duration_days = 10.0 / 1440.0;
            inc.peak_mag = 1.5f;
            break;
        case INC_SATELLITE:
            inc.onset_jd = night + INC_EVENING + 0.02 + u1 * 0.2;
            inc.duration_days = 2.0 / 1440.0; // the pass is quick
            break;
        case INC_WILDLIFE:
            inc.onset_jd = night + INC_EVENING + 0.02 + u1 * 0.22;
            inc.duration_days = 0;
            break;
        default: break;
    }
    return inc;
}

void incident_apply(const Incident *inc, double jd, IncidentNow *out) {
    out->lim_penalty_mag = 0;
    out->drift_mult = 1.0f;
    out->bloom = false;
    out->sat_window = false;
    if (!inc || inc->kind == INC_NONE || inc->prevented) return;
    double t = jd - inc->onset_jd;
    if (t < 0) return;
    switch (inc->kind) {
        case INC_DEW: { // fog in over ~1 h, then it has won
            float k = (float)(t * 24.0);
            if (k > 1) k = 1;
            out->lim_penalty_mag = inc->peak_mag * k;
            out->bloom = out->lim_penalty_mag > 0.08f;
            break;
        }
        case INC_BATTERY:
            out->drift_mult = inc->drift_mult;
            break;
        case INC_HEADLIGHTS: { // dazzled flat, then adaption rebuilds
            if (t >= inc->duration_days) break;
            double u = t / inc->duration_days; // 0..1 across the 10 min
            out->lim_penalty_mag =
                inc->peak_mag * (u < 0.15 ? 1.0f : (float)((1.0 - u) / 0.85));
            break;
        }
        case INC_SATELLITE:
            out->sat_window = t < inc->duration_days;
            break;
        default: break;
    }
}

const char *incident_toast(const Incident *inc) {
    switch (inc ? inc->kind : INC_NONE) {
        case INC_DEW:
            return inc->prevented
                       ? "Dew settling on everything - the heater strip hums quietly."
                       : "The optics are fogging - dew is creeping onto the glass.";
        case INC_BATTERY:
            return "The drive battery is sagging in the cold - tracking is getting lazy.";
        case INC_HEADLIGHTS:
            return "Headlights. Close your eyes... too late.";
        case INC_SATELLITE:
            return "A satellite slides through the field.";
        case INC_WILDLIFE:
            return "Something moves in the brush. The dog two farms over has opinions.";
        default: return "";
    }
}

const char *incident_summary_note(const Incident *inc) {
    switch (inc ? inc->kind : INC_NONE) {
        case INC_DEW:
            return inc->prevented ? "the dew heater earned its keep"
                                  : "the dew won tonight";
        case INC_BATTERY:    return "the drive battery sagged in the cold";
        case INC_HEADLIGHTS: return "headlights broke your dark adaption";
        case INC_SATELLITE:  return "a satellite crossed the field";
        case INC_WILDLIFE:   return "something kept watch from the brush";
        default: return "";
    }
}
