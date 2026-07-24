#include "skymodel.h"
#include <math.h>
#include <string.h>

// Zenith SB and NELM by Bortle class (1-indexed; standard amateur references).
static const float BORTLE_SB[10]   = { 0, 21.95f, 21.75f, 21.5f, 21.0f, 20.5f,
                                       19.5f, 18.8f, 18.0f, 17.0f };
static const float BORTLE_NELM[10] = { 0, 7.6f, 7.2f, 6.8f, 6.4f, 6.0f,
                                       5.6f, 5.0f, 4.5f, 4.0f };

static float lerp_table(const float *t, float x) {
    if (x <= 1) return t[1];
    if (x >= 9) return t[9];
    int i = (int)x;
    float f = x - i;
    return t[i] * (1 - f) + t[i + 1] * f;
}

// Twilight brightens the sky: ~ -0.8 SB mag per degree of sun altitude above -18.
static float twilight_brightening(double sun_alt) {
    if (sun_alt <= -18.0) return 0.0f;
    double d = sun_alt + 18.0;
    return (float)(d * d * 0.055 + d * 0.25); // gentle then steep
}

// Moonlight: up to ~3.4 mag of zenith sky brightening at full moon overhead.
static float moon_brightening(const SkyState *s) {
    if (s->moon_alt_deg <= 0 || s->moon_illum <= 0.02f) return 0;
    float up = sinf(s->moon_alt_deg * 0.017453f);
    return s->moon_illum * powf(up, 0.6f) * 3.4f;
}

float sky_background_sb(const SkyState *s) {
    float sb = lerp_table(BORTLE_SB, s->bortle);
    sb -= twilight_brightening(s->sun_alt_deg);
    sb -= moon_brightening(s);
    sb += (s->transparency - 1.0f) * 0.3f; // haze scatters light INTO the beam
    return sb;
}

float sky_nelm(const SkyState *s) {
    float nelm = lerp_table(BORTLE_NELM, s->bortle);
    // Couple NELM to the same twilight term via ~0.5 mag NELM per SB mag.
    nelm -= twilight_brightening(s->sun_alt_deg) * 0.5f;
    nelm -= moon_brightening(s) * 0.5f;
    nelm -= (1.0f - s->transparency) * 1.2f;
    return nelm;
}

float sky_filter_star_loss(FilterId f) {
    switch (f) {
        case FILT_MOON: return 1.0f;
        case FILT_UHC:  return 1.6f;
        case FILT_OIII: return 2.6f;
        default:        return 0.0f;
    }
}

// Filter effect on the sky background (darkening, in SB mags).
static float filter_bg_gain(FilterId f) {
    switch (f) {
        case FILT_MOON: return 1.0f;
        case FILT_UHC:  return 1.4f;
        case FILT_OIII: return 2.0f;
        default:        return 0.0f;
    }
}

// Filter effect on a DSO's light by type (loss in mags; emission nebulae pass).
static float filter_dso_loss(FilterId f, const char *type) {
    bool emission = !strcmp(type, "EN") || !strcmp(type, "PN") || !strcmp(type, "SNR");
    switch (f) {
        case FILT_MOON: return 1.0f;
        case FILT_UHC:  return emission ? 0.3f : 1.6f;
        case FILT_OIII: return emission ? 0.5f : 2.6f;
        default:        return 0.0f;
    }
}

float sky_telescopic_limit(const SkyState *s, const Loadout *l, const Optics *o) {
    float nelm = sky_nelm(s);
    // Aperture gain over the 7mm dark-adapted pupil.
    float gain = 5.0f * log10f(l->scope->aperture_mm / 7.0f);
    // Magnification darkens the background, pulling faint stars out — worth up
    // to ~1 mag as exit pupil shrinks toward 1mm, then seeing bloat costs you.
    float ep = o->exit_pupil_mm;
    float mag_bonus = ep >= 7 ? 0 : 0.9f * (1.0f - (ep - 1.0f) / 6.0f);
    if (mag_bonus > 0.9f) mag_bonus = 0.9f;
    if (mag_bonus < 0) mag_bonus = 0;
    float seeing_penalty = s->seeing_arcsec > 3.0f ? (s->seeing_arcsec - 3.0f) * 0.15f : 0;
    return nelm + gain + mag_bonus - seeing_penalty - sky_filter_star_loss(l->filter);
}

float sky_eyepiece_bg_sb(const SkyState *s, const Loadout *l, const Optics *o) {
    float sb = sky_background_sb(s);
    // Exit pupil below the eye's 7mm dims surface brightness for background and
    // object alike: 5*log10(7/p) mags darker.
    float p = o->exit_pupil_mm;
    if (p < 7.0f) sb += 5.0f * log10f(7.0f / p);
    sb += filter_bg_gain(l->filter);
    return sb;
}

float sky_dso_visibility(const SkyState *s, const Loadout *l, const Optics *o,
                         const Dso *d) {
    // Object surface brightness from total mag spread over its ellipse.
    float area_arcmin2 = 3.14159f * (d->maj * 0.5f) * (d->min * 0.5f);
    if (area_arcmin2 < 0.01f) area_arcmin2 = 0.01f;
    float sb_obj = d->mag + 2.5f * log10f(area_arcmin2 * 3600.0f); // mag/arcsec^2

    // Light gathered by aperture vs naked eye brightens the *apparent* object
    // at fixed apparent size; in SB terms both object and sky dim with exit
    // pupil, so contrast is fixed — what magnification buys is apparent SIZE.
    float sb_bg = sky_eyepiece_bg_sb(s, l, o);
    sb_obj += (1.0f - s->transparency) * 1.0f;
    sb_obj += filter_dso_loss(l->filter, d->type);
    float p = o->exit_pupil_mm;
    if (p < 7.0f) sb_obj += 5.0f * log10f(7.0f / p);

    float contrast = sb_bg - sb_obj; // >0: object brighter than sky (in mags)

    // Detection threshold falls with apparent size (bigger = easier), rises as
    // the background goes very dark (rod vision starves). Tuned heuristic in
    // the spirit of Clark/Blackwell data.
    float app_diam_deg = (d->maj / 60.0f) * o->mag; // apparent size at the eye
    float size_gain = 1.1f * log10f(app_diam_deg / 0.1f + 0.05f);
    // Rod vision starves as the field goes very dark (over-magnified view).
    float dark_penalty = sb_bg > 22.5f ? (sb_bg - 22.5f) * 0.45f : 0;

    return contrast + size_gain - dark_penalty + s->dso_vis_offset;
}
