#ifndef OPTICS_H
#define OPTICS_H

#include <stdbool.h>

// Gear tables and derived optics. All the numbers players reason about:
// magnification = scope_fl / eyepiece_fl
// true FOV      = eyepiece AFOV / magnification
// exit pupil    = aperture / magnification

typedef enum { SCOPE_REFRACTOR, SCOPE_NEWTONIAN, SCOPE_CATADIOPTRIC, SCOPE_BINO } ScopeKind;

typedef struct {
    const char *name;
    ScopeKind kind;
    float aperture_mm;
    float focal_mm;
    bool club;          // club instrument (not personally owned)
    float fixed_mag;    // binoculars: fixed magnification (0 = uses eyepieces)
    float fixed_afov;   // binoculars: apparent field of view
} Scope;

typedef struct {
    const char *name;
    float focal_mm;
    float afov_deg;
} Eyepiece;

typedef enum { FILT_NONE, FILT_MOON, FILT_UHC, FILT_OIII, FILT_COUNT } FilterId;

typedef struct {
    const Scope *scope;
    const Eyepiece *ep;
    FilterId filter;
} Loadout;

typedef struct {
    float mag;
    float tfov_deg;
    float exit_pupil_mm;
    bool flip_x, flip_y;   // eyepiece image orientation vs the sky
} Optics;

extern const Scope OPTICS_SCOPES[];
extern const int OPTICS_NSCOPES;
extern const Eyepiece OPTICS_EYEPIECES[];
extern const int OPTICS_NEYEPIECES;
extern const char *OPTICS_FILTER_NAMES[FILT_COUNT];

Optics optics_derive(const Loadout *l, bool realistic_orientation);

#endif
