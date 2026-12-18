#ifndef PROGRAMS_H
#define PROGRAMS_H

#include "journal.h"
#include "catalog.h"
#include "save.h"
#include <stdbool.h>

// Observing programs + achievements (SPEC 13.8 / 13.9). Everything here is
// DERIVED — programs from the replayed journal + learned constellations,
// achievements from a scan of the observation ledger itself. No save keys.
// Completions pay out through journal_award (one-time, deduped by id, and
// persisted as ledger rows), so old logbooks upgrade cleanly on load and
// nothing ever re-awards.

#define PROGS_N 8
#define PROGS_NACH 10

typedef struct {
    const char *id;      // award id in the ledger (<= 15 chars)
    const char *name;
    long reward;
    int target;
} ProgramDef;

typedef struct {
    const char *id;      // award id in the ledger (<= 15 chars)
    const char *name;
    const char *desc;
} AchDef;

extern const ProgramDef PROGS_DEFS[PROGS_N];
extern const AchDef PROGS_ACH[PROGS_NACH];
#define PROGS_ACH_RP 50

typedef struct {
    int count[PROGS_N];           // live progress toward each target
    bool done[PROGS_N];           // certificate earned (award row in ledger)
    char done_date[PROGS_N][12];  // completion date, from the award row
    bool ach[PROGS_NACH];         // achievements earned
    int nights;                   // distinct observing nights in the ledger
    long sig;                     // journal change detection
    bool primed;                  // first scan done (it awards but stays quiet)
} Programs;

void progs_reset(Programs *p);

// Re-derives when the journal changed and awards anything newly complete.
// Returns flags: 1 = something earned (toast text written to out, ring the
// ding), 2 = Messier 110 just completed (trigger the ceremony). The first
// poll after a reset upgrades old ledgers silently (awards, no fanfare).
int progs_poll(Programs *p, Journal *j, const Catalog *cat, const Save *sv,
               double jd, double lon_deg, char *out, int out_cap);

// Certificates already earned in a logbook file (menu save-slot shelf).
int progs_cert_count(const char *obs_path);

// Lifetime "nights under the stars": distinct calendar nights with at least
// one real observation in the ledger (SPEC 14 C6 — the counter that replaced
// the streak bonus). Valid after any progs_poll.
int progs_lifetime_nights(const Programs *p);

#endif
