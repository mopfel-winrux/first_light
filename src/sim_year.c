// sim_year.c — headless year-long economy simulation (zig build sim-year).
//
// Simulates a reasonably-greedy player across 365 nights from 2026-08-01,
// logging through the REAL journal_log_i path (sim_obs.csv ledger) with the
// REAL weather, visibility model (SPEC 14 A3 view-quality tiers), specials,
// marathon, libration ×2, Jupiter-event bonus, incident deck, programs and
// achievements — and buying up the REAL shop table greedily.
//
// Harness assumptions (stated, tunable via the constants below):
//  - the player shows up every night, but logs nothing when cloud > 0.80
//    ("fully clouded"; streaks are gone per SPEC 14 C6, so this only loses
//    the night);
//  - arrival at sunset, departure at dawn: the whole astronomical-dark
//    window (sun < -18 deg; nautical -12 fallback in high summer) is
//    available, scaled by (1 - cloud) for time lost to passing cover;
//  - time budget per log: 12 min per DSO (find by star-hop + 20 s dwell at
//    chart speed + the spotting minigame), 6 min per double/planet, 5 min
//    per lunar feature, 4 min per constellation trace, 10 min to catch a
//    shower, 5 min for an ISS pass; star-hop cost shrinks with aids
//    (Telrad x0.85, 9x50 x0.85, atlas x0.92/x0.85, motor x0.8, GoTo x0.5,
//    floor 30%) — lunar/trace/award costs don't scale;
//  - target choice: every loggable candidate (catalog DSO, double, planet,
//    lunar feature, comet) is scored with an exact replica of journal_log_i
//    arithmetic against the live journal state, then picked greedily by
//    expected RP per minute; re-logs expected under 5 RP are not worth the
//    eyepiece time and are skipped;
//  - the detail-spotting minigame (A1) multiplies DSO/comet logs by 1.3 and
//    lunar/planet/double logs by 1.15 (a careful player notes a detail or
//    two, never a bogus one; occasional sketches fold into the same number);
//  - purchases: at dawn, buy the cheapest shop item that expands capability
//    now (eyepieces/filters/mount need a telescope; motor needs EQ, GoTo
//    needs motor, polar scope needs EQ), repeat while affordable;
//  - after club membership: dark-site trips (-darksite_cost_rp) on new-moon
//    (illum < 0.15) Friday/Saturday nights, max 2/calendar month; club scope
//    nights booked greedily 2 nights ahead whenever the 2-per-30 quota is
//    free (70% availability roll at booking, rain-check voucher honored);
//  - incidents (B6) run through the real deck: dew/headlight limiting-mag
//    penalties apply to the affected samples; chair's +0.2 applies when
//    owned.
//
// Determinism: world seed fixed (12345 default). Output: sim_year.csv (per
// night, in the CWD) + a printed designer summary.
// Usage: sim_year [nights] [-v] [-s seed] [-c cfgfile]
//   (zig build sim-year runs the full 365; for arguments run the installed
//    binary, zig-out/bin/sim_year, from the repo root.)

#include "astro.h"
#include "catalog.h"
#include "config.h"
#include "events.h"
#include "incidents.h"
#include "journal.h"
#include "optics.h"
#include "programs.h"
#include "save.h"
#include "skymodel.h"
#include "solarsys.h"
#include "special.h"
#include "weather.h"
#include "util.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define D2R 0.01745329252
#define NSAMP 7

// ---- tunable harness assumptions ----
static const float MIN_DSO_FIND  = 12.0f; // min of dark per DSO log
static const float MIN_PTSRC     = 6.0f;  // double / planet
static const float MIN_LUNAR     = 5.0f;  // lunar feature
static const float MIN_TRACE     = 4.0f;  // constellation trace
static const float MIN_SHOWER    = 10.0f;
static const float MIN_ISS       = 5.0f;
static const float QUAL_DSO      = 1.3f;  // spotting-minigame result, DSOs
static const float QUAL_PTSRC    = 1.15f; // ... lunar/planets/doubles
static const long  MIN_WORTH_RP  = 5;     // skip re-logs paying less
static const float CLOUD_SKIP    = 0.80f; // "fully clouded"
static const int   TRACES_PER_NIGHT = 2;
// Human ceiling: the eyepiece runs at 1x and every log is ~20 s dwell plus
// the spotting minigame — ~30 logs is already a long real evening at the
// glass, whatever the in-fiction dark budget allows.
static const int   MAX_LOGS_NIGHT = 30;

typedef enum { K_DSO, K_DBL, K_SOL, K_LUN, K_COM } CandKind;

typedef struct {
    const Dso *d;        // stable pointer (catalog/dbl_dsos/feature_dsos)
    int sol_idx;         // K_SOL: body index (pointer refreshed at log time)
    CandKind kind;
    float vis;           // vis_pot as the eyepiece would record it
    Loadout l;
    double jd;           // when (sample time)
    float bortle, seeing;
    long est;            // expected RP (journal_log_i replica)
    float minutes;
} Cand;

static Catalog cat;
static Config cfg;
static Journal jr;
static Save sv;
static Programs progs;
static unsigned seed = 12345;
static int verbose = 0;

// ---------------------------------------------------------------- helpers

static double sun_alt_at(double jd) {
    double ra, dec, alt, az;
    astro_sun_radec(jd, &ra, &dec);
    astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude, ra, dec, &alt, &az);
    return alt;
}

// Dark window for the night (astronomical darkness, nautical fallback),
// mirroring special.c. Returns false if no real night.
static bool dark_window(long night, double *t0, double *t1) {
    double noon = night + 0.17;
    *t0 = -1; *t1 = -1;
    for (int pass = 0; pass < 2 && *t0 < 0; pass++) {
        double lim = pass ? -12.0 : -18.0;
        for (double t = noon; t < noon + 1.0; t += 10.0 / 1440.0) {
            if (sun_alt_at(t) < lim) {
                if (*t0 < 0) *t0 = t;
                *t1 = t;
            }
        }
    }
    return *t0 >= 0 && *t1 - *t0 >= 30.0 / 1440.0;
}

