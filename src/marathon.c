// Messier Marathon (SPEC 14 C1): briefing, in-run HUD, and the score card.
// Pure overlay module — it reads the catalog and an (ephemeral) journal and
// draws; the only file it ever writes is marathon_best.txt.
#include "marathon.h"
#include "astro.h"
#include "optics.h"
#include "save.h"
#include "ui.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAR_BEST_FILE "marathon_best.txt"

// Three good marathon nights, each checked against astro_moon_phase:
// 2026-03-19 (0.8% waxing), 2027-03-08 (0.2% waxing), 2028-03-26 (0.4% waxing).
static const struct { int y, mo, d; } MAR_DATES[MAR_NNIGHTS] = {
    { 2026, 3, 19 }, { 2027, 3, 8 }, { 2028, 3, 26 },
};

static const Color MAR_GOLD = { 235, 210, 140, 255 };
static const Color MAR_GREY = { 150, 158, 175, 255 };
static const Color MAR_DIM  = { 110, 116, 130, 255 };

void marathon_reset(Marathon *m) { memset(m, 0, sizeof *m); }

long marathon_night_jd(int i) {
    if (i < 0 || i >= MAR_NNIGHTS) i = 0;
    return (long)floor(astro_jd_from_civil(MAR_DATES[i].y, MAR_DATES[i].mo,
                                           MAR_DATES[i].d, 12, 0, 0));
}

void marathon_night_label(int i, char *buf, int cap) {
    double frac;
    bool wax;
    astro_moon_phase(marathon_night_jd(i) + 0.35, &frac, &wax);
    snprintf(buf, (size_t)cap, "%04d-%02d-%02d   moon %.0f%%",
             MAR_DATES[i].y, MAR_DATES[i].mo, MAR_DATES[i].d, frac * 100.0);
}

int marathon_count(const Catalog *cat, const Journal *j) {
    int n = 0;
    for (int i = 0; i < cat->nmessier; i++)
        if (journal_ever_logged(j, cat->dsos[i].id)) n++;
    return n;
}

static void mar_load_best(int *n, char *date, int cap) {
    *n = 0;
    if (cap > 0) date[0] = 0;
    FILE *f = fopen(MAR_BEST_FILE, "r");
    if (!f) return;
    char d[16] = { 0 };
    if (fscanf(f, "%d %15s", n, d) >= 1 && cap > 0)
        snprintf(date, (size_t)cap, "%s", d);
    fclose(f);
}

// Shared session formatters, defined in game.c (one HH:MM convention).
void fmt_time(double jd, const Config *cfg, char *buf, int cap);
void fmt_dur(double days, char *buf, int cap);
#define mar_fmt_time fmt_time
#define mar_fmt_dur fmt_dur

// ---------------- briefing ----------------

int marathon_brief_frame(Marathon *m) {
    int act = 0;
    BeginDrawing();
    ui_frame_start();
    ClearBackground((Color){ 14, 16, 22, 255 });
    DrawText("MESSIER MARATHON", 24, 20, 20, RAYWHITE);
    DrawText("One March night a year, the moon stays home and all 110 Messier "
             "objects fit", 24, 56, 12, MAR_GREY);
    DrawText("between dusk and dawn. In theory. The western galaxies go down "
             "with the twilight;", 24, 72, 12, MAR_GREY);
    DrawText("M30 comes up with the sun. Order matters. Nothing tonight is "
             "saved - the count is the score.", 24, 88, 12, MAR_GREY);

    DrawText("THE NIGHT  (new moon; marathon nights run clear)", 24, 128, 10,
             MAR_GREY);
    for (int i = 0; i < MAR_NNIGHTS; i++) {
        char lab[48];
        marathon_night_label(i, lab, sizeof lab);
        if (ui_row((Rectangle){ 24, (float)(144 + i * 22), 340, 20 }, lab,
                   NULL, m->night_i == i, RAYWHITE))
            m->night_i = i;
    }

    DrawText("THE KIT", 24, 224, 10, MAR_GREY);
    if (ui_row((Rectangle){ 24, 240, 520, 20 },
               "the classic rig - 200mm Dob, every eyepiece, Telrad, 9x50, "
               "full atlas", NULL, m->gear == 0, RAYWHITE))
        m->gear = 0;
    // your own observers' gear (read-only peeks of the three save slots)
    static Save peeks[3];
    static bool occ[3];
    static double peeked_at = -10;
    static int bn = -1; // best-run file, read on the same 1 s cadence
    static char bd[16];
    if (GetTime() - peeked_at > 1.0) {
        for (int sl = 0; sl < 3; sl++) {
            char sp[16];
            snprintf(sp, sizeof sp, "save%d.txt", sl + 1);
            occ[sl] = save_load(&peeks[sl], sp);
        }
        mar_load_best(&bn, bd, sizeof bd);
        peeked_at = GetTime();
    }
    int gy = 262;
    for (int sl = 0; sl < 3; sl++) {
        if (!occ[sl]) continue;
        if (ui_row((Rectangle){ 24, (float)gy, 520, 20 },
                   TextFormat("slot %d gear - %s", sl + 1,
                              peeks[sl].site[0] ? peeks[sl].site : "observer"),
                   NULL, m->gear == sl + 1, RAYWHITE))
            m->gear = sl + 1;
        gy += 22;
    }
    if (m->gear > 0 && !occ[m->gear - 1]) m->gear = 0; // slot vanished
    DrawText("logs come at half the usual dwell tonight. it's a race.",
             24, gy + 12, 10, MAR_GOLD);

    if (bn > 0)
        DrawText(TextFormat("best run: %d / 110   (%s)", bn, bd),
                 24, GetScreenHeight() - 104, 12, MAR_GOLD);

    if (ui_button((Rectangle){ 24, (float)GetScreenHeight() - 64, 180, 38 },
                  "Begin at dusk"))
        act = 1;
    if (ui_button((Rectangle){ 216, (float)GetScreenHeight() - 64, 110, 38 },
                  "Back") || IsKeyPressed(KEY_ESCAPE))
        act = -1;
    EndDrawing();
    return act;
}

