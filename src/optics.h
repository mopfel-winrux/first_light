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

// Append-only: FilterId indexes persist in save files (owned_filters bits).
typedef enum { FILT_NONE, FILT_MOON, FILT_UHC, FILT_OIII, FILT_ORANGE,
               FILT_COUNT } FilterId;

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

// Index/mask contracts for OPTICS_SCOPES — owned_scopes bits are persisted
// in save files, so the table is append-only.
enum {
    SCOPE_IDX_BINO_7X50 = 10,
    SCOPE_IDX_BINO_15X70 = 11,
    SCOPE_IDX_NAKED_EYE = 12,
};
#define SCOPE_MASK_TELESCOPES 0x7Fu   // the personally-ownable tube ladder
#define SCOPE_MASK_BINOS ((1u << SCOPE_IDX_BINO_7X50) | (1u << SCOPE_IDX_BINO_15X70))
#define SCOPE_MASK_EYE (1u << SCOPE_IDX_NAKED_EYE)
#define scope_is_eye(s) ((s)->fixed_mag == 1)

extern const Scope OPTICS_SCOPES[];
extern const int OPTICS_NSCOPES;

// Bitmask of club instruments, derived from the table's .club flags.
unsigned optics_club_mask(void);
extern const Eyepiece OPTICS_EYEPIECES[];
extern const int OPTICS_NEYEPIECES;
extern const char *OPTICS_FILTER_NAMES[FILT_COUNT];

Optics optics_derive(const Loadout *l, bool realistic_orientation);

#endif
