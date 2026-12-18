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
    nelm += s->limit_bonus_mag; // seated, braced observer (observing chair)
    return nelm;
}

float sky_filter_star_loss(FilterId f) {
    switch (f) {
        case FILT_MOON:   return 1.0f;
        case FILT_UHC:    return 1.6f;
        case FILT_OIII:   return 2.6f;
        case FILT_ORANGE: return 0.7f; // #21: passes red/orange, cuts blue
        default:          return 0.0f;
    }
}

// Filter effect on the sky background (darkening, in SB mags).
static float filter_bg_gain(FilterId f) {
    switch (f) {
        case FILT_MOON:   return 1.0f;
        case FILT_UHC:    return 1.4f;
        case FILT_OIII:   return 2.0f;
        case FILT_ORANGE: return 0.6f;
        default:          return 0.0f;
    }
}

// Filter effect on a DSO's light by type (loss in mags; emission nebulae pass).
static float filter_dso_loss(FilterId f, const char *type) {
    bool emission = !strcmp(type, "EN") || !strcmp(type, "PN") || !strcmp(type, "SNR");
    switch (f) {
        case FILT_MOON:   return 1.0f;
        case FILT_UHC:    return emission ? 0.3f : 1.6f;
        case FILT_OIII:   return emission ? 0.5f : 2.6f;
        case FILT_ORANGE: return 0.9f; // a planetary tool; DSOs just dim
        default:          return 0.0f;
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
    // Centrally condensed objects (galaxy bulges, globular cores) put most
    // of their light inside a fraction of the catalog isophote, which is
    // what the eye actually detects (M31 naked-eye = its core, not 3 deg).
    float conc = 1.0f;
    if (!strcmp(d->type, "GAL") || !strcmp(d->type, "GC")) conc = 0.35f;
    float area_arcmin2 = 3.14159f * (d->maj * 0.5f) * (d->min * 0.5f) * conc;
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
    // the spirit of Clark/Blackwell data. The reference size sits near 0.5
    // deg: naked-eye and binocular views leave most catalog objects tiny,
    // which is what makes magnification (a telescope) worth buying.
    float app_diam_deg = (d->maj / 60.0f) * o->mag; // apparent size at the eye
    float size_gain = 1.8f * log10f(app_diam_deg / 0.6f + 0.02f);
    if (size_gain > 1.3f) size_gain = 1.3f; // past "fills the view" nothing improves
    // Rod vision starves as the field goes very dark (over-magnified view).
    float dark_penalty = sb_bg > 22.5f ? (sb_bg - 22.5f) * 0.45f : 0;

    // Photon budget: more aperture means the eye works at better S/N on the
    // same contrast, i.e. real large-scope "it just shows you more".
    float ap_gain = 0.30f * log10f(l->scope->aperture_mm / 7.0f);

    // Integrated brightness against the aperture's EXTENDED-object budget:
    // surface-brightness contrast is necessary but not sufficient — a 60mm
    // simply does not collect enough photons from a mag-11 galaxy, whatever
    // its SB. The extended limit grows slower than the stellar one (~half
    // the log-aperture slope: magnification spreads the extra light), which
    // is the real reason aperture ladders exist.
    float lim_ext = sky_nelm(s) + 3.0f * log10f(l->scope->aperture_mm / 7.0f);
    float adj_mag = d->mag + (1.0f - s->transparency) * 1.0f
                  + filter_dso_loss(l->filter, d->type);
    float faint_pen = adj_mag - (lim_ext - 1.6f);
    if (faint_pen < 0) faint_pen = 0;
    faint_pen *= 1.8f;

    // Per-type detection offsets: diffuse, uneven light (galaxies, remnants,
    // reflection haze) is harder than the uniform-disk model admits; open
    // clusters resolve into stars and announce themselves.
    float type_off = 0;
    if      (!strcmp(d->type, "GAL")) type_off = -0.55f;
    else if (!strcmp(d->type, "SNR")) type_off = -0.45f;
    else if (!strcmp(d->type, "RN"))  type_off = -0.5f;
    else if (!strcmp(d->type, "EN"))  type_off = -0.15f;
    else if (!strcmp(d->type, "OC"))  type_off = 0.25f;
    else if (!strcmp(d->type, "GC") && l->scope->aperture_mm >= 300.0f)
        type_off = 0.5f; // big glass resolves the core right out of the sky

    // The unaided eye scans with its full field, fully dark-adapted, free of
    // transmission losses and eye-placement strain: a modest edge that keeps
    // the bright showpieces naked-eye catches, as they are in life.
    float eye_bonus = scope_is_eye(l->scope) ? 0.45f : 0.0f;

    float vis = contrast + size_gain + ap_gain + eye_bonus - dark_penalty
              - faint_pen + type_off + s->dso_vis_offset;

    // Moonlight washes out an object's faint wings, not its core. The
    // uniform-ellipse SB above treats M42 as its whole 65' isophote, so a
    // gibbous moon's ~2-3 mag of sky brightening drove showpieces below the
    // cull — when in life a 6" shows M42's Huygens core on any moonlit night.
    // Give back part of the moon's contrast penalty in proportion to the
    // object's integrated-brightness margin over the MOONLIT extended-object
    // budget (the same quantity faint_pen is built on): bright condensed
    // showpieces degrade to glimpse/seen tier instead of vanishing, while a
    // faint low-SB galaxy has no margin, gets no relief, and still dies —
    // that part is real. Relief is capped below 1 so moonlight always costs
    // something.
    float mb = moon_brightening(s);
    if (mb > 0) {
        float margin = (lim_ext - 1.6f) - adj_mag; // photon budget to spare
        float resist = margin * 0.25f;
        if (resist > 0.75f) resist = 0.75f;
        if (resist > 0) vis += mb * resist;
    }

    // An object that subtends only a few arcminutes at the eye is a fuzzy
    // star no matter how high its surface brightness: you can see it, you
    // cannot HOLD it. Caps the attainable view quality until magnification
    // makes it an object — this is why a 7x50 "detects" M57 and a telescope
    // observes it.
    float hold_cap = 1.6f * (app_diam_deg - 0.15f);
    if (vis > hold_cap) vis = hold_cap;

    return vis;
}
