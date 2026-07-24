#ifndef JOURNAL_H
#define JOURNAL_H

#include "catalog.h"
#include "optics.h"
#include <stdbool.h>

// Observation log + RP (SPEC 6). Persists to observations.csv next to
// settings.cfg; the full save system arrives in M3.
//
// Multiple objects sharing the eyepiece field accrue dwell simultaneously —
// each tracked target has its own clock and its own Log action.

#define JOURNAL_MAX_TRACK 4

typedef struct {
    const Dso *dso;
    double dwell_s;
    float vis;      // last potential-visibility score (feeds RP difficulty)
    float rate;     // current dwell speed multiplier (display)
    bool seen;      // touched this frame (reconciliation flag)
} Track;

typedef struct {
    char logged_ids[512][16]; // ids ever logged (for first-time bonus)
    int nlogged;
    long rp;                  // lifetime earned
    Track track[JOURNAL_MAX_TRACK];
    int ntrack;
    double dwell_need_s;
    char path[32];            // this save's logbook file
} Journal;

void journal_init(Journal *j, const char *path);
bool journal_ever_logged(const Journal *j, const char *id);

// Per-frame protocol from the eyepiece:
//   journal_frame_begin(j);
//   for each qualifying DSO: journal_observe(j, d, vis, focused ? dt : 0);
//   journal_frame_end(j);   // drops targets that left the field
void journal_frame_begin(Journal *j);
void journal_observe(Journal *j, const Dso *d, float vis, double sim_dt,
                     float rate);
void journal_frame_end(Journal *j);

bool journal_is_tracked(const Journal *j, const Dso *d);
bool journal_ready_i(const Journal *j, int i);

// Commit tracked entry i: computes RP, appends to file, removes the entry.
// rp_mult scales the payout (detail-spotting bonus; 1.0 = plain log).
long journal_log_i(Journal *j, int i, double jd,
                   const Loadout *l, float bortle, float seeing, float rp_mult);

// Non-observation award (e.g. learning a constellation): appends a row,
// marks id as earned (one-time), adds RP. Returns rp, or 0 if already earned.
long journal_award(Journal *j, double jd, const char *id, long rp,
                   const char *what);

#endif
