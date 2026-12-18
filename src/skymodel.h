#ifndef SKYMODEL_H
#define SKYMODEL_H

#include "optics.h"
#include "catalog.h"

// The visibility engine (SPEC 3). Everything visible is computed:
// sky surface brightness -> naked-eye limit -> telescopic limits -> per-object
// contrast. Units: surface brightness (SB) in mag/arcsec^2 (bigger = darker).

typedef struct {
    double sun_alt_deg;     // twilight state
    float bortle;           // current site value (float: dark-site trips lerp)
    float seeing_arcsec;    // tonight's seeing FWHM
    float transparency;     // 0..1, 1 = photometric (M3 weather; fixed for now)
    float dso_vis_offset;   // detection-threshold fudge (settings.cfg, ~0.3)
    float moon_alt_deg;     // moonlight washes out the sky when it's up
    float moon_illum;       // 0..1
    float limit_bonus_mag;  // observer steadiness (observing chair: +0.2)
} SkyState;

// Zenith sky surface brightness for the state (mag/arcsec^2).
float sky_background_sb(const SkyState *s);

// Naked-eye limiting magnitude for the state.
float sky_nelm(const SkyState *s);

// Stellar limiting magnitude through a loadout.
float sky_telescopic_limit(const SkyState *s, const Loadout *l, const Optics *o);

// Background SB as seen in the eyepiece (exit-pupil dimming + filter).
float sky_eyepiece_bg_sb(const SkyState *s, const Loadout *l, const Optics *o);

// Visibility of an extended object: returns a contrast score in "magnitudes
// above detection threshold". <= 0 invisible; ~0..1 averted-vision only;
// > 2 easy. Handles filter response by DSO type.
float sky_dso_visibility(const SkyState *s, const Loadout *l, const Optics *o,
                         const Dso *d);

// Filter attenuation applied to STARS (and star-like points), in magnitudes.
float sky_filter_star_loss(FilterId f);

#endif