// journal_log_i's base table (static there; mirrored for the estimator).
static long type_base_rp(const char *type) {
    if (!strcmp(type, "GAL")) return 20;
    if (!strcmp(type, "SNR")) return 20;
    if (!strcmp(type, "PN"))  return 15;
    if (!strcmp(type, "GC"))  return 15;
    if (!strcmp(type, "EN"))  return 15;
    if (!strcmp(type, "RN"))  return 15;
    if (!strcmp(type, "SOL")) return 12;
    if (!strcmp(type, "DBL")) return 12;
    if (!strcmp(type, "LUN")) return 10;
    if (!strcmp(type, "COM")) return 25;
    return 10;
}

// Exact replica of journal_log_i's arithmetic against live journal state.
static long est_log_rp(const Dso *d, float vis, const Loadout *l,
                       float bortle, float seeing, float rp_mult, double jd) {
    long rp = type_base_rp(d->type);
    bool tiered = strcmp(d->type, "DBL") && strcmp(d->type, "LUN")
               && strcmp(d->type, "SOL");
    float hvis = tiered && vis < jr.rp_seen_vis ? jr.rp_seen_vis : vis;
    if (hvis < 3.0f) rp += (long)((3.0f - hvis) * rp * 0.6f);
    if (tiered) {
        if (vis < jr.rp_glimpse_vis) rp = (long)(rp * jr.rp_glimpse_frac);
        else if (vis < jr.rp_seen_vis) rp = (long)(rp * jr.rp_seen_frac);
        if (rp < 1) rp = 1;
    }
    if (l->scope->aperture_mm >= 300.0f && !strcmp(d->type, "GC"))
        rp += rp / 4;
    float score = journal_view_score(l->scope->aperture_mm, bortle, seeing,
                                     rp_mult);
    if (!journal_ever_logged(&jr, d->id)) {
        rp *= 5;
    } else {
        double last = journal_last_seen(&jr, d->id);
        const BestView *bv = journal_best_view(&jr, d->id);
        if (last > 0 && jd - last >= JOURNAL_SEASON_DAYS
            && strcmp(d->type, "LUN") && strcmp(d->type, "SOL"))
            rp = (long)(rp * 5 * JOURNAL_SEASON_FRAC);
        else if (!bv || score > bv->score)
            rp = (long)(rp * 5 * jr.best_view_frac);
        else { rp /= 6; if (rp < 1) rp = 1; }
    }
    rp = (long)(rp * rp_mult);
    if (rp < 1) rp = 1;
    float ev = 1.0f;
    if (jr.special_id[0] && !strcmp(d->id, jr.special_id)) ev = jr.special_mult;
    if (jr.marathon && d->id[0] == 'M' && d->id[1] >= '0' && d->id[1] <= '9'
        && ev < 2.0f) ev = 2.0f;
    if (!strcmp(d->type, "LUN"))
        for (int li = 0; li < jr.nlibration; li++)
            if (!strcmp(d->id, jr.libration_ids[li]) && ev < 2.0f) ev = 2.0f;
    rp = (long)(rp * ev);
    rp = (long)(rp * jr.rp_multiplier);
    if (rp < 1) rp = 1;
    return rp;
}

// Star-hop cost factor from owned aids (applies to DSO/double/planet finds).
static float find_factor(void) {
    float f = 1.0f;
    if (ACC_HAS(sv.owned_acc, ACC_TELRAD)) f *= 0.85f;
    if (ACC_HAS(sv.owned_acc, ACC_FINDER_9X50)) f *= 0.85f;
    if (ACC_HAS(sv.owned_acc, ACC_FULL_ATLAS)) f *= 0.85f;
    else if (ACC_HAS(sv.owned_acc, ACC_POCKET_ATLAS)) f *= 0.92f;
    if (sv.mount_level >= 3) f *= 0.5f;
    else if (sv.mount_level >= 2) f *= 0.8f;
    if (f < 0.3f) f = 0.3f;
    return f;
}

// ---------------------------------------------------------------- candidates

#define MAX_CAND 1400
static Cand cands[MAX_CAND];
static int ncand;

static void push_cand(Cand c) {
    if (c.est <= 0) return;
    for (int i = 0; i < ncand; i++) {
        if (!strcmp(cands[i].d->id, c.d->id)) {
            if (c.est / c.minutes > cands[i].est / cands[i].minutes)
                cands[i] = c;
            return;
        }
    }
    if (ncand < MAX_CAND) cands[ncand++] = c;
}

typedef struct {
    const SkyState *sky;
    const Dso *d;
    float best_vis;
    Loadout best_l;
} VisCtx;

static void vis_try(VisCtx *c, const Loadout *l) {
    Optics o = optics_derive(l, true);
    float vis = sky_dso_visibility(c->sky, l, &o, c->d)
              + (float)cfg.averted_gain_mag * 0.85f;
    if (vis > c->best_vis) { c->best_vis = vis; c->best_l = *l; }
}

// Enumerate owned loadouts for a DSO: scopes in the session mask, owned
// eyepieces (fixed-mag scopes take a placeholder), UHC/OIII for emission.
static void best_dso_loadout(VisCtx *c, unsigned scopes, bool emission) {
    FilterId filts[3];
    int nf = 0;
    filts[nf++] = FILT_NONE;
    if (emission) {
        if ((sv.owned_filters >> FILT_UHC) & 1u) filts[nf++] = FILT_UHC;
        if ((sv.owned_filters >> FILT_OIII) & 1u) filts[nf++] = FILT_OIII;
    }
    for (int s = 0; s < OPTICS_NSCOPES; s++) {
        if (!((scopes >> s) & 1u)) continue;
        const Scope *sc = &OPTICS_SCOPES[s];
        int ne = sc->fixed_mag > 0 ? 1 : OPTICS_NEYEPIECES;
        for (int e = 0; e < ne; e++) {
            if (sc->fixed_mag <= 0 && !((sv.owned_eps >> e) & 1u)) continue;
            for (int fi = 0; fi < nf; fi++) {
                Loadout l = { sc, &OPTICS_EYEPIECES[e], filts[fi] };
                vis_try(c, &l);
            }
        }
    }
}

