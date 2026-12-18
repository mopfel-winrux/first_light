#ifndef MOUNT_H
#define MOUNT_H

#include <stdbool.h>

// Mount progression (SPEC 4). Manual alt-az: tube fixed in alt/az, sky drifts.
// Manual EQ: nudges run along RA/Dec axes, so one axis counters all drift.
// Motor drive: aim locked to the sky (RA/Dec of date held; drift ~ 0).
// GoTo arrives in the next milestone. Polar-alignment error: ditto.

typedef enum {
    MOUNT_ALTAZ = 0,
    MOUNT_EQ = 1,
    MOUNT_EQ_TRACK = 2,
} MountMode;

typedef struct {
    MountMode mode;
    double aim_az, aim_alt;      // always current (recomputed when tracking)
    double track_ra, track_dec;  // of-date RA/Dec held by the motor drive
    double lst, lat;             // frame context, set by mount_update
    double polar_error_deg;      // residual alignment error -> tracking drift
    double drift_mult;           // settings.cfg drift_multiplier: 1 = real
                                 // sidereal drift, <1 partially holds the
                                 // field for manual mounts (0 = no drift)
    double last_jd;              // for drift integration
    // GoTo slewing (mount_level 3): moves track_ra/dec toward the target.
    bool slewing;
    double slew_ra, slew_dec;
} Mount;

void mount_init(Mount *m);

// Call once per frame before input/drawing: refreshes frame context and, when
// tracking, recomputes aim az/alt from the held RA/Dec.
void mount_update(Mount *m, double jd, double lon_deg, double lat_deg);

// Change mode in place (keeps pointing at the same spot).
void mount_set_mode(Mount *m, MountMode mode);

// Fine slow-motion nudge. Alt-az: daz/dalt. EQ modes: the same inputs run
// along RA (east-west knob) and Dec instead.
void mount_nudge(Mount *m, double daz, double dalt);

// Sight along the tube with the red-dot finder (error_deg of scatter).
void mount_reddot_point(Mount *m, double az, double alt, double error_deg,
                        unsigned seed);

// GoTo: slew to an of-date RA/Dec (caller applies pointing error first).
// Engages tracking; the slew animates over a few seconds in mount_update.
void mount_goto(Mount *m, double ra_od_deg, double dec_deg);

#endif
