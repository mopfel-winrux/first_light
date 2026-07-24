#ifndef EYEPIECE_H
#define EYEPIECE_H

#include "catalog.h"
#include "config.h"
#include "optics.h"
#include "skymodel.h"
#include "mount.h"
#include "journal.h"

typedef struct {
    float focus_pos;    // knob position 0..1
    float focus_sharp;  // where this eyepiece happens to be sharp (changes on swap)
    float wobble_t;     // seeing animation clock
    // detail-spotting quiz (optional log step)
    bool quiz_open;
    const Dso *quiz_dso;
    int quiz_n;
    char quiz_label[5][40];
    bool quiz_real[5], quiz_pick[5];
} EyepieceState;

void eyepiece_init(EyepieceState *e, unsigned seed);
void eyepiece_on_swap(EyepieceState *e, unsigned seed); // eyepiece changed: refocus!

// UI actions the player clicked this frame; caller applies them.
typedef struct {
    int select_ep;      // -1, or eyepiece index to switch to
    int select_filter;  // -1, or FilterId to switch to
    int cycle_scope;    // -1 prev / +1 next / 0 none
    bool to_chart;
    bool sync_clicked;  // GoTo sync requested with a target centered
    const Dso *logged;  // object logged this frame (for the knowledge layer)
} EyepieceActions;

// Input + render for one frame. sim_dt is simulation seconds elapsed.
// owned_* masks decide which gear shows in the rail (sandbox passes ~0u).
// rp_spent is subtracted for display so the rail shows AVAILABLE RP, matching
// the calendar/shop (the journal itself tracks lifetime earnings).
// Returns the RP earned this frame (0 unless an observation was logged).
long eyepiece_frame(EyepieceState *e, const Catalog *cat, const Config *cfg,
                    const SkyState *sky, Mount *mnt, const Loadout *l,
                    Journal *jr, double jd, double sim_dt,
                    unsigned owned_eps, unsigned owned_filters, long rp_spent,
                    bool goto_available, unsigned owned_acc, EyepieceActions *act);

#endif