// ---------------------------------------------------------------- night sim

typedef struct {
    long rp;              // RP earned this night (ledger delta)
    int nlogs;
    float cloud, illum;
    double dark_min;
} NightResult;

static void log_pick(const Cand *c, NightResult *nr, bool *jupiter_logged,
                     double *jup_log_jd) {
    const Dso *d = c->d;
    if (c->kind == K_SOL) d = &solarsys_dsos(c->jd)[c->sol_idx];
    float qm = (c->kind == K_DSO || c->kind == K_COM) ? QUAL_DSO : QUAL_PTSRC;
    journal_observe(&jr, d, c->vis, 0, 1.0f);
    journal_observe(&jr, d, c->vis, 1000.0, 1.0f); // dwell satisfied
    int ti = -1;
    for (int i = 0; i < jr.ntrack; i++) if (jr.track[i].dso == d) ti = i;
    long got = journal_log_i(&jr, ti, c->jd, &c->l, c->bortle, c->seeing, qm);
    nr->rp += got;
    nr->nlogs++;
    if (!strcmp(d->id, "Jupiter")) { *jupiter_logged = true; *jup_log_jd = c->jd; }
    if (verbose)
        printf("    log %-14s %-4s vis %5.2f  est %4ld got %4ld  %4.1fmin  %s\n",
               d->id, d->type, c->vis, c->est, got, c->minutes,
               c->l.scope->name);
    // the Jupiter-event bonus is settled by the caller (needs the window)
    (void)jup_log_jd;
}

static int cand_cmp(const void *a, const void *b) {
    const Cand *x = (const Cand *)a, *y = (const Cand *)b;
    double rx = x->est / x->minutes, ry = y->est / y->minutes;
    return rx < ry ? 1 : rx > ry ? -1 : 0;
}

