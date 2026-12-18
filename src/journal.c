#include "journal.h"
#include "astro.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

float journal_view_score(float ap_mm, float bortle, float seeing, float quality) {
    // Aperture in light-grasp mags over the 7mm eye, sky darkness, steadiness,
    // observer skill (quiz). Weighted so a real gear/sky jump beats a lucky quiz.
    return 5.0f * log10f(ap_mm / 7.0f) + (9.0f - bortle)
         + (5.0f - seeing) * 0.4f + (quality - 1.0f) * 1.5f;
}

static int logged_index(const Journal *j, const char *id) {
    for (int i = 0; i < j->nlogged; i++)
        if (!strcmp(j->logged_ids[i], id)) return i;
    return -1;
}

bool journal_id_is_bonus(const char *id) {
    return !strncmp(id, "streak-", 7)  // per-night bonus rows of older builds
        || !strncmp(id, "jev-", 4);    // Jupiter-event night bonus (14 C2)
}

// Register id as logged; PB starts unset until an eyepiece row lands.
// A full table is loud: silent failure here once meant endless re-awards.
static int logged_add(Journal *j, const char *id) {
    if (j->nlogged >= JOURNAL_MAX_IDS) {
        fprintf(stderr, "journal: dedup ledger full (%d ids), cannot register"
                        " '%s'\n", JOURNAL_MAX_IDS, id);
        return -1;
    }
    snprintf(j->logged_ids[j->nlogged], 16, "%s", id);
    j->best[j->nlogged] = (BestView){ -1e9f, 0, 0, 0 };
    j->seen_jd[j->nlogged] = 0;
    return j->nlogged++;
}

double journal_last_seen(const Journal *j, const char *id) {
    int i = logged_index(j, id);
    return i < 0 ? 0 : j->seen_jd[i];
}

const BestView *journal_best_view(const Journal *j, const char *id) {
    int i = logged_index(j, id);
    if (i < 0 || j->best[i].score <= -1e8f) return NULL;
    return &j->best[i];
}

// Aperture behind a ledger row's scope-name column (0 = not a gear row:
// award rows put their source there, e.g. "star chart").
static float scope_aperture(const char *name) {
    for (int i = 0; i < OPTICS_NSCOPES; i++)
        if (!strcmp(OPTICS_SCOPES[i].name, name)) return OPTICS_SCOPES[i].aperture_mm;
    return 0;
}

