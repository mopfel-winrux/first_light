#include "events.h"
#include "astro.h"
#include <math.h>
#include "util.h"
#include <stdio.h>
#include <string.h>

static unsigned g_seed = 1;

void events_init(unsigned world_seed) { g_seed = world_seed; }

static const Shower SHOWERS[] = {
    { "Quadrantids", 1, 3, 120, 230.0f, 49.0f },
    { "Lyrids", 4, 22, 18, 271.0f, 34.0f },
    { "Eta Aquariids", 5, 6, 50, 338.0f, -1.0f },
    { "Perseids", 8, 12, 100, 48.0f, 58.0f },
    { "Orionids", 10, 21, 20, 95.0f, 16.0f },
    { "Leonids", 11, 17, 15, 152.0f, 22.0f },
    { "Geminids", 12, 14, 150, 112.0f, 33.0f },
    { "Ursids", 12, 22, 10, 217.0f, 76.0f },
};
#define NSHOWERS ((int)(sizeof SHOWERS / sizeof *SHOWERS))

const Shower *events_active_shower(double jd) {
    int y, mo, d, h, mi, s;
    for (int off = -2; off <= 2; off++) {
        astro_jd_to_civil(jd - off, &y, &mo, &d, &h, &mi, &s);
        for (int i = 0; i < NSHOWERS; i++)
            if (SHOWERS[i].month == mo && SHOWERS[i].day == d)
                return &SHOWERS[i];
    }
    return NULL;
}

void events_weather_insurance(long night, Weather *w) {
    // The peak night itself is guaranteed usable (SPEC: frustration-proofing).
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(night + 0.5, &y, &mo, &d, &h, &mi, &s);
    bool peak = false;
    for (int i = 0; i < NSHOWERS; i++)
        if (SHOWERS[i].month == mo && SHOWERS[i].day == d) peak = true;
    // comets get their brightest week insured too
    const Dso *c = events_comet(night + 0.6);
    if (c && c->mag < 6.5f) peak = true;
    if (peak && w->cloud > 0.35f) w->cloud = 0.25f;
}

// ---- procedural comets ----
static Dso comet;
static double comet_cache_jd = -1e9;
static bool comet_on;

const Dso *events_comet(double jd) {
    if (fabs(jd - comet_cache_jd) > 0.25) {
        comet_cache_jd = jd;
        long cyc = (long)((jd - 2460000.0) / 120.0);
        unsigned h = fl_hash2((unsigned)cyc, g_seed);
        comet_on = false;
        if ((h & 0xFF) < 102) { // ~40% of cycles
            double day = jd - 2460000.0 - cyc * 120.0; // 0..120 in the cycle
            if (day >= 30 && day <= 62) {
                double prog = (day - 30.0) / 32.0; // 0..1 across apparition
                unsigned h2 = fl_hash2(h, 7);
                float ra0 = (h2 & 0xFFFF) / 65535.0f * 360.0f;
                float dec0 = ((h2 >> 16) / 65535.0f - 0.5f) * 50.0f;
                memset(&comet, 0, sizeof comet);
                char letter = 'a' + (char)(cyc % 26);
                int y, mo, d, hh, mi, s;
                astro_jd_to_civil(jd, &y, &mo, &d, &hh, &mi, &s);
                snprintf(comet.id, sizeof comet.id, "Comet %d%c", y % 100, letter);
                snprintf(comet.type, sizeof comet.type, "COM");
                comet.ra = (float)fmod(ra0 + prog * 28.0, 360.0);
                comet.dec = dec0 + (float)prog * 12.0f - 6.0f;
                comet.mag = 8.2f - 3.4f * sinf((float)prog * 3.14159f);
                comet.maj = 8.0f;
                comet.min = 8.0f;
                astro_radec_to_vec(comet.ra, comet.dec, comet.v);
                comet_on = true;
            }
        }
    }
    return comet_on ? &comet : NULL;
}

const Shower *events_shower_on_night(long night, bool *is_peak) {
    // date convention matches events_weather_insurance (night + 0.5), so the
    // badged peak night is exactly the insured one
    static const int offs[3] = { 0, -1, 1 }; // prefer the peak itself
    int y, mo, d, h, mi, s;
    for (int k = 0; k < 3; k++) {
        astro_jd_to_civil(night + offs[k] + 0.5, &y, &mo, &d, &h, &mi, &s);
        for (int i = 0; i < NSHOWERS; i++)
            if (SHOWERS[i].month == mo && SHOWERS[i].day == d) {
                if (is_peak) *is_peak = offs[k] == 0;
                return &SHOWERS[i];
            }
    }
    if (is_peak) *is_peak = false;
    return NULL;
}

bool events_comet_on_night(long night, char *id, int idcap, float *mag) {
    const Dso *c = events_comet(night + 0.6);
    if (!c || c->mag > 9.0f) return false;
    if (id) snprintf(id, (size_t)idcap, "%s", c->id);
    if (mag) *mag = c->mag;
    return true;
}

bool events_iss_on_night(long night) {
    return events_iss_pass(night, NULL, NULL, NULL, NULL, NULL);
}

bool events_marathon_night(long night) {
    // Messier Marathon window: the March nights around new moon (all 110 are
    // theoretically catchable in one dusk-to-dawn run near the equinox).
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(night + 0.17, &y, &mo, &d, &h, &mi, &s);
    if (mo != 3) return false;
    double frac;
    bool wax;
    astro_moon_phase(night + 0.35, &frac, &wax);
    return frac < 0.06;
}

bool events_iss_pass(long night, double *start_jd, double *dur_days,
                     float *az0, float *sweep, float *peak_alt) {
    unsigned h = fl_hash2((unsigned)night, g_seed ^ 0x155u);
    if ((h & 0xFF) > 80) return false; // ~30% of nights get a good pass
    // evening pass between ~21:00 and 23:00 local (JD night+0.17 is local noon)
    double t0 = night + 0.17 + (9.0 + (h >> 8 & 0x7F) / 127.0 * 2.0) / 24.0;
    if (start_jd) *start_jd = t0;
    if (dur_days) *dur_days = 5.0 / 1440.0; // ~5 minutes
    if (az0) *az0 = (h >> 15 & 0xFF) / 255.0f * 180.0f + 90.0f; // start S-ish
    if (sweep) *sweep = 150.0f;
    if (peak_alt) *peak_alt = 35.0f + (h >> 23 & 0x1F);
    return true;
}