// One night. Returns the ledger delta (logs + awards + program payouts).
static NightResult simulate_night(long night, bool darksite, bool club_night,
                                  int *traces_done) {
    NightResult nr;
    memset(&nr, 0, sizeof nr);
    Weather w = weather_for_night(night, seed);
    events_weather_insurance(night, &w);
    nr.cloud = w.cloud;
    double il;
    bool wax;
    astro_moon_phase(night + 0.6, &il, &wax);
    nr.illum = (float)il;

    long rp0 = jr.rp;

    // special + marathon + libration exactly as the session sets them
    const Dso *sp = special_for_night(night, seed, &cat, &cfg);
    jr.special_id[0] = 0;
    if (sp) snprintf(jr.special_id, sizeof jr.special_id, "%s", sp->id);
    jr.marathon = events_marathon_night(night);
    jr.nlibration = events_libration_features(night, jr.libration_ids, 3);

    float bortle = darksite ? (float)cfg.darksite_bortle : (float)cfg.home_bortle;
    unsigned scopes = sv.owned_scopes;
    if (club_night && w.cloud < 0.6f) scopes |= optics_club_mask();

    double t0, t1;
    if (w.cloud > CLOUD_SKIP || !dark_window(night, &t0, &t1))
        return nr; // showed up, clouded out (no streaks to keep: SPEC 14 C6)
    double budget = (t1 - t0) * 1440.0 * (1.0 - w.cloud);
    nr.dark_min = budget;

    // tonight's incident (B6): the real deck, applied per sample below
    Incident inc = incident_for_night(night, seed, &w, !darksite,
                                      sv.mount_level, sv.owned_acc);

    // Jupiter event window (C2), if any
    double jev_t0 = 0, jev_t1 = -1;
    bool jev = events_jupiter_on_night(night, cfg.longitude, cfg.latitude,
                                       NULL, 0, NULL, &jev_t0, &jev_t1);

    // ---- samples across the dark window ----
    double samp[NSAMP];
    SkyState sky[NSAMP];
    float seeing_s[NSAMP];
    for (int i = 0; i < NSAMP; i++) {
        samp[i] = t0 + (t1 - t0) * (i + 0.5) / NSAMP;
        const SolarBody *sol = solarsys_get(samp[i]);
        double malt, maz;
        astro_altaz_from_j2000(samp[i], cfg.longitude, cfg.latitude,
                               sol[0].ra, sol[0].dec, &malt, &maz);
        seeing_s[i] = weather_seeing_at(&w, night, seed, samp[i]);
        IncidentNow inow;
        incident_apply(&inc, samp[i], &inow);
        sky[i] = (SkyState){
            .sun_alt_deg = sun_alt_at(samp[i]),
            .bortle = bortle,
            .seeing_arcsec = seeing_s[i],
            // the session couples transparency to momentary cloud (game.c)
            .transparency = w.transparency * (1.0f - w.cloud * 0.6f),
            .dso_vis_offset = (float)cfg.dso_vis_offset,
            .moon_alt_deg = (float)malt,
            .moon_illum = sol[0].illum,
            .limit_bonus_mag = (ACC_HAS(sv.owned_acc, ACC_CHAIR) ? 0.2f : 0)
                               - inow.lim_penalty_mag,
        };
    }

    ncand = 0;

    // ---- catalog DSOs (+ the comet) ----
    for (int di = 0; di <= cat.ndsos; di++) {
        const Dso *d = di < cat.ndsos ? &cat.dsos[di] : events_comet(night + 0.6);
        if (!d) continue;
        bool emission = !strcmp(d->type, "EN") || !strcmp(d->type, "PN") ||
                        !strcmp(d->type, "SNR");
        float best_vis = -99;
        Loadout best_l = { 0 };
        double best_jd = 0;
        int best_s = 0;
        for (int s = 0; s < NSAMP; s++) {
            double alt, az;
            astro_altaz_from_j2000(samp[s], cfg.longitude, cfg.latitude,
                                   d->ra, d->dec, &alt, &az);
            if (alt < 20) continue;
            VisCtx vc = { &sky[s], d, -99, { 0 } };
            best_dso_loadout(&vc, scopes, emission);
            if (vc.best_vis > best_vis) {
                best_vis = vc.best_vis;
                best_l = vc.best_l;
                best_jd = samp[s];
                best_s = s;
            }
        }
        if (best_vis <= 0.25f) continue; // the eyepiece never tracks it
        Cand c = { d, 0, di < cat.ndsos ? K_DSO : K_COM, best_vis, best_l,
                   best_jd, bortle, seeing_s[best_s], 0, 0 };
        c.est = est_log_rp(d, best_vis, &best_l, bortle, c.seeing, QUAL_DSO, c.jd);
        c.minutes = MIN_DSO_FIND * find_factor();
        push_cand(c);
    }

    // ---- planets ----
    for (int s = 0; s < NSAMP; s++) {
        const SolarBody *sol = solarsys_get(samp[s]);
        const Dso *sd = solarsys_dsos(samp[s]);
        static const float SOLVIS[8] = { 5.0f, 1.2f, 4.5f, 2.5f,
                                         4.0f, 3.5f, 1.0f, 0.6f };
        for (int i = 1; i < SOLAR_NBODIES; i++) {
            double alt, az;
            astro_altaz_from_j2000(samp[s], cfg.longitude, cfg.latitude,
                                   sol[i].ra, sol[i].dec, &alt, &az);
            if (alt < 15) continue;
            float best_lim = -99;
            Loadout best_l = { 0 };
            for (int sc = 0; sc < OPTICS_NSCOPES; sc++) {
                if (!((scopes >> sc) & 1u)) continue;
                int ne = OPTICS_SCOPES[sc].fixed_mag > 0 ? 1 : OPTICS_NEYEPIECES;
                for (int e = 0; e < ne; e++) {
                    if (OPTICS_SCOPES[sc].fixed_mag <= 0 &&
                        !((sv.owned_eps >> e) & 1u)) continue;
                    Loadout l = { &OPTICS_SCOPES[sc], &OPTICS_EYEPIECES[e],
                                  FILT_NONE };
                    Optics o = optics_derive(&l, true);
                    float lim = sky_telescopic_limit(&sky[s], &l, &o);
                    if (lim > best_lim) { best_lim = lim; best_l = l; }
                }
            }
            if (sol[i].mag > best_lim + 0.6f) continue; // eyepiece gate
            double when = samp[s];
            // a greedy player times Jupiter into the event window (C2)
            if (i == 4 && jev && jev_t1 > 0 &&
                !(when >= jev_t0 && when <= jev_t1) &&
                jev_t0 >= t0 - 0.02 && jev_t1 <= t1 + 0.05) {
                double mid = (jev_t0 + jev_t1) * 0.5;
                if (mid >= t0 && mid <= t1) when = mid;
            }
            Cand c = { &sd[i], i, K_SOL, SOLVIS[i], best_l, when,
                       bortle, seeing_s[s], 0, 0 };
            c.est = est_log_rp(&sd[i], c.vis, &best_l, bortle, c.seeing,
                               QUAL_PTSRC, c.jd);
            c.minutes = MIN_PTSRC * find_factor();
            push_cand(c);
        }
    }

    // ---- lunar features ----
    for (int s = 0; s < NSAMP; s++) {
        if (sky[s].moon_alt_deg < 10) continue;
        const SolarBody *sol = solarsys_get(samp[s]);
        double ss = solarsys_moon_subsolar_lon(samp[s]);
        int nf;
        const LunarFeature *lf = solarsys_features(&nf);
        const Dso *fd = solarsys_feature_dsos();
        // best owned magnification for resolving (biggest aperture wins ties)
        float best_mag = 1;
        const Scope *mag_scope = NULL;
        const Eyepiece *mag_ep = &OPTICS_EYEPIECES[1];
        for (int sc = 0; sc < OPTICS_NSCOPES; sc++) {
            if (!((scopes >> sc) & 1u)) continue;
            const Scope *S = &OPTICS_SCOPES[sc];
            if (S->fixed_mag > 0) {
                if (S->fixed_mag > best_mag) { best_mag = S->fixed_mag; mag_scope = S; }
            } else {
                for (int e = 0; e < OPTICS_NEYEPIECES; e++) {
                    if (!((sv.owned_eps >> e) & 1u)) continue;
                    float m = S->focal_mm / OPTICS_EYEPIECES[e].focal_mm;
                    if (m > best_mag ||
                        (m == best_mag && mag_scope &&
                         S->aperture_mm > mag_scope->aperture_mm)) {
                        best_mag = m; mag_scope = S;
                        mag_ep = &OPTICS_EYEPIECES[e];
                    }
                }
            }
        }
        if (!mag_scope) {
            mag_scope = &OPTICS_SCOPES[SCOPE_IDX_NAKED_EYE];
            best_mag = 1;
        }
        for (int k = 0; k < nf; k++) {
            if (mag_scope->aperture_mm < lf[k].min_ap_mm) continue;
            float la = lf[k].lat * (float)D2R, lo = lf[k].lon * (float)D2R;
            if (cosf(la) * cosf(lo) < 0.05f) continue;
            float ang = acosf(cosf(la) * cosf(lo - (float)(ss * D2R)));
            if (ang > 1.53f) continue;
            bool at_term = fabsf(ang - 1.5708f) < 0.31f;
            if ((lf[k].type == LF_CRATER || lf[k].type == LF_MTN ||
                 lf[k].type == LF_RILLE) && !at_term) continue;
            if (lf[k].type == LF_RAY && sol[0].illum < 0.9f) continue;
            float app = lf[k].size_km / 3474.0f * sol[0].angsize_arcsec * best_mag;
            if (app < (lf[k].type == LF_MARE ? 150.0f : 600.0f)) continue;
            FilterId f = (sv.owned_filters >> FILT_MOON) & 1u ? FILT_MOON
                                                              : FILT_NONE;
            Loadout l = { mag_scope, mag_ep, f };
            float vis = lf[k].type == LF_RILLE ? 1.2f : 2.0f;
            Cand c = { &fd[k], 0, K_LUN, vis, l, samp[s], bortle,
                       seeing_s[s], 0, 0 };
            c.est = est_log_rp(&fd[k], vis, &l, bortle, c.seeing, QUAL_PTSRC, c.jd);
            c.minutes = MIN_LUNAR;
            push_cand(c);
        }
    }

    // ---- double stars ----
    for (int i = 0; i < cat.ndbls; i++) {
        const DoubleStar *db = &cat.dbls[i];
        float best_vis = -99;
        Loadout best_l = { 0 };
        double best_jd = 0;
        float best_see = 0;
        for (int s = 0; s < NSAMP; s++) {
            double alt, az;
            astro_altaz_from_j2000(samp[s], cfg.longitude, cfg.latitude,
                                   db->ra, db->dec, &alt, &az);
            if (alt < 20) continue;
            for (int sc = 0; sc < OPTICS_NSCOPES; sc++) {
                if (!((scopes >> sc) & 1u)) continue;
                const Scope *S = &OPTICS_SCOPES[sc];
                int ne = S->fixed_mag > 0 ? 1 : OPTICS_NEYEPIECES;
                for (int e = 0; e < ne; e++) {
                    if (S->fixed_mag <= 0 && !((sv.owned_eps >> e) & 1u))
                        continue;
                    Loadout l = { S, &OPTICS_EYEPIECES[e], FILT_NONE };
                    Optics o = optics_derive(&l, true);
                    if (db->mag2 > sky_telescopic_limit(&sky[s], &l, &o))
                        continue;
                    float dawes = 116.0f / S->aperture_mm;
                    float see = seeing_s[s];
                    if (!(db->sep_arcsec > dawes &&
                          db->sep_arcsec > see * 0.7f &&
                          db->sep_arcsec * o.mag > 120.0f)) continue;
                    float den = dawes > see * 0.7f ? dawes : see * 0.7f;
                    float vis = (db->sep_arcsec / den - 1.0f) * 2.0f + 0.5f;
                    if (vis < 0.4f) vis = 0.4f;
                    if (vis > 5) vis = 5;
                    if (vis > best_vis) {
                        best_vis = vis; best_l = l;
                        best_jd = samp[s]; best_see = see;
                    }
                }
            }
        }
        if (best_vis < 0) continue;
        Cand c = { &cat.dbl_dsos[i], 0, K_DBL, best_vis, best_l, best_jd,
                   bortle, best_see, 0, 0 };
        c.est = est_log_rp(&cat.dbl_dsos[i], best_vis, &best_l, bortle,
                           best_see, QUAL_PTSRC, best_jd);
        c.minutes = MIN_PTSRC * find_factor();
        push_cand(c);
    }

    // ---- greedy execution by RP/minute ----
    qsort(cands, (size_t)ncand, sizeof *cands, cand_cmp);
    double left = budget;

    // one-time event awards first (cheap, non-repeatable)
    {
        bool peak;
        const Shower *shw = events_shower_on_night(night, &peak);
        if (shw && !journal_ever_logged(&jr, shw->name) &&
            left >= MIN_SHOWER) {
            long got = journal_award(&jr, samp[NSAMP / 2], shw->name, 60,
                                     "naked eye");
            if (got) { nr.rp += got; left -= MIN_SHOWER; }
        }
        if (events_iss_on_night(night) && !journal_ever_logged(&jr, "ISS") &&
            left >= MIN_ISS) {
            long got = journal_award(&jr, samp[0], "ISS", 40, "naked eye");
            if (got) { nr.rp += got; left -= MIN_ISS; }
        }
    }
    // traces: 2 per clear night until all 89 learned
    for (int t = 0; t < TRACES_PER_NIGHT && *traces_done < cat.ncons; t++) {
        if (left < MIN_TRACE) break;
        for (int ci = 0; ci < cat.ncons; ci++) {
            if (save_is_learned(&sv, cat.cons[ci].con)) continue;
            save_learn(&sv, cat.cons[ci].con);
            long got = journal_award(&jr, samp[0], cat.cons[ci].con, 25,
                                     "star chart");
            nr.rp += got;
            (*traces_done)++;
            left -= MIN_TRACE;
            break;
        }
    }

    bool jupiter_logged = false;
    double jup_log_jd = 0;
    for (int i = 0; i < ncand && left > 0; i++) {
        if (nr.nlogs >= MAX_LOGS_NIGHT) break;
        Cand *c = &cands[i];
        if (c->minutes > left) continue;
        if (c->est < MIN_WORTH_RP) break; // sorted: everything after is junk
        // re-estimate (journal state changed: first-time/PB flips)
        float qm = (c->kind == K_DSO || c->kind == K_COM) ? QUAL_DSO
                                                          : QUAL_PTSRC;
        c->est = est_log_rp(c->d, c->vis, &c->l, c->bortle, c->seeing, qm, c->jd);
        if (c->est < MIN_WORTH_RP) continue;
        long before = nr.rp;
        log_pick(c, &nr, &jupiter_logged, &jup_log_jd);
        // Jupiter event bonus (C2): half the log, min 5, once a night,
        // never when Jupiter is tonight's special — exactly as game.c
        if (jupiter_logged && jev && jev_t1 > 0 && jup_log_jd >= jev_t0 &&
            jup_log_jd <= jev_t1 && strcmp(jr.special_id, "Jupiter")) {
            long jb = (nr.rp - before) / 2;
            if (jb < 5) jb = 5;
            char jid[16];
            snprintf(jid, sizeof jid, "jev-%ld", night);
            long got = journal_award(&jr, jup_log_jd, jid, jb, "jupiter event");
            if (got && verbose)
                printf("    jupiter event bonus +%ld\n", got);
            nr.rp += got;
            jev = false; // once a night
        }
        jupiter_logged = false;
        left -= c->minutes;
    }

    // ---- programs / achievements poll (real path) ----
    char toast[128];
    progs_poll(&progs, &jr, &cat, &sv, t1, cfg.longitude, toast, sizeof toast);

    nr.rp = jr.rp - rp0;
    return nr;
}

