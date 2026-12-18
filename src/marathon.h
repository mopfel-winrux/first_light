#ifndef MARATHON_H
#define MARATHON_H

#include "catalog.h"
#include "config.h"
#include "journal.h"
#include <stdbool.h>

// Messier Marathon (SPEC 14 C1): the real one-night score attack. A March
// new-moon night, dusk to dawn, all 110 — selectable from the main menu,
// completely outside the three save slots. The run borrows the session
// engine with an in-memory (ephemeral) Journal; nothing touches the save
// files or the observation CSVs. Only marathon_best.txt (N + date) persists.

#define MAR_NNIGHTS 3

typedef struct {
    bool active;            // a run is in progress (game.c gates on this)
    int night_i;            // briefing: chosen night 0..MAR_NNIGHTS-1
    int gear;               // briefing: 0 = the classic rig, 1..3 = save slot
    long night;             // floor(JD) of the chosen night
    double start_jd;        // session start (dusk)
    // score card (filled by marathon_finish)
    int score, total;
    double end_jd;
    char rush_missed[96];   // evening-rush ids that got away ("M74, M77")
    int nmissed_other;      // further unlogged objects that set unseen
    int prev_best;          // best run on file before tonight (0 = none)
    char prev_best_date[16];
    bool new_best;
} Marathon;

void marathon_reset(Marathon *m);

// floor(JD) of marathon night i (deterministic historical-style dates,
// each verified < 1% moon illumination by the game's own astro_moon_phase).
long marathon_night_jd(int i);

// "2026-03-19   moon 1%" for the briefing rows.
void marathon_night_label(int i, char *buf, int cap);

// Messier objects logged in this journal (the score).
int marathon_count(const Catalog *cat, const Journal *j);

// Briefing screen frame. Returns 0 = stay, 1 = start the run, -1 = back.
int marathon_brief_frame(Marathon *m);

// In-run top-strip HUD: count, time to dawn, the three unlogged Messiers
// setting within 90 minutes (the marathon skill).
void marathon_hud(const Marathon *m, const Catalog *cat, const Journal *j,
                  const Config *cfg, double jd, double dawn_jd);

// Settle the score card: count, the ones that got away, marathon_best.txt.
void marathon_finish(Marathon *m, const Catalog *cat, const Journal *j,
                     const Config *cfg, double jd);

// Score card frame. Returns true when dismissed (Continue / Enter).
bool marathon_card_frame(const Marathon *m, const Config *cfg);

#endif
