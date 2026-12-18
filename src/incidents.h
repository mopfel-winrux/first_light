#ifndef INCIDENTS_H
#define INCIDENTS_H

#include "weather.h"
#include <stdbool.h>

// The incident deck (SPEC 14 B6): deterministic per-night texture events.
// ~1 in 3 nights draws one incident, rolled from fl_hash2(night, seed^0x1DEC);
// which one depends on conditions (humid -> dew, cold + motor -> battery sag,
// home site -> headlights; a satellite or wildlife anywhere). No fail states —
// anecdotes with small mechanical teeth.

typedef enum {
    INC_NONE = 0,
    INC_DEW,        // optics fog from 2-4h in: up to -0.8 lim mag over ~1h
    INC_BATTERY,    // cold drive battery: tracking drift doubles after ~3h
    INC_HEADLIGHTS, // a car sweeps the yard: -1.5 lim mag, rebuilt over 10 min
    INC_SATELLITE,  // a bright point crosses the eyepiece field, once
    INC_WILDLIFE,   // pure audio/toast texture
} IncidentKind;

typedef struct {
    IncidentKind kind;
    bool prevented;       // dew rolled but the dew heater is on the tube
    double onset_jd;      // when the night notices
    double duration_days; // active window (dew/battery hold until dawn)
    float peak_mag;       // limiting-magnitude penalty at full strength
    float drift_mult;     // tracking-drift multiplier once active (battery)
} Incident;

// Roll tonight's incident. Deterministic in (night, world_seed); weather,
// site (home_site true at the home yard), mount level and owned accessories
// only gate which cards are in the deck.
Incident incident_for_night(long night, unsigned world_seed, const Weather *w,
                            bool home_site, int mount_level, unsigned owned_acc);

// What the incident does to THIS moment of the night.
typedef struct {
    float lim_penalty_mag; // subtract from limiting magnitude (>= 0)
    float drift_mult;      // multiply tracking drift (1 = normal)
    bool bloom;            // dewed optics: draw the soft halo over the view
    bool sat_window;       // the satellite is due across the field right now
} IncidentNow;

void incident_apply(const Incident *inc, double jd, IncidentNow *out);

// One-liners for the toast at onset and the dawn summary's notes column.
// Both return "" for INC_NONE.
const char *incident_toast(const Incident *inc);
const char *incident_summary_note(const Incident *inc);

#endif