// ---------------------------------------------------------------- purchases

// Can this item do anything for the player right now?
static bool item_useful(int kind, int index) {
    bool have_tele = (sv.owned_scopes & SCOPE_MASK_TELESCOPES) != 0;
    switch (kind) {
        case 0: return !((sv.owned_scopes >> index) & 1u);           // scope
        case 1: return have_tele && !((sv.owned_eps >> index) & 1u); // ep
        case 2: return have_tele && !((sv.owned_filters >> index) & 1u);
        case 3: // mount chain
            if (sv.mount_level >= index) return false;
            if (index == 1) return have_tele;
            return sv.mount_level == index - 1;
        case 4: // accessories
            if (ACC_HAS(sv.owned_acc, index)) return false;
            if (index == ACC_POLAR_SCOPE) return sv.mount_level >= 1;
            if (index == ACC_MEMBERSHIP || index == ACC_CHAIR ||
                index == ACC_DEW_HEATER) return true;
            return have_tele; // atlases, Telrad, finder
    }
    return false;
}

typedef struct { int kind, index; long price; const char *name; } SimShop;
static const SimShop SHOP[] = {
    { 0, 10, 400, "7x50 binoculars" },
    { 0, 11, 700, "15x70 binoculars" },
    { 0, 0, 1500, "60mm f/12 achromat" },
    { 0, 1, 900,  "80mm f/7.5 ED refractor" },
    { 0, 2, 1600, "114mm f/8 Newtonian" },
    { 0, 3, 2800, "150mm f/8 Dobsonian" },
    { 0, 4, 5200, "200mm f/6 Dobsonian" },
    { 0, 5, 4200, "127mm f/12 Maksutov" },
    { 0, 6, 7000, "250mm f/4.7 Newtonian" },
    { 1, 0, 250,  "32mm Plossl" },
    { 1, 3, 350,  "6mm Plossl" },
    { 1, 4, 900,  "24mm 82deg" },
    { 1, 5, 900,  "13mm 82deg" },
    { 1, 6, 900,  "8mm 82deg" },
    { 2, FILT_MOON, 150, "Moon filter" },
    { 2, FILT_UHC, 700,  "UHC filter" },
    { 2, FILT_OIII, 900, "OIII filter" },
    { 2, FILT_ORANGE, 150, "#21 orange filter" },
    { 3, 1, 1500, "EQ mount" },
    { 3, 2, 1200, "motor drive" },
    { 3, 3, 4500, "GoTo system" },
    { 4, ACC_POLAR_SCOPE, 600, "polar scope" },
    { 4, ACC_MEMBERSHIP, 2500, "club membership" },
    { 4, ACC_POCKET_ATLAS, 300, "pocket atlas" },
    { 4, ACC_FULL_ATLAS, 800, "full atlas" },
    { 4, ACC_TELRAD, 250, "Telrad" },
    { 4, ACC_FINDER_9X50, 500, "9x50 finder" },
    { 4, ACC_CHAIR, 300, "observing chair" },
    { 4, ACC_DEW_HEATER, 250, "dew heater" },
};
#define NSHOP ((int)(sizeof SHOP / sizeof *SHOP))

