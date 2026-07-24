#include "weather.h"
#include <math.h>

static unsigned hash2(unsigned a, unsigned b) {
    unsigned h = a * 2654435761u ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2));
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}

static float u01(unsigned h) { return (h >> 8 & 0xFFFFFF) / 16777216.0f; }

Weather weather_for_night(long night, unsigned world_seed) {
    // Season from day-of-year (night is a JD; JD 2451545 = Jan 1 2000).
    float doy = (float)fmod((double)night - 2451545.0 + 1.0, 365.25);
    float summer = sinf((doy - 81.0f) / 365.25f * 6.28318f); // +1 mid-July-ish

    unsigned h = hash2((unsigned)night, world_seed);
    float u1 = u01(h), u2 = u01(hash2(h, 3)), u3 = u01(hash2(h, 7));

    Weather w;
    // Carolinas: cloudier winters, humid but often clear summer nights.
    float cloud_bias = 0.48f - summer * 0.08f;
    w.cloud = powf(u1, 1.0f + (1.0f - cloud_bias) * 1.2f);
    if (w.cloud < 0.12f) w.cloud = 0;              // genuinely clear nights exist

    // Seeing: steadier in humid summer air, boils behind winter fronts.
    w.seeing_arcsec = 3.0f - summer * 0.6f + (u2 - 0.5f) * 2.0f;
    if (w.seeing_arcsec < 1.2f) w.seeing_arcsec = 1.2f;
    if (w.seeing_arcsec > 5.5f) w.seeing_arcsec = 5.5f;

    // Transparency: summer haze vs crisp winter air; clouds drag it down.
    w.transparency = 0.95f - (summer > 0 ? summer * 0.18f : 0) * u3
                   - w.cloud * 0.25f;
    if (w.transparency < 0.35f) w.transparency = 0.35f;
    return w;
}

Weather weather_forecast(long night, long today, unsigned world_seed,
                         float *confidence) {
    Weather truth = weather_for_night(night, world_seed);
    long lead = night - today;
    float err = lead <= 0 ? 0.05f : (lead == 1 ? 0.22f : 0.45f);
    if (confidence) *confidence = 1.0f - err;

    // Blend truth toward a decoy sampled from a different seed: the forecast
    // is plausible, self-consistent day to day, and wrong at exactly the
    // advertised rate.
    Weather decoy = weather_for_night(night, world_seed ^ 0xC0FFEEu);
    Weather f;
    f.cloud = truth.cloud * (1 - err) + decoy.cloud * err;
    f.seeing_arcsec = truth.seeing_arcsec * (1 - err) + decoy.seeing_arcsec * err;
    f.transparency = truth.transparency * (1 - err) + decoy.transparency * err;
    return f;
}

float weather_cloud_at(const Weather *w, long night, unsigned world_seed,
                       double jd) {
    if (w->cloud < 0.12f || w->cloud > 0.88f) return w->cloud; // fixed nights
    unsigned h = hash2((unsigned)night, world_seed ^ 0xF07u);
    if ((h & 0xFF) > 150) return w->cloud; // most nights hold steady
    double start = night + 0.24 + (h >> 8 & 0xFF) / 255.0 * 0.45;
    double dur = (1.0 + (h >> 16 & 0xFF) / 255.0 * 2.0) / 24.0;
    double edge = 0.35 / 24.0; // ~20-minute ramps
    double x = jd;
    float boost = 0;
    if (x > start - edge && x < start + dur + edge) {
        float in_ramp = (float)((x - (start - edge)) / edge);
        float out_ramp = (float)(((start + dur + edge) - x) / edge);
        float k = in_ramp < 1 ? in_ramp : (out_ramp < 1 ? out_ramp : 1);
        if (k < 0) k = 0;
        if (k > 1) k = 1;
        boost = 0.6f * k;
    }
    float c = w->cloud + boost;
    return c > 1 ? 1 : c;
}
