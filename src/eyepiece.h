#ifndef EYEPIECE_H
#define EYEPIECE_H

#include "catalog.h"
#include "config.h"
#include "optics.h"
#include "skymodel.h"
#include "mount.h"
#include "journal.h"
#include "sketch.h"

// One spottable detail of the primary target (SPEC 14 A1): a real feature of
// the view that emerges over dwell time and can be clicked ("noted") where it
// actually sits in the field.
#define EP_MAX_DETAILS 5
typedef struct {
    char label[28];    // "a dark dust lane"
    int tag;           // placement code (eyepiece.c internal)
    float emerge;      // dwell fraction at which it becomes perceivable
    Vector2 pos;       // screen position this frame (valid when on_screen)
    bool on_screen;    // placed by the renderer this frame
    bool perceivable;  // emerged + (near threshold) under averted vision
    bool noted;
} EpDetail;

typedef struct {
    float focus_pos;    // knob position 0..1
    float focus_sharp;  // where this eyepiece happens to be sharp (changes on swap)
    float wobble_t;     // seeing animation clock
    float stinger_t;    // "BEST VIEW YET" banner countdown
    const char *stinger_msg; // which banner (best view / seasonal return)
    // detail spotting (the observing minigame, SPEC 14 A1)
    const Dso *det_dso; // primary tracked target the details belong to
    int det_n;
    EpDetail det[EP_MAX_DETAILS];
    int det_bogus;      // notes clicked on empty field
    // sketching (SPEC 14 A2)
    bool sketch_open;
    char sketch_id[16]; // target the open sketch belongs to
    Sketch sketch;
    // sketch-exists cache (avoids a stat per frame)
    char sk_cache_id[16];
    long sk_cache_night;
    int sk_cache_have;  // -1 unknown
} EyepieceState;

void eyepiece_init(EyepieceState *e);
void eyepiece_on_swap(EyepieceState *e, unsigned seed); // eyepiece changed: refocus!

// UI actions the player clicked this frame; caller applies them.
typedef struct {
    int select_ep;      // -1, or eyepiece index to switch to
    int select_filter;  // -1, or FilterId to switch to
    int cycle_scope;    // -1 prev / +1 next / 0 none
    bool to_chart;
    bool sync_clicked;  // GoTo sync requested with a target centered
    char logged_id[16]; // id of the last log committed this frame ("" none)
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
