#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

// Everything we expect to balance-test lives here, not in code (SPEC 9a).
typedef struct {
    double latitude;            // deg, +N
    double longitude;           // deg, +E
    int home_bortle;            // 1..9, live-adjustable
    int darksite_bortle;        // club dark-site sky quality
    int darksite_cost_rp;       // dark-site trip cost per night (fuel money)
    double time_scale_chart;    // sim seconds per real second in chart view
    double time_scale_chart_min;// chart-speed floor in the game (SPEC 13.3)
    double time_scale_eyepiece; // ... in eyepiece view (1 = real time)
    int window_w, window_h;
    bool fullscreen;            // start fullscreen (F11 toggles, persisted)
    // 0 = start at the real current time; otherwise ISO date parsed to JD
    double start_jd;
    double seeing_arcsec;       // sandbox seeing (the game rolls weather nightly)
    double reddot_error_deg;    // pointing scatter of the red-dot finder
    bool realistic_orientation; // Newtonian 180-rotation / diagonal mirror
    double log_dwell_seconds;   // sim-seconds on target before logging allowed
    double dso_vis_offset;      // DSO detection threshold fudge (lower = harder)
    double averted_gain_mag;    // peak averted-vision gain (smooth curve)
    double sound_volume;        // 0..1 effects volume (back-compat name)
    double music_volume;        // 0..1 generated menu/ceremony music
    double ambience_volume;     // 0..1 night ambience bed
    double best_view_frac;      // PB re-log pays this x first-time RP (13.4)
    double special_mult;        // tonight's-special RP multiplier (13.1)
    // SPEC 14 A3: view-quality RP tiers + the global economy/feel scales.
    // (streak_bonus_pct is gone with the streak bonus, C6; old settings.cfg
    // lines with it still load — unknown keys are ignored.)
    double rp_glimpse_vis;      // below this potential vis: "glimpsed"
    double rp_seen_vis;         // below this: "seen"; above: held steady
    double rp_glimpse_frac;     // glimpsed log pays this x
    double rp_seen_frac;        // seen log pays this x
    double rp_multiplier;       // global RP scale
    double drift_multiplier;    // scales mount drift (0 = training wheels)
    double seeing_strength;     // scales seeing blur/wobble amplitude
} Config;

void config_defaults(Config *c);
bool config_load(Config *c, const char *path); // returns false if file missing
// Rewrite path with current values, preserving unknown lines/comments.
void config_save(const Config *c, const char *path);

#endif