// ---------------- in-run HUD ----------------

void marathon_hud(const Marathon *m, const Catalog *cat, const Journal *j,
                  const Config *cfg, double jd, double dawn_jd) {
    (void)m;
    // the 110-id count scans the ledger; recount only when a log landed
    static int count_key = -1, count_n = 0;
    if (j->nlogged != count_key) {
        count_key = j->nlogged;
        count_n = marathon_count(cat, j);
    }
    int n = count_n;

    // the three unlogged Messiers setting within 90 min; once per sim-minute
    static long cache_key = -1;
    static int cache_n = -1;
    static char soon_txt[96];
    long key = (long)(jd * 1440.0);
    if (key != cache_key || n != cache_n) {
        cache_key = key;
        cache_n = n;
        int top_min[3];
        char top_id[3][16];
        int ntop = 0;
        for (int i = 0; i < cat->nmessier; i++) {
            const Dso *d = &cat->dsos[i];
            if (journal_ever_logged(j, d->id)) continue;
            double alt, az;
            astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                   d->ra, d->dec, &alt, &az);
            if (alt <= 0) continue;
            double t1 = jd + 90.0 / 1440.0;
            astro_altaz_from_j2000(t1, cfg->longitude, cfg->latitude,
                                   d->ra, d->dec, &alt, &az);
            if (alt > 0) continue; // not setting inside the window
            double a = jd, b = t1;
            for (int k = 0; k < 10; k++) { // bisect the horizon crossing
                double mid = (a + b) * 0.5;
                astro_altaz_from_j2000(mid, cfg->longitude, cfg->latitude,
                                       d->ra, d->dec, &alt, &az);
                if (alt > 0) a = mid; else b = mid;
            }
            int mins = (int)(((a + b) * 0.5 - jd) * 1440.0 + 0.5);
            // keep the three soonest
            int at = ntop < 3 ? ntop : -1;
            for (int k = 0; k < ntop; k++)
                if (mins < top_min[k]) { at = k; break; }
            if (at < 0) continue;
            for (int k = (ntop < 3 ? ntop : 2); k > at; k--) {
                top_min[k] = top_min[k - 1];
                snprintf(top_id[k], 16, "%s", top_id[k - 1]);
            }
            top_min[at] = mins;
            snprintf(top_id[at], 16, "%s", d->id);
            if (ntop < 3) ntop++;
        }
        if (!ntop) {
            snprintf(soon_txt, sizeof soon_txt, "setting soon: -");
        } else {
            int off = snprintf(soon_txt, sizeof soon_txt, "setting soon:");
            for (int k = 0; k < ntop && off < (int)sizeof soon_txt - 14; k++)
                off += snprintf(soon_txt + off, sizeof soon_txt - (size_t)off,
                                "  %s %d:%02d", top_id[k],
                                top_min[k] / 60, top_min[k] % 60);
        }
    }

    int W = GetScreenWidth();
    int x0 = W - 780, sw = 522; // clear of the chart HUD and the eyepiece rail
    DrawRectangle(x0, 0, sw, 24, (Color){ 16, 14, 8, 225 });
    DrawRectangleLines(x0, 0, sw, 24, (Color){ 92, 74, 44, 255 });
    DrawText(TextFormat("M %d/%d", n, cat->nmessier), x0 + 10, 5, 14, MAR_GOLD);
    char left[12];
    mar_fmt_dur(dawn_jd - jd, left, sizeof left);
    DrawText(TextFormat("dawn in %s", left), x0 + 104, 7, 12,
             (Color){ 200, 190, 150, 255 });
    DrawText(soon_txt, x0 + 206, 7, 12, (Color){ 190, 200, 215, 255 });
}

// ---------------- the score card ----------------