static void apply_purchase(const SimShop *it) {
    switch (it->kind) {
        case 0: sv.owned_scopes |= 1u << it->index; break;
        case 1: sv.owned_eps |= 1u << it->index; break;
        case 2: sv.owned_filters |= 1u << it->index; break;
        case 3: sv.mount_level = it->index; break;
        case 4: sv.owned_acc |= 1u << it->index; break;
    }
    sv.rp_spent += it->price;
}

// Buy cheapest useful affordable items; append names to buf.
static void dawn_shopping(char *buf, int cap) {
    buf[0] = 0;
    for (;;) {
        long avail = jr.rp - sv.rp_spent;
        const SimShop *best = NULL;
        for (int i = 0; i < NSHOP; i++)
            if (item_useful(SHOP[i].kind, SHOP[i].index) &&
                SHOP[i].price <= avail &&
                (!best || SHOP[i].price < best->price))
                best = &SHOP[i];
        if (!best) break;
        apply_purchase(best);
        if (buf[0]) strncat(buf, " + ", (size_t)cap - strlen(buf) - 1);
        strncat(buf, best->name, (size_t)cap - strlen(buf) - 1);
    }
}

// ---------------------------------------------------------------- reporting

typedef struct { long night; int idx; char what[96]; long rp_at; } PurchaseEv;

