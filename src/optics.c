#include <stdbool.h>
#include "optics.h"

// SPEC 5: the personal ladder plus the three club instruments.
const Scope OPTICS_SCOPES[] = {
    { "60mm f/12 achromat",      SCOPE_REFRACTOR,     60,  720, false },
    { "80mm f/7.5 ED refractor", SCOPE_REFRACTOR,     80,  600, false },
    { "114mm f/8 Newtonian",     SCOPE_NEWTONIAN,    114,  912, false },
    { "150mm f/8 Dobsonian",     SCOPE_NEWTONIAN,    150, 1200, false },
    { "200mm f/6 Dobsonian",     SCOPE_NEWTONIAN,    200, 1200, false },
    { "127mm f/12 Maksutov",     SCOPE_CATADIOPTRIC, 127, 1540, false },
    { "250mm f/4.7 Newtonian",   SCOPE_NEWTONIAN,    250, 1175, false },
    { "Club 24\" f/5 Newtonian", SCOPE_NEWTONIAN,    610, 3048, true },
    { "Club 8\" f/15 Alvan Clark", SCOPE_REFRACTOR,  203, 3048, true },
    { "Club 16\" f/10 Cassegrain", SCOPE_CATADIOPTRIC, 406, 4064, true },
    { "7x50 binoculars",  SCOPE_BINO, 50, 0, false, 7, 50 },
    { "15x70 binoculars", SCOPE_BINO, 70, 0, false, 15, 65 },
    { "Naked eye",        SCOPE_BINO, 7, 0, false, 1, 60 },
};
const int OPTICS_NSCOPES = sizeof OPTICS_SCOPES / sizeof *OPTICS_SCOPES;

const Eyepiece OPTICS_EYEPIECES[] = {
    { "32mm Plossl", 32, 50 },
    { "25mm Plossl", 25, 50 },
    { "10mm Plossl", 10, 50 },
    { "6mm Plossl",   6, 50 },
    { "24mm 82deg",  24, 82 },
    { "13mm 82deg",  13, 82 },
    { "8mm 82deg",    8, 82 },
};
const int OPTICS_NEYEPIECES = sizeof OPTICS_EYEPIECES / sizeof *OPTICS_EYEPIECES;

const char *OPTICS_FILTER_NAMES[FILT_COUNT] = { "none", "Moon ND", "UHC", "OIII",
                                                "#21 orange" };

Optics optics_derive(const Loadout *l, bool realistic_orientation) {
    Optics o;
    if (l->scope->fixed_mag > 0) { // binoculars: fixed optics, erect image
        o.mag = l->scope->fixed_mag;
        o.tfov_deg = l->scope->fixed_afov / o.mag;
        o.exit_pupil_mm = l->scope->aperture_mm / o.mag;
        o.flip_x = false;
        o.flip_y = false;
        return o;
    }
    o.mag = l->scope->focal_mm / l->ep->focal_mm;
    o.tfov_deg = l->ep->afov_deg / o.mag;
    o.exit_pupil_mm = l->scope->aperture_mm / o.mag;
    o.flip_x = false;
    o.flip_y = false;
    if (realistic_orientation) {
        if (l->scope->kind == SCOPE_NEWTONIAN) {
            o.flip_x = o.flip_y = true;    // rotated 180
        } else {
            o.flip_x = true;               // star diagonal: mirrored
        }
    }
    return o;
}

unsigned optics_club_mask(void) {
    unsigned m = 0;
    for (int i = 0; i < OPTICS_NSCOPES; i++)
        if (OPTICS_SCOPES[i].club) m |= 1u << i;
    return m;
}
