#ifndef JOURNAL_H
#define JOURNAL_H

#include "catalog.h"
#include "optics.h"
#include <stdbool.h>

// Observation log + RP (SPEC 6): the append-only ledger of everything seen.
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

// Personal-best view of a logged object (SPEC 13.4). Derived from the CSV
// ledger at load — never saved. score <= -1e8 means "no eyepiece log yet"
// (award rows and pre-13.4 non-observation rows don't set one).
typedef struct {
    float score;
    float ap_mm, bortle, seeing; // the conditions that set the record
} BestView;

// Dedup-ledger capacity. Static content is ~600 ids; per-night bonus rows
// never consume slots (journal_id_is_bonus), so this is lifetime headroom.
#define JOURNAL_MAX_IDS 2048

// Seasonal return (2026-12-18): an object not logged for a full season has
// earned a fresh look — the first log of a new ~90-day apparition pays half
// its first-light value instead of re-log chaff. The second-act income.
#define JOURNAL_SEASON_DAYS 90.0
#define JOURNAL_SEASON_FRAC 0.5

typedef struct {
    char logged_ids[JOURNAL_MAX_IDS][16]; // ids ever logged (first-time bonus)
    BestView best[JOURNAL_MAX_IDS]; // PB per id, index-aligned with logged_ids
    double seen_jd[JOURNAL_MAX_IDS]; // latest eyepiece log per id (0 = none)
    int nlogged;
    long rp;                  // lifetime earned
    Track track[JOURNAL_MAX_TRACK];
    int ntrack;
    double dwell_need_s;
    double best_view_frac;    // PB re-log pays this x the first-time RP
    float special_mult;       // tonight's-special RP multiplier
    char special_id[16];      // tonight's featured target ("" = none)
    bool marathon;            // March new-moon night: 2x Messier logs (13.8)
    // Well-presented limb features tonight (SPEC 14 C2 pseudo-libration):
    // lunar logs of these ids pay first-time-style x2, non-stacking with
    // the special/marathon multipliers (max wins, same evmult pattern).
    char libration_ids[3][16];
    int nlibration;
    bool last_best_view;      // set on a PB re-log; caller shows the stinger
    bool last_seasonal;       // set on a new-apparition re-log (stinger too)
    // View-quality RP tiers (SPEC 14 A3): a glimpse is not an observation.
    // Thresholds compare against the track's potential visibility.
    float rp_glimpse_vis;     // below this: "glimpsed", pays rp_glimpse_frac
    float rp_seen_vis;        // below this: "seen", pays rp_seen_frac
    float rp_glimpse_frac;
    float rp_seen_frac;
    double rp_multiplier;     // global RP scale (settings.cfg)
    bool ephemeral;           // in-memory only: never appends to the CSV
                              // (Marathon Mode runs; defaults false)
    char path[32];            // this save's logbook file
} Journal;

// Per-night bonus rows (e.g. the retired "streak-N<night>" awards) carry
// unique ids that pay once but never occupy dedup-ledger slots.
bool journal_id_is_bonus(const char *id);

void journal_init(Journal *j, const char *path);
bool journal_ever_logged(const Journal *j, const char *id);

// The per-log view score: computable live at log time AND from a replayed
// CSV row (aperture from the scope column, bortle/seeing columns, quality =
// the quiz multiplier — 1.0 for rows predating that column).
float journal_view_score(float ap_mm, float bortle, float seeing, float quality);

// Personal-best view for id, or NULL if it has no eyepiece log on record.
const BestView *journal_best_view(const Journal *j, const char *id);

// JD of the latest log of id (0 if never) — the seasonal-return clock.
double journal_last_seen(const Journal *j, const char *id);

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