int main(int argc, char **argv) {
    int nnights = 365;
    const char *cfgfile = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) verbose = 1;
        else if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (unsigned)atol(argv[++i]);
        else if (!strcmp(argv[i], "-c") && i + 1 < argc)
            cfgfile = argv[++i];
        else nnights = atoi(argv[i]);
    }
    config_defaults(&cfg);
    if (cfgfile && !config_load(&cfg, cfgfile)) {
        fprintf(stderr, "cannot read %s\n", cfgfile);
        return 1;
    }
    if (!catalog_load(&cat, "data") || !solarsys_load_features("data")) {
        fprintf(stderr, "catalog load failed (run from repo root)\n");
        return 1;
    }
    events_init(seed);
    remove("sim_obs.csv");
    journal_init(&jr, "sim_obs.csv");
    // config -> journal wiring exactly as game.c does at session start
    jr.dwell_need_s = cfg.log_dwell_seconds;
    jr.best_view_frac = cfg.best_view_frac;
    jr.special_mult = (float)cfg.special_mult;
    jr.rp_glimpse_vis = (float)cfg.rp_glimpse_vis;
    jr.rp_seen_vis = (float)cfg.rp_seen_vis;
    jr.rp_glimpse_frac = (float)cfg.rp_glimpse_frac;
    jr.rp_seen_frac = (float)cfg.rp_seen_frac;
    jr.rp_multiplier = cfg.rp_multiplier;
    save_defaults(&sv, 0);
    sv.world_seed = seed;
    progs_reset(&progs);

    long night0 = (long)floor(astro_jd_from_civil(2026, 8, 1, 12, 0, 0));
    FILE *out = fopen("sim_year.csv", "w");
    if (!out) { fprintf(stderr, "cannot write sim_year.csv\n"); return 1; }
    fprintf(out, "night,date,moon_illum,cloud,dark_min,nlogs,rp_earned,"
                 "rp_cum,rp_banked,purchase\n");

    long month_rp[13][2];
    memset(month_rp, 0, sizeof month_rp); // [month][0]=rp [1]=nights
    PurchaseEv purchases[64];
    int npurch = 0;
    long rp_bright = 0, rp_dark = 0;
    int n_bright = 0, n_dark = 0;
    int traces_done = 0;
    int ds_this_month = 0, ds_month = -1, ds_trips = 0, club_nights = 0;
    long milestones[12];
    memset(milestones, -1, sizeof milestones);
    static long nightly_rp[400];
    static float nightly_cloud[400];
    static char nightly_date[400][12];

    for (int i = 0; i < nnights && i < 400; i++) {
        long night = night0 + i;
        sv.today = night;
        int y, mo, d, hh, mi, s;
        astro_jd_to_civil(night + 0.6, &y, &mo, &d, &hh, &mi, &s);

        // expire stale bookings like the calendar does
        if (sv.club_booked_night && sv.club_booked_night < night)
            sv.club_booked_night = 0;

        // ---- evening decisions ----
        double il;
        bool wax;
        astro_moon_phase(night + 0.6, &il, &wax);
        long dow = (night - 2451545) % 7; // 0 = Sat (JD 2451545 was a Saturday)
        if (mo != ds_month) { ds_month = mo; ds_this_month = 0; }
        bool member = ACC_HAS(sv.owned_acc, ACC_MEMBERSHIP);
        bool darksite = false;
        Weather wtmp = weather_for_night(night, seed);
        events_weather_insurance(night, &wtmp);
        if (member && il < 0.15 && (dow == 0 || dow == 6) &&
            ds_this_month < 2 && jr.rp - sv.rp_spent >= cfg.darksite_cost_rp &&
            wtmp.cloud <= CLOUD_SKIP && sv.club_booked_night != night) {
            darksite = true;
            ds_this_month++;
            ds_trips++;
            sv.rp_spent += cfg.darksite_cost_rp;
        }
        bool club_night = sv.club_booked_night == night;
        if (club_night) {
            sv.club_booked_night = 0;
            if (wtmp.cloud >= 0.6f) sv.club_voucher = 1;
            else club_nights++;
        }

        if (verbose)
            printf("night %d  %04d-%02d-%02d  cloud %.2f illum %.2f%s%s%s\n",
                   i + 1, y, mo, d, wtmp.cloud, il,
                   darksite ? "  DARK SITE" : "", club_night ? "  CLUB" : "",
                   events_marathon_night(night) ? "  MARATHON" : "");
        NightResult nr = simulate_night(night, darksite, club_night,
                                        &traces_done);

        // ---- dawn: book club nights, then shop ----
        bool have_tele = (sv.owned_scopes & SCOPE_MASK_TELESCOPES) != 0;
        if (member && have_tele && !sv.club_booked_night) {
            int lead = sv.club_voucher ? 1 : 2;
            int quota = (sv.club_book1 && sv.club_book1 > night + 1 - 30)
                      + (sv.club_book2 && sv.club_book2 > night + 1 - 30);
            if (quota < 2) {
                for (long tgt = night + lead; tgt <= night + lead + 5; tgt++) {
                    if ((fl_hash2((unsigned)tgt, seed ^ 0xC1u) & 0xFF) < 178) {
                        sv.club_booked_night = tgt;
                        sv.club_book2 = sv.club_book1;
                        sv.club_book1 = tgt;
                        sv.club_voucher = 0;
                        break;
                    }
                }
            }
        }
        char bought[96];
        dawn_shopping(bought, sizeof bought);
        if (bought[0] && npurch < 64) {
            purchases[npurch].night = night;
            purchases[npurch].idx = i + 1;
            purchases[npurch].rp_at = jr.rp;
            snprintf(purchases[npurch].what, sizeof purchases[npurch].what,
                     "%s", bought);
            npurch++;
        }

        // ---- bookkeeping ----
        long banked = jr.rp - sv.rp_spent;
        fprintf(out, "%d,%04d-%02d-%02d,%.2f,%.2f,%.0f,%d,%ld,%ld,%ld,%s\n",
                i + 1, y, mo, d, il, wtmp.cloud, nr.dark_min, nr.nlogs,
                nr.rp, jr.rp, banked, bought);
        month_rp[mo][0] += nr.rp;
        month_rp[mo][1]++;
        if (il >= 0.5) { rp_bright += nr.rp; n_bright++; }
        else { rp_dark += nr.rp; n_dark++; }
        nightly_rp[i] = nr.rp;
        nightly_cloud[i] = wtmp.cloud;
        snprintf(nightly_date[i], 12, "%04d-%02d-%02d", y, mo, d);

        struct { int slot; bool got; } ms[] = {
            { 0, ((sv.owned_scopes >> 10) & 1u) != 0 },  // 7x50
            { 1, ((sv.owned_scopes >> 0) & 1u) != 0 },   // 60mm
            { 2, ((sv.owned_scopes >> 3) & 1u) != 0 },   // 150mm
            { 3, sv.mount_level >= 1 },
            { 4, sv.mount_level >= 2 },
            { 5, sv.mount_level >= 3 },
            { 6, ACC_HAS(sv.owned_acc, ACC_MEMBERSHIP) != 0 },
            { 7, ((sv.owned_scopes >> 4) & 1u) != 0 },   // 200mm
            { 8, ((sv.owned_scopes >> 6) & 1u) != 0 },   // 250mm
        };
        for (unsigned k = 0; k < sizeof ms / sizeof *ms; k++)
            if (ms[k].got && milestones[ms[k].slot] < 0)
                milestones[ms[k].slot] = i;
        bool full = true;
        for (int k = 0; k < NSHOP && full; k++)
            if (item_useful(SHOP[k].kind, SHOP[k].index)) full = false;
        if (full && milestones[9] < 0) milestones[9] = i;
    }
    fclose(out);

    // ================= summary =================
    long shop_total = 0;
    for (int k = 0; k < NSHOP; k++) shop_total += SHOP[k].price;
    printf("\n================ FIRST LIGHT - YEAR SIMULATION ================\n");
    printf("seed %u, start 2026-08-01, %d nights, Bortle %d home\n",
           seed, nnights, cfg.home_bortle);
    printf("total RP earned %ld | spent %ld | banked %ld | shop total %ld\n",
           jr.rp, sv.rp_spent, jr.rp - sv.rp_spent, shop_total);
    printf("ids logged %d (cap %d) | traces %d/%d | dark-site trips %d | "
           "club nights %d\n",
           jr.nlogged, JOURNAL_MAX_IDS, traces_done, cat.ncons, ds_trips,
           club_nights);
    printf("certificates: ");
    for (int k = 0; k < PROGS_N; k++)
        if (progs.done[k]) printf("[%s] ", PROGS_DEFS[k].name);
    printf("\nachievements: ");
    for (int k = 0; k < PROGS_NACH; k++)
        if (progs.ach[k]) printf("[%s] ", PROGS_ACH[k].name);
    printf("\n\n--- RP/night by month ---\n");
    for (int pass = 0; pass < 2; pass++)
        for (int mo = pass ? 1 : 8; mo <= (pass ? 7 : 12); mo++)
            if (month_rp[mo][1])
                printf("  %04d-%02d  %5.0f RP/night over %2ld nights  (total %ld)\n",
                       pass ? 2027 : 2026, mo,
                       (double)month_rp[mo][0] / (double)month_rp[mo][1],
                       month_rp[mo][1], month_rp[mo][0]);
    printf("\n--- purchase timeline ---\n");
    for (int p = 0; p < npurch; p++)
        printf("  night %3d  %s  %-44s (cum RP %ld)\n",
               purchases[p].idx, nightly_date[purchases[p].idx - 1],
               purchases[p].what, purchases[p].rp_at);
    printf("\n--- nights to milestone ---\n");
    static const char *MS[] = { "7x50 binos", "60mm scope", "150mm Dob",
                                "EQ mount", "motor drive", "GoTo",
                                "club membership", "200mm Dob", "250mm Newt",
                                "full shop" };
    for (int k = 0; k < 10; k++)
        if (milestones[k] >= 0)
            printf("  %-16s night %3ld  (%s)\n", MS[k], milestones[k] + 1,
                   nightly_date[milestones[k]]);
        else
            printf("  %-16s never\n", MS[k]);
    printf("\n--- 10 worst dead stretches (clear nights < 40 RP;"
           " clouded nights don't break a run) ---\n");
    struct { int start, len; long rp; } runs[128];
    int nruns = 0, cur = -1;
    for (int i = 0; i < nnights && i < 400; i++) {
        if (nightly_cloud[i] > CLOUD_SKIP) continue;
        if (nightly_rp[i] < 40) {
            if (cur < 0 && nruns < 128) {
                cur = nruns++;
                runs[cur].start = i;
                runs[cur].len = 0;
                runs[cur].rp = 0;
            }
            if (cur >= 0) { runs[cur].len++; runs[cur].rp += nightly_rp[i]; }
        } else cur = -1;
    }
    for (int a = 0; a < nruns; a++)
        for (int b2 = a + 1; b2 < nruns; b2++)
            if (runs[b2].len > runs[a].len) {
                struct { int start, len; long rp; } t;
                t.start = runs[a].start; t.len = runs[a].len; t.rp = runs[a].rp;
                runs[a].start = runs[b2].start; runs[a].len = runs[b2].len;
                runs[a].rp = runs[b2].rp;
                runs[b2].start = t.start; runs[b2].len = t.len; runs[b2].rp = t.rp;
            }
    for (int a = 0; a < nruns && a < 10; a++)
        printf("  from %s  %2d clear nights, avg %5.1f RP\n",
               nightly_date[runs[a].start], runs[a].len,
               runs[a].len ? (double)runs[a].rp / runs[a].len : 0.0);
    if (!nruns) printf("  none\n");
    printf("\n--- moonlight economy ---\n");
    printf("  bright-moon nights (illum>=0.5): %3d nights, %5.0f RP/night\n",
           n_bright, n_bright ? (double)rp_bright / n_bright : 0.0);
    printf("  dark nights       (illum<0.5):  %3d nights, %5.0f RP/night\n",
           n_dark, n_dark ? (double)rp_dark / n_dark : 0.0);
    printf("===============================================================\n");
    catalog_free(&cat);
    return 0;
}