void journal_init(Journal *j, const char *path) {
    memset(j, 0, sizeof *j);
    j->dwell_need_s = 20.0;
    j->best_view_frac = 0.5;
    j->special_mult = 2.5f;
    j->rp_glimpse_vis = 0.90f; // fallback defaults; config.c is the source
    j->rp_seen_vis = 1.60f;    // of truth (pacing package, 2026-12-18)
    j->rp_glimpse_frac = 0.35f;
    j->rp_seen_frac = 0.70f;
    j->rp_multiplier = 0.5;
    snprintf(j->path, sizeof j->path, "%s", path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    if (!fgets(line, sizeof line, f)) { fclose(f); return; } // header
    while (fgets(line, sizeof line, f)) {
        char date[20], id[16], scope[48];
        long rp;
        float bortle, seeing, quality = 1.0f;
        // quality column is new (13.4); older 8-column rows parse without it
        int nf = sscanf(line, "%19[^,],%15[^,],%ld,%47[^,],%*[^,],%*[^,],%f,%f,%f",
                        date, id, &rp, scope, &bortle, &seeing, &quality);
        if (nf < 3) continue;
        j->rp += rp;
        // bonus rows pay their RP but never occupy dedup slots (A4)
        if (journal_id_is_bonus(id)) continue;
        int bi = logged_index(j, id);
        if (bi < 0) bi = logged_add(j, id);
        if (nf < 6 || bortle <= 0.5f || bi < 0) continue; // not an eyepiece row
        float ap = scope_aperture(scope);
        if (ap <= 0) continue;
        float score = journal_view_score(ap, bortle, seeing, quality);
        if (score > j->best[bi].score)
            j->best[bi] = (BestView){ score, ap, bortle, seeing };
        // latest sighting per id: the seasonal-return clock replays with us
        int y, mo, dd, h, mi;
        if (sscanf(date, "%d-%d-%dT%d:%d", &y, &mo, &dd, &h, &mi) == 5) {
            double rjd = astro_jd_from_civil(y, mo, dd, h, mi, 0);
            if (rjd > j->seen_jd[bi]) j->seen_jd[bi] = rjd;
        }
    }
    fclose(f);
}

bool journal_ever_logged(const Journal *j, const char *id) {
    return logged_index(j, id) >= 0;
}

bool journal_is_tracked(const Journal *j, const Dso *d) {
    for (int i = 0; i < j->ntrack; i++)
        if (j->track[i].dso == d) return true;
    return false;
}

void journal_frame_begin(Journal *j) {
    for (int i = 0; i < j->ntrack; i++) j->track[i].seen = false;
}

void journal_observe(Journal *j, const Dso *d, float vis, double sim_dt,
                     float rate) {
    for (int i = 0; i < j->ntrack; i++) {
        if (j->track[i].dso == d) {
            j->track[i].seen = true;
            j->track[i].vis = vis;
            j->track[i].rate = rate;
            j->track[i].dwell_s += sim_dt * rate;
            return;
        }
    }
    if (j->ntrack < JOURNAL_MAX_TRACK) {
        Track *t = &j->track[j->ntrack++];
        t->dso = d;
        t->dwell_s = 0;
        t->vis = vis;
        t->rate = rate;
        t->seen = true;
    }
}

void journal_frame_end(Journal *j) {
    int w = 0;
    for (int i = 0; i < j->ntrack; i++)
        if (j->track[i].seen) j->track[w++] = j->track[i];
    j->ntrack = w;
}

bool journal_ready_i(const Journal *j, int i) {
    return i < j->ntrack && j->track[i].dwell_s >= j->dwell_need_s;
}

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
    return 10; // OC and the rest
}