void marathon_finish(Marathon *m, const Catalog *cat, const Journal *j,
                     const Config *cfg, double jd) {
    m->score = marathon_count(cat, j);
    m->total = cat->nmessier;
    m->end_jd = jd;
    m->rush_missed[0] = 0;
    m->nmissed_other = 0;
    int off = 0;
    double rush_end = m->start_jd + 3.0 / 24.0; // the evening window
    for (int i = 0; i < cat->nmessier; i++) {
        const Dso *d = &cat->dsos[i];
        if (journal_ever_logged(j, d->id)) continue;
        double alt, az;
        astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                               d->ra, d->dec, &alt, &az);
        if (alt > 0) continue; // still up: not "got away"
        bool was_up = false;
        for (double t = m->start_jd; t < jd && !was_up; t += 30.0 / 1440.0) {
            astro_altaz_from_j2000(t, cfg->longitude, cfg->latitude,
                                   d->ra, d->dec, &alt, &az);
            if (alt > 0) was_up = true;
        }
        if (!was_up) continue; // never rose tonight
        double a3;
        astro_altaz_from_j2000(rush_end < jd ? rush_end : jd, cfg->longitude,
                               cfg->latitude, d->ra, d->dec, &a3, &az);
        if (a3 <= 0 && off < (int)sizeof m->rush_missed - 8) {
            off += snprintf(m->rush_missed + off,
                            sizeof m->rush_missed - (size_t)off,
                            "%s%s", off ? ", " : "", d->id);
        } else {
            m->nmissed_other++;
        }
    }

    mar_load_best(&m->prev_best, m->prev_best_date, sizeof m->prev_best_date);
    m->new_best = m->score > m->prev_best;
    if (m->new_best) {
        FILE *f = fopen(MAR_BEST_FILE, "w");
        if (f) {
            fprintf(f, "%d %04d-%02d-%02d\n", m->score, MAR_DATES[m->night_i].y,
                    MAR_DATES[m->night_i].mo, MAR_DATES[m->night_i].d);
            fclose(f);
        }
    }
}

bool marathon_card_frame(const Marathon *m, const Config *cfg) {
    bool done = false;
    BeginDrawing();
    ui_frame_start();
    ClearBackground((Color){ 8, 10, 15, 255 });
    DrawText("MESSIER MARATHON", 24, 20, 20, RAYWHITE);
    DrawText(TextFormat("the night of %04d-%02d-%02d", MAR_DATES[m->night_i].y,
                        MAR_DATES[m->night_i].mo, MAR_DATES[m->night_i].d),
             24, 48, 12, MAR_GREY);

    int mx = GetScreenWidth() / 2;
    const char *big = TextFormat("%d / %d", m->score, m->total);
    DrawText(big, mx - MeasureText(big, 64) / 2, 120, 64, MAR_GOLD);

    char t0[8], t1[8], dur[12];
    mar_fmt_time(m->start_jd, cfg, t0, sizeof t0);
    mar_fmt_time(m->end_jd, cfg, t1, sizeof t1);
    mar_fmt_dur(m->end_jd - m->start_jd, dur, sizeof dur);
    const char *tl = TextFormat("dusk %s - %s   (%s under the sky)", t0, t1, dur);
    DrawText(tl, mx - MeasureText(tl, 12) / 2, 204, 12, MAR_GREY);

    int ly = 244;
    if (m->rush_missed[0]) {
        const char *ml = TextFormat("missed in the evening rush: %s",
                                    m->rush_missed);
        DrawText(ml, mx - MeasureText(ml, 12) / 2, ly, 12,
                 (Color){ 200, 150, 120, 255 });
        ly += 20;
    }
    if (m->nmissed_other > 0) {
        const char *ml = TextFormat("%d more set unseen", m->nmissed_other);
        DrawText(ml, mx - MeasureText(ml, 12) / 2, ly, 12, MAR_DIM);
        ly += 20;
    }
    ly += 10;
    if (m->new_best) {
        const char *bl = m->prev_best > 0
            ? TextFormat("a new best. the old mark was %d (%s).", m->prev_best,
                         m->prev_best_date)
            : "a mark on the books. beat it next March.";
        DrawText(bl, mx - MeasureText(bl, 12) / 2, ly, 12, MAR_GOLD);
        ly += 20;
    } else if (m->prev_best > 0) {
        const char *bl = TextFormat("best run: %d / %d   (%s)", m->prev_best,
                                    m->total, m->prev_best_date);
        DrawText(bl, mx - MeasureText(bl, 12) / 2, ly, 12, MAR_GREY);
        ly += 20;
    }

    const char *voice =
          m->score >= m->total ? "nobody does this. you did this."
        : m->score >= 100 ? "the dawn took the last of them. it always asks "
                            "for something."
        : m->score >= 70  ? "a real marathon. the sky kept a few back for "
                            "next March."
        : m->score >= 40  ? "half the catalog in one night. Messier took a "
                            "lifetime."
        : m->score >= 10  ? "the list is long on purpose. now you know how long."
        : m->score >= 1   ? "one found is more than most people will ever find."
                          : "the sky was clear. next March it will be again.";
    DrawText(voice, mx - MeasureText(voice, 14) / 2, ly + 16, 14,
             (Color){ 200, 206, 220, 255 });

    if (ui_button((Rectangle){ 24, (float)GetScreenHeight() - 64, 140, 38 },
                  "Continue") || IsKeyPressed(KEY_ENTER))
        done = true;
    EndDrawing();
    return done;
}
