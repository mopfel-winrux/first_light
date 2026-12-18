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

#define PROGS_N 13
#define PROGS_NACH 10
#define PROGS_IDX_M110 2     // PROG_M110's slot in PROGS_DEFS

typedef struct {
    const char *id;      // award id in the ledger (<= 15 chars)
    const char *name;
    long reward;
    int target;

} ProgramDef;

// Caldwell cross-reference (SPEC 14 C3): catalog ids that are Caldwell
// objects, with their real Caldwell numbers, ordered by number. Northern
// subset only — Caldwell objects that never rise at 34.7N are left out.
// C14 (the Double Cluster) has two member ids; a log of either counts.
typedef struct {
    int num;             // Caldwell number
    const char *id;      // dso.csv id
} CaldwellTag;
#define PROGS_NCALDTAGS 36   // table rows (C14 appears twice)
#define PROGS_NCALD 35       // distinct Caldwell numbers in the game
extern const CaldwellTag PROGS_CALDWELL[PROGS_NCALDTAGS];

// Herschel sampler (SPEC 14 C3): 40 of the Herschel 400, all of them
// NGC objects already present in dso.csv. A progress bar, not a wall.
#define PROGS_NHERSCHEL 40
extern const char *const PROGS_HERSCHEL[PROGS_NHERSCHEL];

// The full Herschel 400 (second-act content drop, 2026-12-18): every member
// the game carries, as dso.csv ids (Messier ids where the NGC number is a
// Messier object; NGC 650+651 are the two halves of M76 and count as one).
// 396 of the 400 ship — NGC 136, 2024 and 2126 lack a trustworthy catalog
// magnitude and are left out rather than invented. Open from night one.
#define PROGS_NH400 396
extern const char *const PROGS_H400[PROGS_NH400];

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
