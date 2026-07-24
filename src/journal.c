#include "journal.h"
#include "astro.h"
#include <stdio.h>
#include <string.h>

void journal_init(Journal *j, const char *path) {
    memset(j, 0, sizeof *j);
    j->dwell_need_s = 20.0;
    snprintf(j->path, sizeof j->path, "%s", path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    if (!fgets(line, sizeof line, f)) { fclose(f); return; } // header
    while (fgets(line, sizeof line, f)) {
        char id[16];
        long rp;
        if (sscanf(line, "%*[^,],%15[^,],%ld", id, &rp) == 2) {
            if (!journal_ever_logged(j, id) && j->nlogged < 512)
                snprintf(j->logged_ids[j->nlogged++], 16, "%s", id);
            j->rp += rp;
        }
    }
    fclose(f);
}

bool journal_ever_logged(const Journal *j, const char *id) {
    for (int i = 0; i < j->nlogged; i++)
        if (!strcmp(j->logged_ids[i], id)) return true;
    return false;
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
    // Harder sightings pay more: barely-visible (score ~0-1) up to triple.
    if (vis < 3.0f) rp += (long)((3.0f - vis) * rp * 0.6f);
    bool first = !journal_ever_logged(j, d->id);
    if (first) {
        rp *= 5;
        if (j->nlogged < 512)
            snprintf(j->logged_ids[j->nlogged++], 16, "%s", d->id);
    } else {
        rp /= 4;
        if (rp < 1) rp = 1;
    }
    rp = (long)(rp * rp_mult);
    if (rp < 1) rp = 1;
    j->rp += rp;

    FILE *f = fopen(j->path, "a");
    if (f) {
        if (ftell(f) == 0)
            fprintf(f, "date_utc,id,rp,scope,eyepiece,filter,bortle,seeing\n");
        int y, mo, dd, h, mi, s;
        astro_jd_to_civil(jd, &y, &mo, &dd, &h, &mi, &s);
        fprintf(f, "%04d-%02d-%02dT%02d:%02d,%s,%ld,%s,%s,%s,%.1f,%.1f\n",
                y, mo, dd, h, mi, d->id, rp, l->scope->name, l->ep->name,
                OPTICS_FILTER_NAMES[l->filter], bortle, seeing);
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
    if (j->nlogged < 512)
        snprintf(j->logged_ids[j->nlogged++], 16, "%s", id);
    j->rp += rp;
    FILE *f = fopen(j->path, "a");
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
