// Headless checks for the journal economy (SPEC 6 + 13.1/13.4).
// Run: zig build test-journal
// With an argument: replay that observations CSV and print the RP total
// (for checking real ledgers against an awk sum of the rp column).
#include "journal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails = 0;
static void check_l(const char *what, long got, long want) {
    printf("%-46s got %6ld  want %6ld  %s\n", what, got, want,
           got == want ? "ok" : "FAIL");
    if (got != want) fails++;
}
static void check_b(const char *what, int got, int want) {
    printf("%-46s got %6d  want %6d  %s\n", what, got, want,
           got == want ? "ok" : "FAIL");
    if (got != want) fails++;
}

// Old-format ledger: repeated headers, award rows, an oversized scope field,
// and 8-column observation rows (no quality column).
static const char *FIXTURE =
    "date_utc,id,rp,scope,eyepiece,filter,bortle,seeing\n"
    "2026-07-25T00:15,Jupiter,150,Naked eye,25mm Plossl,none,4.0,2.9\n"
    "date_utc,id,rp,scope,eyepiece,filter,bortle,seeing\n"
    "2026-07-25T01:56,Oph,25,star chart,-,-,0,0\n"
    "2026-07-31T00:00,RECOVERY,3500,restored after data loss - edit this number if you remember better,-,-,0,0\n"
    "2026-07-26T02:19,M7,120,15x70 binoculars,25mm Plossl,none,4.0,2.2\n"
    "2026-07-27T03:00,M7,10,150mm f/8 Dobsonian,25mm Plossl,none,2.0,1.8\n";

// Push a target far enough along the dwell clock to be loggable.
static void dwell(Journal *j, const Dso *d) {
    journal_observe(j, d, 3.0f, 0, 1.0f);      // registers the track
    journal_observe(j, d, 3.0f, 100.0, 1.0f);  // 100 sim-seconds on it
}

int main(int argc, char **argv) {
    if (argc > 1) { // replay an arbitrary ledger, print the derived total
        Journal j;
        journal_init(&j, argv[1]);
        printf("%s: rp %ld, ids %d\n", argv[1], j.rp, j.nlogged);
        return 0;
    }

    // ---- old-ledger replay: totals unchanged, PBs derived ----
    const char *fx = "test_obs_fixture.csv";
    FILE *f = fopen(fx, "w");
    fputs(FIXTURE, f);
    fclose(f);
    Journal j;
    journal_init(&j, fx);
    check_l("old ledger: lifetime RP", j.rp, 150 + 25 + 3500 + 120 + 10);
    check_b("old ledger: ids logged", j.nlogged, 4);
    const BestView *bv = journal_best_view(&j, "M7");
    check_b("M7 has a PB", bv != NULL, 1);
    if (bv) {
        check_l("M7 PB aperture (better sky won)", (long)bv->ap_mm, 150);
        check_l("M7 PB bortle", (long)bv->bortle, 2);
    }
    check_b("award row leaves no PB", journal_best_view(&j, "Oph") == NULL, 1);
    check_b("oversized scope field leaves no PB",
            journal_best_view(&j, "RECOVERY") == NULL, 1);
    remove(fx);

    // ---- log-time economics: x5 first, PB pays frac, else base/6 ----
    const char *lg = "test_obs_log.csv";
    remove(lg);
    journal_init(&j, lg); // fresh empty logbook
    Dso m42;
    memset(&m42, 0, sizeof m42);
    snprintf(m42.id, sizeof m42.id, "M42");
    snprintf(m42.type, sizeof m42.type, "EN");
    Loadout l = { &OPTICS_SCOPES[3], &OPTICS_EYEPIECES[1], FILT_NONE };
    double jd = 2461000.5;

    dwell(&j, &m42); // first light: 15 base x5
    check_l("first log pays x5", journal_log_i(&j, 0, jd, &l, 6.0f, 3.0f, 1.0f), 75);
    check_b("first log is not a PB stinger", j.last_best_view, 0);

    dwell(&j, &m42); // darker sky, steadier air: beats the PB
    check_l("PB re-log pays best_view_frac x first-time",
            journal_log_i(&j, 0, jd + 1, &l, 2.0f, 2.0f, 1.0f), 37);
    check_b("PB re-log raises the stinger", j.last_best_view, 1);
    j.last_best_view = false;

    dwell(&j, &m42); // back at home under the old sky: base/6
    check_l("non-PB re-log pays base/6", journal_log_i(&j, 0, jd + 2, &l, 6.0f, 3.0f, 1.0f), 2);
    check_b("non-PB re-log: no stinger", j.last_best_view, 0);

    snprintf(j.special_id, sizeof j.special_id, "M42"); // tonight's special
    j.special_mult = 2.5f;
    dwell(&j, &m42);
    check_l("special multiplies the payout", journal_log_i(&j, 0, jd + 3, &l, 6.0f, 3.0f, 1.0f), 5);

    // ---- Messier Marathon (13.8): 2x on Messier ids, no stacking ----
    j.special_id[0] = 0;
    j.marathon = true;
    dwell(&j, &m42); // non-PB re-log: base/6 = 2, then marathon x2
    check_l("marathon doubles a Messier log",
            journal_log_i(&j, 0, jd + 4, &l, 6.0f, 3.0f, 1.0f), 4);
    Dso ngc;
    memset(&ngc, 0, sizeof ngc);
    snprintf(ngc.id, sizeof ngc.id, "NGC 253");
    snprintf(ngc.type, sizeof ngc.type, "GAL");
    dwell(&j, &ngc); // 20 base x5 first-time; marathon must NOT touch it
    check_l("marathon ignores non-Messier ids",
            journal_log_i(&j, 0, jd + 4, &l, 6.0f, 3.0f, 1.0f), 100);
    snprintf(j.special_id, sizeof j.special_id, "M42");
    dwell(&j, &m42); // special 2.5x beats marathon 2x — larger applies, once
    check_l("special+marathon take the larger, not both",
            journal_log_i(&j, 0, jd + 5, &l, 6.0f, 3.0f, 1.0f), 5);
    j.marathon = false;
    j.special_id[0] = 0;

    long lived = j.rp;
    Journal j2; // the new 9-column rows must replay to the same lifetime RP
    journal_init(&j2, lg);
    check_l("new-format rows replay to same RP", j2.rp, lived);
    bv = journal_best_view(&j2, "M42");
    check_b("replayed PB exists", bv != NULL, 1);
    if (bv) check_l("replayed PB kept the record night", (long)bv->bortle, 2);
    remove(lg);

    printf(fails ? "\n%d FAILURES\n" : "\nall journal checks passed\n", fails);
    return fails ? 1 : 0;
}
