// Headless checks for the journal economy (SPEC 6 + 13.1/13.4).
// Run: zig build test-journal
// With an argument: replay that observations CSV and print the RP total
// (for checking real ledgers against an awk sum of the rp column).
#include "journal.h"
#include <math.h>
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
    "2026-07-26T04:10,streak-N2461000,55,streak bonus,-,-,0,0\n"
    "2026-07-27T03:00,M7,10,150mm f/8 Dobsonian,25mm Plossl,none,2.0,1.8\n";

// Push a target far enough along the dwell clock to be loggable, at the
// given potential-visibility score (3.0 = comfortably held steady).
static void dwell_v(Journal *j, const Dso *d, float vis) {
    journal_observe(j, d, vis, 0, 1.0f);      // registers the track
    journal_observe(j, d, vis, 100.0, 1.0f);  // 100 sim-seconds on it
}
static void dwell(Journal *j, const Dso *d) { dwell_v(j, d, 3.0f); }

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
    check_l("old ledger: lifetime RP", j.rp, 150 + 25 + 3500 + 120 + 55 + 10);
    check_b("old ledger: ids logged", j.nlogged, 4);
    check_b("streak bonus row holds no dedup slot",
            journal_ever_logged(&j, "streak-N2461000"), 0);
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
    // Pin the tier thresholds the arithmetic below was computed against —
    // these checks test the MECHANISM; live tuning is config.c's business.
    j.rp_glimpse_vis = 0.45f;
    j.rp_seen_vis = 0.80f;
    j.rp_multiplier = 1.0;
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

    // ---- libration rotation (SPEC 14 C2): well-presented limb x2 ----
    Dso cris;
    memset(&cris, 0, sizeof cris);
    snprintf(cris.id, sizeof cris.id, "Mare Crisium");
    snprintf(cris.type, sizeof cris.type, "LUN");
    snprintf(j.libration_ids[0], sizeof j.libration_ids[0], "Mare Crisium");
    j.nlibration = 1;
    dwell(&j, &cris); // base 10 (LUN, untiered) -> x5 -> libration x2
    check_l("well-presented limb feature pays x2",
            journal_log_i(&j, 0, jd + 5, &l, 6.0f, 3.0f, 1.0f), 100);
    snprintf(j.special_id, sizeof j.special_id, "Mare Crisium");
    dwell(&j, &cris); // re-log base/6=1 -> special 2.5 beats libration 2
    check_l("special+libration take the larger, not both",
            journal_log_i(&j, 0, jd + 6, &l, 6.0f, 3.0f, 1.0f), 2);
    j.special_id[0] = 0;
    j.nlibration = 0;

    // ---- view-quality tiers (SPEC 14 A3): a glimpse is not a log ----
    Dso gal;
    memset(&gal, 0, sizeof gal);
    snprintf(gal.id, sizeof gal.id, "NGC891");
    snprintf(gal.type, sizeof gal.type, "GAL");
    // hardness bonus is TIER-CLAMPED (year-sim fix): a glimpse's bonus is
    // computed at the seen threshold (0.8), not its raw vis, so the tier
    // cut isn't cancelled. base 20 -> 46 hard(0.8) -> x0.35 = 16 -> x5.
    dwell_v(&j, &gal, 0.3f);
    check_l("glimpsed first log pays 0.35x then x5",
            journal_log_i(&j, 0, jd + 6, &l, 6.0f, 3.0f, 1.0f), 80);
    Dso gal2;
    memset(&gal2, 0, sizeof gal2);
    snprintf(gal2.id, sizeof gal2.id, "NGC7331");
    snprintf(gal2.type, sizeof gal2.type, "GAL");
    dwell_v(&j, &gal2, 0.6f); // seen: 46 hard(clamped) -> x0.7 = 32 -> x5
    check_l("seen first log pays 0.7x then x5",
            journal_log_i(&j, 0, jd + 6, &l, 6.0f, 3.0f, 1.0f), 160);

    // ---- resolved globular core: 300mm+ pays +25% on GCs ----
    Dso gc;
    memset(&gc, 0, sizeof gc);
    snprintf(gc.id, sizeof gc.id, "M13");
    snprintf(gc.type, sizeof gc.type, "GC");
    Loadout club = { &OPTICS_SCOPES[7], &OPTICS_EYEPIECES[0], FILT_NONE };
    dwell_v(&j, &gc, 3.0f); // base 15 -> +15/4 -> x5
    check_l("resolved GC core pays +25% at 610mm",
            journal_log_i(&j, 0, jd + 7, &club, 6.0f, 3.0f, 1.0f), 90);

    // ---- rp_multiplier scales every payout ----
    j.rp_multiplier = 2.0;
    Dso oc;
    memset(&oc, 0, sizeof oc);
    snprintf(oc.id, sizeof oc.id, "NGC457");
    snprintf(oc.type, sizeof oc.type, "OC");
    dwell_v(&j, &oc, 3.0f); // base 10 -> x5 -> x2
    check_l("rp_multiplier doubles the payout",
            journal_log_i(&j, 0, jd + 7, &l, 6.0f, 3.0f, 1.0f), 100);
    j.rp_multiplier = 1.0;

    // ---- seasonal return: a new ~90-day apparition pays half first-light ----
    dwell(&j, &oc); // next night: ordinary chaff, not a new season
    check_l("re-log inside the season pays base/6",
            journal_log_i(&j, 0, jd + 8, &l, 6.0f, 3.0f, 1.0f), 1);
    dwell(&j, &oc); // four months later, under a better sky than the PB
    check_l("re-log after 90 days pays half first-light",
            journal_log_i(&j, 0, jd + 128, &l, 2.0f, 2.0f, 1.0f), 25);
    check_b("seasonal raises its own stinger", j.last_seasonal, 1);
    check_b("seasonal outranks the PB stinger", j.last_best_view, 0);
    j.last_seasonal = false;
    dwell(&j, &cris); // the Moon repeats monthly: no seasonal returns
    check_l("lunar features never pay seasonal",
            journal_log_i(&j, 0, jd + 130, &l, 6.0f, 3.0f, 1.0f), 1);

    long lived = j.rp;
    Journal j2; // the new 9-column rows must replay to the same lifetime RP
    journal_init(&j2, lg);
    check_l("new-format rows replay to same RP", j2.rp, lived);
    check_b("seasonal clock replays from the ledger",
            fabs(journal_last_seen(&j2, "NGC457") - (jd + 128)) < 0.01, 1);
    bv = journal_best_view(&j2, "M42");
    check_b("replayed PB exists", bv != NULL, 1);
    if (bv) check_l("replayed PB kept the record night", (long)bv->bortle, 2);
    remove(lg);

    // ---- A4 regression: a full dedup ledger must not re-award ----
    // (Pre-14 bug: 512-slot table + one "streak-N" id per night overflowed
    // after ~95 streak nights, and progs_poll re-awarded certificates every
    // poll because journal_ever_logged never became true.)
    const char *ov = "test_obs_overflow.csv";
    remove(ov);
    static Journal jf; // big table: keep it off the stack
    journal_init(&jf, ov);
    fprintf(stderr, "(expect ledger-full noise below - that's the test)\n");
    for (int i = 0; i < JOURNAL_MAX_IDS + 40; i++) { // >600 awards, then some
        char id[16];
        snprintf(id, sizeof id, "FILL%04d", i);
        journal_award(&jf, jd, id, 1, "fill");
    }
    check_b("ledger fills to its cap and stops", jf.nlogged, JOURNAL_MAX_IDS);
    long before = jf.rp;
    check_l("award on a full ledger is refused",
            journal_award(&jf, jd, "PROG_M110", 2000, "certificate"), 0);
    check_l("refused award pays nothing", jf.rp, before);
    check_l("...and does not double-award either",
            journal_award(&jf, jd, "PROG_M110", 2000, "certificate"), 0);
    check_l("bonus ids still pay on a full ledger",
            journal_award(&jf, jd, "streak-N9", 7, "streak bonus"), 7);
    check_b("bonus ids take no slot", jf.nlogged, JOURNAL_MAX_IDS);
    check_l("jupiter-event bonus id pays (14 C2)",
            journal_award(&jf, jd, "jev-2461000", 9, "jupiter event"), 9);
    check_b("jupiter-event id takes no slot", jf.nlogged, JOURNAL_MAX_IDS);
    static Journal jf2; // replay must agree with the live total
    journal_init(&jf2, ov);
    check_l("overflowed ledger replays to same RP", jf2.rp, jf.rp);
    remove(ov);

    printf(fails ? "\n%d FAILURES\n" : "\nall journal checks passed\n", fails);
    return fails ? 1 : 0;
}
