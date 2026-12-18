#ifndef WEATHER_H
#define WEATHER_H

// Nightly conditions, deterministic per (night, world seed) so the forecast
// and the reality always agree with themselves. Nights are indexed by
// floor(JD) of the evening's date.

typedef struct {
    float cloud;          // 0 clear .. 1 overcast
    float seeing_arcsec;  // FWHM
    float transparency;   // 0..1
} Weather;

float weather_summer01(long night); // season term: +1 July, -1 January
Weather weather_for_night(long night, unsigned world_seed);

// First-session insurance (SPEC 14 B4 spirit): a brand-new save's first
// observing night is never clouded out. Clamps the base below the
// weather_cloud_at front threshold so no front can stack on top either.
// Callers gate on "never finished a night" (Save.last_night == 0).
void weather_insure_first_night(Weather *w);

// Forecast as seen `today` for `night` (0-2 days ahead). Error grows with
// lead time. confidence: 1 tonight .. ~0.4 at +2 days.
Weather weather_forecast(long night, long today, unsigned world_seed,
                         float *confidence);

// Effective cloud cover at a moment within the night: middling nights can
// have a front cross for an hour or three.
float weather_cloud_at(const Weather *w, long night, unsigned world_seed,
                       double jd);

// Effective seeing at a moment within the night: early-evening ground-heat
// boil decays over the first hours, the air often settles after midnight,
// and a slow wander rides on top. Smooth in jd, deterministic per night.
float weather_seeing_at(const Weather *w, long night, unsigned world_seed,
                        double jd);

#endif