long journal_log_i(Journal *j, int i, double jd,
                   const Loadout *l, float bortle, float seeing, float rp_mult) {
    if (!journal_ready_i(j, i)) return 0;
    const Dso *d = j->track[i].dso;
    float vis = j->track[i].vis;

    long rp = type_base_rp(d->type);
    // View-quality tier (SPEC 14 A3): detection is not an observation. A
    // naked-eye glimpse of M33 must not pay telescope rates; the first-time
    // x5 below applies AFTER this scaling, so coming back with aperture and
    // holding it steady is where the money is. Only diffuse deep-sky light
    // is tiered — a double is split or not, a lunar feature resolved or not,
    // a planet identified or not (their difficulty pay is the vis bonus).
    bool tiered = strcmp(d->type, "DBL") && strcmp(d->type, "LUN")
               && strcmp(d->type, "SOL");
    // Harder sightings pay more — but the hardness bonus is computed from
    // the TIER-CLAMPED vis, or a glimpse's giant bonus would cancel its
    // tier cut (the year-sim showed glimpses paying ~90% of held views).
    float hvis = tiered && vis < j->rp_seen_vis ? j->rp_seen_vis : vis;
    if (hvis < 3.0f) rp += (long)((3.0f - hvis) * rp * 0.6f);
    if (tiered) {
        if (vis < j->rp_glimpse_vis) rp = (long)(rp * j->rp_glimpse_frac);
        else if (vis < j->rp_seen_vis) rp = (long)(rp * j->rp_seen_frac);
        if (rp < 1) rp = 1;
    }
    // Resolved globular core (SPEC 14 A3): 300mm+ turns GCs into star cities.
    if (l->scope->aperture_mm >= 300.0f && !strcmp(d->type, "GC"))
        rp += rp / 4;
    float score = journal_view_score(l->scope->aperture_mm, bortle, seeing,
                                     rp_mult);
    int bi = logged_index(j, d->id);
    if (bi < 0) {
        bi = logged_add(j, d->id);
        if (bi >= 0) {
            rp *= 5; // first light on this object (only if registered: a
                     // full ledger must not become an endless x5 well)
            j->best[bi] = (BestView){ score, l->scope->aperture_mm, bortle, seeing };
        }
    } else {
        bool pb = score > j->best[bi].score;
        if (pb) // best view yet: the record updates whatever gets paid
            j->best[bi] = (BestView){ score, l->scope->aperture_mm, bortle, seeing };
        // Seasonal return: first log of a new apparition pays half the
        // first-light value. The Moon and planets have no apparitions in
        // this sense; everything that rises and sets with the year does.
        if (j->seen_jd[bi] > 0 && jd - j->seen_jd[bi] >= JOURNAL_SEASON_DAYS
            && strcmp(d->type, "LUN") && strcmp(d->type, "SOL")) {
            rp = (long)(rp * 5 * JOURNAL_SEASON_FRAC);
            j->last_seasonal = true;
        } else if (pb) {
            // a fraction of the full first-time payout (13.4)
            rp = (long)(rp * 5 * j->best_view_frac);
            j->last_best_view = true;
        } else {
            rp /= 6;
            if (rp < 1) rp = 1;
        }
    }
    if (bi >= 0) j->seen_jd[bi] = jd;
    rp = (long)(rp * rp_mult);
    if (rp < 1) rp = 1;
    // Event multipliers don't stack: tonight's special (13.1) vs the Messier
    // Marathon (13.8, Messier ids are "M<digit>...") — the larger one applies.
    float evmult = 1.0f;
    if (j->special_id[0] && !strcmp(d->id, j->special_id))
        evmult = j->special_mult;
    if (j->marathon && d->id[0] == 'M' && d->id[1] >= '0' && d->id[1] <= '9'
        && evmult < 2.0f)
        evmult = 2.0f;
    // A well-presented limb feature (14 C2 libration rotation) pays x2.
    if (!strcmp(d->type, "LUN"))
        for (int li = 0; li < j->nlibration; li++)
            if (!strcmp(d->id, j->libration_ids[li]) && evmult < 2.0f)
                evmult = 2.0f;
    rp = (long)(rp * evmult);
    rp = (long)(rp * j->rp_multiplier); // global economy scale (settings.cfg)
    if (rp < 1) rp = 1;
    j->rp += rp;

    FILE *f = j->ephemeral ? NULL : fopen(j->path, "a");
    if (f) {
        if (ftell(f) == 0)
            fprintf(f, "date_utc,id,rp,scope,eyepiece,filter,bortle,seeing,quality\n");
        int y, mo, dd, h, mi, s;
        astro_jd_to_civil(jd, &y, &mo, &dd, &h, &mi, &s);
        fprintf(f, "%04d-%02d-%02dT%02d:%02d,%s,%ld,%s,%s,%s,%.1f,%.1f,%.2f\n",
                y, mo, dd, h, mi, d->id, rp, l->scope->name, l->ep->name,
                OPTICS_FILTER_NAMES[l->filter], bortle, seeing, rp_mult);
        fclose(f);
    }

    // remove the logged entry, keep the rest observing
    for (int k = i; k < j->ntrack - 1; k++) j->track[k] = j->track[k + 1];
    j->ntrack--;
    return rp;
}

long journal_award(Journal *j, double jd, const char *id, long rp,
                   const char *what) {
    if (journal_ever_logged(j, id)) return 0;
    // Bonus-pattern ids pay without a dedup slot; anything else must land in
    // the ledger or be refused — paying an unregistered award would re-award
    // it on every poll (the pre-14 overflow bug).
    if (!journal_id_is_bonus(id) && logged_add(j, id) < 0) {
        fprintf(stderr, "journal: award '%s' (+%ld RP) refused: full ledger"
                        " would re-award it forever\n", id, rp);
        return 0;
    }
    j->rp += rp;
    FILE *f = j->ephemeral ? NULL : fopen(j->path, "a");
    if (f) {
        if (ftell(f) == 0)
            fprintf(f, "date_utc,id,rp,scope,eyepiece,filter,bortle,seeing\n");
        int y, mo, dd, h, mi, s;
        astro_jd_to_civil(jd, &y, &mo, &dd, &h, &mi, &s);
        fprintf(f, "%04d-%02d-%02dT%02d:%02d,%s,%ld,%s,-,-,0,0\n",
                y, mo, dd, h, mi, id, rp, what);
        fclose(f);
    }
    return rp;
}
