// Economy probe (SPEC 14 A3): replay the REAL visibility model over dso.csv
// for each gear tier and print how many objects land in each view-quality
// band. Run: zig build probe-vis  (or probe_vis [datadir] from zig-out).
//
// The RP tiers mirror journal_log_i: an object is tracked at all when its
// potential visibility (vis + averted gain) clears 0.25; it pays glimpse
// rate under rp_glimpse_vis, seen rate under rp_seen_vis, full value above.
#include "catalog.h"
#include "optics.h"
#include "skymodel.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Defaults mirrored from config_defaults()/journal_init().
#define AVERTED_GAIN 0.6f
#define DSO_VIS_OFFSET 0.3f
#define GLIMPSE_VIS 0.90f // mirror config.c defaults (pacing package)
#define SEEN_VIS 1.60f

typedef struct {
    const char *label;
    int scope_idx;
} Tier;

static const Tier TIERS[] = {
    { "Naked eye", SCOPE_IDX_NAKED_EYE },
    { "7x50 binos", SCOPE_IDX_BINO_7X50 },
    { "15x70 binos", SCOPE_IDX_BINO_15X70 },
    { "60mm f/12", 0 },
    { "80mm ED", 1 },
    { "114mm Newt", 2 },
    { "150mm Dob", 3 },
    { "200mm Dob", 4 },
    { "250mm Newt", 6 },
    { "Club 24\"", 7 },
};
#define NTIERS ((int)(sizeof TIERS / sizeof *TIERS))

// Same base-RP table as journal.c (display math only).
static long type_base_rp(const char *type) {
    if (!strcmp(type, "GAL")) return 20;
    if (!strcmp(type, "SNR")) return 20;
    if (!strcmp(type, "PN"))  return 15;
    if (!strcmp(type, "GC"))  return 15;
    if (!strcmp(type, "EN"))  return 15;
    if (!strcmp(type, "RN"))  return 15;
    return 10;
}

// Best visibility over the owned eyepiece set (scopes get all seven;
// binos and the naked eye have fixed optics). Emission objects also get
// the UHC/OIII look when the filter flag is on.
static float best_vis(const SkyState *s, int scope_idx, const Dso *d,
                      bool filters) {
    const Scope *sc = &OPTICS_SCOPES[scope_idx];
    float best = -99;
    FilterId filts[3] = { FILT_NONE, FILT_UHC, FILT_OIII };
    int nf = filters && sc->fixed_mag == 0 ? 3 : 1;
    if (sc->fixed_mag > 0) {
        for (int f = 0; f < nf; f++) {
            Loadout l = { sc, &OPTICS_EYEPIECES[0], filts[f] };
            Optics o = optics_derive(&l, false);
            float v = sky_dso_visibility(s, &l, &o, d);
            if (v > best) best = v;
        }
        return best;
    }
    for (int e = 0; e < OPTICS_NEYEPIECES; e++) {
        for (int f = 0; f < nf; f++) {
            Loadout l = { sc, &OPTICS_EYEPIECES[e], filts[f] };
            Optics o = optics_derive(&l, false);
            float v = sky_dso_visibility(s, &l, &o, d);
            if (v > best) best = v;
        }
    }
    return best;
}

static void run_table_moon(const Catalog *cat, float bortle, bool filters,
                           float moon_alt, float moon_illum) {
    SkyState s = {
        .sun_alt_deg = -30.0,
        .bortle = bortle,
        .seeing_arcsec = 2.5f,
        .transparency = 0.9f,
        .dso_vis_offset = DSO_VIS_OFFSET,
        .moon_alt_deg = moon_alt,
        .moon_illum = moon_illum,
    };
    printf("\nBortle %.0f, transparency 0.9, %s%s\n", bortle,
           moon_illum > 0 ? "gibbous moon up (85% @ 45 deg)" : "no moon",
           filters ? ", UHC/OIII in the kit" : "");
    printf("%-12s %9s %9s %9s %9s   %s\n", "gear", "full", "seen",
           "glimpse", "unseen", "full-value first-time RP (x5)");
    for (int t = 0; t < NTIERS; t++) {
        int held = 0, seen = 0, glimpse = 0, unseen = 0;
        long rp_full = 0;
        for (int i = 0; i < cat->ndsos; i++) {
            const Dso *d = &cat->dsos[i];
            float vis = best_vis(&s, TIERS[t].scope_idx, d, filters);
            float vis_pot = vis + AVERTED_GAIN * 0.85f;
            if (vis_pot <= 0.25f) { unseen++; continue; }
            if (vis_pot < GLIMPSE_VIS) { glimpse++; continue; }
            if (vis_pot < SEEN_VIS) { seen++; continue; }
            held++;
            long rp = type_base_rp(d->type);
            if (vis < 3.0f) rp += (long)((3.0f - vis) * rp * 0.6f);
            rp_full += rp * 5;
        }
        printf("%-12s %6d/%d %9d %9d %9d   %ld\n", TIERS[t].label,
               held, cat->ndsos, seen, glimpse, unseen, rp_full);
    }
}

static void run_table(const Catalog *cat, float bortle, bool filters) {
    run_table_moon(cat, bortle, filters, -10.0f, 0.0f);
}

// PROBE_DUMP=<tier index>: per-object vis listing for one tier at B4.
static void dump_tier(const Catalog *cat, int t) {
    SkyState s = { .sun_alt_deg = -30.0, .bortle = 4.0f,
                   .seeing_arcsec = 2.5f, .transparency = 0.9f,
                   .dso_vis_offset = DSO_VIS_OFFSET, .moon_alt_deg = -10.0f };
    printf("-- %s, B4 --\n", TIERS[t].label);
    for (int i = 0; i < cat->ndsos; i++) {
        const Dso *d = &cat->dsos[i];
        float vis = best_vis(&s, TIERS[t].scope_idx, d, false);
        float vp = vis + AVERTED_GAIN * 0.85f;
        const char *band = vp <= 0.25f ? "unseen" : vp < GLIMPSE_VIS ? "glimpse"
                         : vp < SEEN_VIS ? "seen" : "FULL";
        printf("%-10s %-4s mag %4.1f  %5.1fx%4.1f'  vis %6.2f  %s\n",
               d->id, d->type, d->mag, d->maj, d->min, vis, band);
    }
}

int main(int argc, char **argv) {
    const char *datadir = argc > 1 ? argv[1] : "data";
    Catalog cat;
    if (!catalog_load(&cat, datadir)) {
        fprintf(stderr, "probe_vis: catalog load failed from %s\n", datadir);
        return 1;
    }
    const char *dump = getenv("PROBE_DUMP");
    if (dump) { dump_tier(&cat, atoi(dump)); catalog_free(&cat); return 0; }
    printf("probe_vis: %d DSOs (leading %d Messier)\n", cat.ndsos,
           cat.nmessier);
    run_table(&cat, 4.0f, false);
    run_table(&cat, 4.0f, true);
    run_table(&cat, 2.0f, false);
    run_table_moon(&cat, 4.0f, false, 45.0f, 0.85f); // the moonlit half of the month
    catalog_free(&cat);
    return 0;
}
