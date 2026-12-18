// The game proper: calendar hub -> night session -> dawn -> calendar.
// Time only moves forward. The sandbox build (sandbox.c) keeps the free tools.
#include "raylib.h"
#include "astro.h"
#include "config.h"
#include "catalog.h"
#include "chart.h"
#include "optics.h"
#include "skymodel.h"
#include "mount.h"
#include "journal.h"
#include "eyepiece.h"
#include "weather.h"
#include "save.h"
#include "ui.h"
#include "solarsys.h"
#include "special.h"
#include "events.h"
#include "incidents.h"
#include "programs.h"
#include "mentor.h"
#include "marathon.h"
#include "audio.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <time.h>

#define GAME_TITLE "FIRST LIGHT"
#define GAME_VERSION "v0.9"

// sandbox.c (compiled into both binaries). embedded=true is "Just Observe"
// (SPEC 14 C7): returns to the caller on ESC instead of owning the window.
int sandbox_run_mode(Config *cfg, Catalog *cat, bool embedded);

typedef enum { SCR_MENU, SCR_NEWGAME, SCR_SETTINGS, SCR_CALENDAR, SCR_ALIGN,
               SCR_SESSION, SCR_SUMMARY, SCR_SHOP, SCR_JOURNAL, SCR_TRACE,
               SCR_CEREMONY, SCR_MAR_BRIEF, SCR_MAR_END } Screen;

typedef enum { IT_SCOPE, IT_EP, IT_FILTER, IT_MOUNT, IT_ACC } ItemKind;
typedef struct {
    ItemKind kind;
    int index;      // into optics tables, FilterId, or mount level
    long price;
    const char *note;
} ShopItem;

static const ShopItem SHOP[] = {
    { IT_SCOPE, 10, 400,  "grab-and-go: huge fields, both eyes" },
    { IT_SCOPE, 11, 700,  "big binos: comet & Milky Way sweeper" },
    { IT_SCOPE, 0, 1500,  "your first telescope (25+10mm eyepieces included)" },
    { IT_SCOPE, 1, 900,   "sharper glass, wider fields" },
    { IT_SCOPE, 2, 1600,  "first real aperture jump" },
    { IT_SCOPE, 3, 2800,  "the classic light bucket" },
    { IT_SCOPE, 4, 5200,  "serious aperture" },
    { IT_SCOPE, 5, 4200,  "planets and doubles specialist" },
    { IT_SCOPE, 6, 7000,  "deep-sky glass to grow old with" },
    { IT_EP, 0, 250,      "lowest power, widest field" },
    { IT_EP, 3, 350,      "high power for steady nights" },
    { IT_EP, 4, 900,      "82-deg immersion, low power" },
    { IT_EP, 5, 900,      "82-deg immersion, mid power" },
    { IT_EP, 6, 900,      "82-deg immersion, high power" },
    { IT_FILTER, FILT_MOON, 150, "tames lunar glare" },
    { IT_FILTER, FILT_UHC, 700,  "nebulae pop, sky darkens" },
    { IT_FILTER, FILT_OIII, 900, "planetaries and supernova remnants" },
    { IT_FILTER, FILT_ORANGE, 150, "planetary contrast: belts and caps bite" },
    { IT_MOUNT, 1, 1500,  "EQ mount: drift becomes one-axis" },
    { IT_MOUNT, 2, 1200,  "motor drive: the sky stands still (needs EQ)" },
    { IT_MOUNT, 3, 4500,  "GoTo system: slew to any catalog object (needs motor)" },
    { IT_ACC, 0, 600,     "polar scope: see exactly where the pole is" },
    { IT_ACC, 1, 2500,    "club membership: the big scopes + dark-site nights" },
    { IT_ACC, 2, 300,     "pocket atlas: bright Messiers appear on your chart" },
    { IT_ACC, 3, 800,     "full atlas: every deep-sky object on the chart" },
    { IT_ACC, 4, 250,     "Telrad: bullseye rings make aiming twice as accurate" },
    { IT_ACC, 5, 500,     "9x50 finder: a magnified wide-field view for star hopping" },
    { IT_ACC, 6, 300,     "observing chair: a braced eye sees 0.2 mag deeper" },
    { IT_ACC, 7, 250,     "dew heater: humid nights stop ending your sessions" },
};
#define NSHOP ((int)(sizeof SHOP / sizeof *SHOP))

static const char *MOUNT_NAMES[] = { "alt-az (manual)", "EQ (manual)", "EQ + motor drive", "EQ + GoTo" };

#ifdef STARGAZER_DEMO
// The demo (SPEC 14 C8) is one real week: 2026-08-08 .. 08-14. The Perseids
// peak (8/12-13) lands on the Aug 12 new moon (illumination runs 20% -> 0%
// -> 6% across the week). Saves stay format-compatible with the full game;
// only the calendar window and the shop are narrowed.
#define DEMO_END_LINE "the sky goes on. the full game follows it."
static long demo_first_night(void) {
    static long first = 0;
    if (!first) first = (long)astro_jd_from_civil(2026, 8, 8, 12, 0, 0);
    return first;
}
#define DEMO_LAST_NIGHT (demo_first_night() + 6)
// Just enough of the gear ladder to taste it: the 7x50s, the 60mm (which
// bundles the 25/10mm Plossls), and the 32mm Plossl. Every other row stays
// visible — the ladder is the pitch — tagged "full game".
static bool demo_item_allowed(const ShopItem *it) {
    return (it->kind == IT_SCOPE &&
            (it->index == 0 || it->index == SCOPE_IDX_BINO_7X50)) ||
           (it->kind == IT_EP && it->index == 0);
}
#endif

static bool item_owned(const Save *sv, const ShopItem *it) {
    switch (it->kind) {
        case IT_SCOPE:  return (sv->owned_scopes >> it->index) & 1u;
        case IT_EP:     return (sv->owned_eps >> it->index) & 1u;
        case IT_FILTER: return (sv->owned_filters >> it->index) & 1u;
        case IT_MOUNT:  return sv->mount_level >= it->index;
        case IT_ACC:    return (sv->owned_acc >> it->index) & 1u;
    }
    return false;
}

static const char *item_name(const ShopItem *it) {
    switch (it->kind) {
        case IT_SCOPE:  return OPTICS_SCOPES[it->index].name;
        case IT_EP:     return OPTICS_EYEPIECES[it->index].name;
        case IT_FILTER: return OPTICS_FILTER_NAMES[it->index];
        case IT_MOUNT:  return MOUNT_NAMES[it->index];
        case IT_ACC:
            return it->index == 0 ? "polar scope"
                 : it->index == 1 ? "club membership"
                 : it->index == 2 ? "pocket atlas"
                 : it->index == 3 ? "full atlas"
                 : it->index == 4 ? "Telrad"
                 : it->index == 5 ? "9x50 finder"
                 : it->index == 6 ? "observing chair" : "dew heater";
    }
    return "?";
}

static int next_owned(unsigned mask, int cur, int n, int dir) {
    for (int k = 1; k <= n; k++) {
        int i = ((cur + dir * k) % n + n) % n;
        if ((mask >> i) & 1u) return i;
    }
    return cur;
}

// Find the JD (within [t0,t1]) where the sun crosses `alt_deg` going down/up.
static double sun_cross(double t0, double t1, double alt_deg, const Config *cfg) {
    double prev = t0, prev_alt = 1e9;
    for (double t = t0; t <= t1; t += 4.0 / 1440.0) {
        double ra, dec, alt, az;
        astro_sun_radec(t, &ra, &dec);
        astro_altaz_from_j2000(t, cfg->longitude, cfg->latitude, ra, dec, &alt, &az);
        if (prev_alt < 1e8 && ((prev_alt > alt_deg) != (alt > alt_deg)))
            return (prev + t) * 0.5;
        prev = t; prev_alt = alt;
    }
    return t1;
}

// First moonrise (moon altitude crossing 0 going up) in [t0,t1], or 0 if none.
static double moon_rise_time(double t0, double t1, const Config *cfg) {
    double prev = t0, prev_alt = 1e9;
    for (double t = t0; t <= t1; t += 4.0 / 1440.0) {
        double ra, dec, alt, az;
        astro_moon_radec(t, &ra, &dec);
        astro_altaz_from_j2000(t, cfg->longitude, cfg->latitude, ra, dec, &alt, &az);
        if (prev_alt < 1e8 && prev_alt < 0 && alt >= 0) {
            double a = prev, b = t;
            for (int k = 0; k < 12; k++) {
                double m = (a + b) * 0.5;
                astro_moon_radec(m, &ra, &dec);
                astro_altaz_from_j2000(m, cfg->longitude, cfg->latitude,
                                       ra, dec, &alt, &az);
                if (alt < 0) a = m; else b = m;
            }
            return (a + b) * 0.5;
        }
        prev = t; prev_alt = alt;
    }
    return 0;
}

void fmt_dur(double days, char *buf, int cap) {
    int mins = (int)(days * 1440.0 + 0.5);
    if (mins < 0) mins = 0;
    snprintf(buf, cap, "%d:%02d", mins / 60, mins % 60);
}

// Was `id` already in the journal before this session? (n0 = nlogged snapshot)
static bool logged_before(const Journal *j, int n0, const char *id) {
    for (int i = 0; i < n0 && i < j->nlogged; i++)
        if (!strcmp(j->logged_ids[i], id)) return true;
    return false;
}

// Which observing night a ledger timestamp belongs to (same convention as
// programs.c: sessions run sunset..dawn, all inside [night+0.17, night+1.1)).
#define night_of_jd fl_night_of // one convention, lives in util.h

// Is a ledger row's scope column a real instrument (an eyepiece log), or an
// award row's source note ("star chart", "streak bonus", ...)?
static bool is_scope_name(const char *s) {
    for (int i = 0; i < OPTICS_NSCOPES; i++)
        if (!strcmp(s, OPTICS_SCOPES[i].name)) return true;
    return false;
}

// Rows the player never "observed": streak bonuses (legacy), certificates,
// achievements, save-recovery grants. Shown as notes, not objects.
static bool ledger_row_is_mech(const char *id) {
    return !strncmp(id, "streak-", 7) || !strncmp(id, "PROG_", 5) ||
           !strncmp(id, "ACH_", 4) || !strcmp(id, "RECOVERY");
}

// ---- GoTo name resolution (14 C5): everything slewable answers ----
// Case-insensitive prefix match ("jup" finds Jupiter, "alb" Albireo).
static bool ci_prefix(const char *q, const char *name) {
    for (; *q; q++, name++) {
        char a = *q, b = *name;
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (b >= 'a' && b <= 'z') b = (char)(b - 32);
        if (a != b) return false;
    }
    return true;
}
static bool ci_eq(const char *q, const char *name) {
    return ci_prefix(q, name) && strlen(q) == strlen(name);
}

// DSOs, planets + the Moon, doubles, and the comet currently in the sky.
// Exact id match wins; otherwise the first name-prefix match (solar system
// and doubles first, so "M" doesn't shadow "Mizar" behind 300 Messiers).
static const Dso *goto_find(const Catalog *cat, double jd, const char *q) {
    const Dso *sold = solarsys_dsos(jd);
    const Dso *cm = events_comet(jd);
    for (int i = 0; i < cat->ndsos; i++)
        if (ci_eq(q, cat->dsos[i].id)) return &cat->dsos[i];
    for (int i = 0; i < SOLAR_NBODIES; i++)
        if (ci_eq(q, sold[i].id)) return &sold[i];
    for (int i = 0; i < cat->ndbls; i++)
        if (ci_eq(q, cat->dbl_dsos[i].id)) return &cat->dbl_dsos[i];
    if (cm && ci_eq(q, cm->id)) return cm;
    for (int i = 0; i < SOLAR_NBODIES; i++)
        if (ci_prefix(q, sold[i].id)) return &sold[i];
    for (int i = 0; i < cat->ndbls; i++)
        if (ci_prefix(q, cat->dbl_dsos[i].id)) return &cat->dbl_dsos[i];
    if (cm && ci_prefix(q, cm->id)) return cm;
    for (int i = 0; i < cat->ndsos; i++)
        if (ci_prefix(q, cat->dsos[i].id)) return &cat->dsos[i];
    return NULL;
}

// ---- lifetime stats, derived from the ledger alone (14 C5 stats page) ----
typedef struct {
    int total_logs, distinct;
    int by_dso, by_lun, by_dbl, by_sol, by_evt;
    char first_date[12];
    long best_night_rp;
    char best_night_date[12];
    char friend_id[16];   // most-logged object (distinct nights)
    int friend_nights;
} LedgerStats;

static void ledger_stats(const char *path, const Catalog *cat, double jd,
                         LedgerStats *st) {
    memset(st, 0, sizeof *st);
    int nlun = 0;
    const Dso *lund = solarsys_feature_dsos();
    solarsys_features(&nlun);
    const Dso *sold = solarsys_dsos(jd); // ids only; the epoch is irrelevant
    static char oid[560][16];
    static long olast[560];
    static int ocnt[560];
    int noid = 0;
    long cur_night = LONG_MIN, night_rp = 0;
    char cur_date[12] = "";
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    if (!fgets(line, sizeof line, f)) { fclose(f); return; } // header
    while (fgets(line, sizeof line, f)) {
        int y, mo, d, hh, mi;
        char id[16];
        long rp;
        if (sscanf(line, "%d-%d-%dT%d:%d,%15[^,],%ld",
                   &y, &mo, &d, &hh, &mi, id, &rp) != 7)
            continue;
        long night = night_of_jd(astro_jd_from_civil(y, mo, d, hh, mi, 0));
        if (night != cur_night) { // rows are chronological: one pass suffices
            if (cur_night != LONG_MIN && night_rp > st->best_night_rp) {
                st->best_night_rp = night_rp;
                snprintf(st->best_night_date, sizeof st->best_night_date,
                         "%s", cur_date);
            }
            cur_night = night;
            night_rp = 0;
            snprintf(cur_date, sizeof cur_date, "%04d-%02d-%02d", y, mo, d);
        }
        night_rp += rp; // bonuses count toward the night's total
        int cls = -1;   // 0 dso, 1 lunar, 2 double, 3 solar, 4 event
        if (!strncmp(id, "Comet ", 6) || !strcmp(id, "ISS")
            || events_is_shower_name(id))
            cls = 4;
        for (int k = 0; k < SOLAR_NBODIES && cls < 0; k++)
            if (!strcmp(id, sold[k].id)) cls = 3;
        for (int k = 0; k < nlun && cls < 0; k++)
            if (!strcmp(id, lund[k].id)) cls = 1;
        for (int k = 0; k < cat->ndbls && cls < 0; k++)
            if (!strcmp(id, cat->dbl_dsos[k].id)) cls = 2;
        for (int k = 0; k < cat->ndsos && cls < 0; k++)
            if (!strcmp(id, cat->dsos[k].id)) cls = 0;
        if (cls < 0) continue; // traces, certificates, bonuses
        st->total_logs++;
        if (!st->first_date[0])
            snprintf(st->first_date, sizeof st->first_date,
                     "%04d-%02d-%02d", y, mo, d);
        if (cls == 0) st->by_dso++;
        else if (cls == 1) st->by_lun++;
        else if (cls == 2) st->by_dbl++;
        else if (cls == 3) st->by_sol++;
        else st->by_evt++;
        int oslot = -1;
        for (int k = 0; k < noid; k++)
            if (!strcmp(oid[k], id)) { oslot = k; break; }
        if (oslot < 0 && noid < 560) {
            oslot = noid++;
            snprintf(oid[oslot], 16, "%s", id);
            olast[oslot] = night - 1;
            ocnt[oslot] = 0;
        }
        if (oslot >= 0 && olast[oslot] != night) {
            ocnt[oslot]++;
            olast[oslot] = night;
            if (ocnt[oslot] > st->friend_nights) {
                st->friend_nights = ocnt[oslot];
                snprintf(st->friend_id, sizeof st->friend_id, "%s", oid[oslot]);
            }
        }
    }
    if (cur_night != LONG_MIN && night_rp > st->best_night_rp) {
        st->best_night_rp = night_rp;
        snprintf(st->best_night_date, sizeof st->best_night_date, "%s", cur_date);
    }
    fclose(f);
    st->distinct = noid;
}

// F11 / Settings fullscreen toggle (14 C5): raylib wants the window sized to
// the monitor before entering fullscreen, and restored after leaving it.
static void apply_fullscreen(Config *cfg, bool want) {
    if (want != IsWindowFullscreen()) {
        if (want) {
            int mon = GetCurrentMonitor();
            SetWindowSize(GetMonitorWidth(mon), GetMonitorHeight(mon));
            ToggleFullscreen();
        } else {
            ToggleFullscreen();
            SetWindowSize(cfg->window_w, cfg->window_h);
        }
    }
    cfg->fullscreen = IsWindowFullscreen();
}

void fmt_time(double jd, const Config *cfg, char *buf, int cap) {
    int y, mo, d, h, mi, s;
    double off = astro_local_offset_hours(jd, cfg->longitude, NULL);
    astro_jd_to_civil(jd + off / 24.0, &y, &mo, &d, &h, &mi, &s);
    snprintf(buf, cap, "%02d:%02d", h, mi);
}

// Translucent dark pad behind HUD text so it stays readable against a
// bright twilight sky (14.C5). Cheap enough to draw at night too.
static void hud_backdrop(int x, int y, int w, int h) {
    DrawRectangle(x - 6, y - 4, w + 12, h + 8, (Color){ 6, 8, 12, 150 });
}

// The ONE door to disk for the active save. A marathon run borrows sv
// (gear/date/seed overwritten), so while it is active nothing may be
// persisted — every call site passes mar.active, and new code should
// go through here, never save_write directly.
static void save_commit(const Save *sv, const char *path, bool marathon) {
    if (marathon) return;
    save_write(sv, path);
}

static void moon_glyph(int x, int y, int r, double frac, bool waxing) {
    DrawCircle(x, y, (float)r, (Color){ 50, 52, 60, 255 });
    unsigned char lum = (unsigned char)(90 + frac * 165);
    DrawCircle(x, y, (float)r * (0.35f + (float)frac * 0.65f),
               (Color){ lum, lum, (unsigned char)(lum * 0.92f), 255 });
    DrawText(waxing ? ")" : "(", x + r + 2, y - 5, 10, (Color){ 120, 120, 130, 255 });
}

// Build the trace mini-game's node/segment lists for constellation ci.
static void trace_build(const Catalog *cat, int ci,
                        float *tx, float *ty, float *tz, int *nn,
                        int *sa, int *sb, bool *sd, int *ns) {
    *nn = 0; *ns = 0;
    for (int si = 0; si < cat->nsegs && *ns < 64; si++) {
        if (strcmp(cat->segs[si].con, cat->cons[ci].con)) continue;
        int idx[2] = { -1, -1 };
        const float *ends[2] = { cat->segs[si].v1, cat->segs[si].v2 };
        for (int e = 0; e < 2; e++) {
            for (int k = 0; k < *nn; k++) {
                float dx = tx[k] - ends[e][0], dy = ty[k] - ends[e][1];
                if (dx * dx + dy * dy < 1e-8f && fabsf(tz[k] - ends[e][2]) < 1e-4f) {
                    idx[e] = k;
                    break;
                }
            }
            if (idx[e] < 0 && *nn < 48) {
                tx[*nn] = ends[e][0];
                ty[*nn] = ends[e][1];
                tz[*nn] = ends[e][2];
                idx[e] = (*nn)++;
            }
        }
        if (idx[0] >= 0 && idx[1] >= 0) {
            sa[*ns] = idx[0];
            sb[*ns] = idx[1];
            sd[*ns] = false;
            (*ns)++;
        }
    }
}

// Constellation containing (well, nearest to) an object — measured to the
// constellation FIGURES, not label centers, so border objects resolve right
// (M1 belongs to Taurus's horn, not Orion's label).




static void altaz_vec_j2000(double jd, const Config *cfg, double az, double alt,
                            float out[3]) {
    astro_horiz_to_j2000(jd, cfg->longitude, cfg->latitude, az, alt, out);
}

// Journal finder map: the object plotted against its constellation figure.
static void draw_finder_map(const Catalog *cat, const Dso *d, int ci, Rectangle box) {
    DrawRectangleRec(box, (Color){ 8, 10, 15, 255 });
    DrawRectangleLinesEx(box, 1, (Color){ 60, 66, 80, 255 });
    if (ci < 0) return;
    const char *code = cat->cons[ci].con;
    // center: constellation figure centroid pulled toward the object
    double C[3] = { d->v[0], d->v[1], d->v[2] };
    int ns = 0;
    for (int i = 0; i < cat->nsegs; i++) {
        if (strcmp(cat->segs[i].con, code)) continue;
        C[0] += cat->segs[i].v1[0] + cat->segs[i].v2[0];
        C[1] += cat->segs[i].v1[1] + cat->segs[i].v2[1];
        C[2] += cat->segs[i].v1[2] + cat->segs[i].v2[2];
        ns += 2;
    }
    double cl = sqrt(C[0] * C[0] + C[1] * C[1] + C[2] * C[2]);
    if (cl < 1e-9) return;
    C[0] /= cl; C[1] /= cl; C[2] /= cl;
    // north-up basis
    double era[3] = { -C[1], C[0], 0 };
    double el = sqrt(era[0] * era[0] + era[1] * era[1]);
    if (el < 1e-6) { era[0] = 1; era[1] = 0; el = 1; }
    era[0] /= el; era[1] /= el; era[2] = 0;
    double edec[3] = { C[1] * era[2] - C[2] * era[1],
                       C[2] * era[0] - C[0] * era[2],
                       C[0] * era[1] - C[1] * era[0] };
    // fit figure + object
    double maxX = 0.03;
    for (int i = -1; i < cat->nsegs; i++) {
        const float *pv;
        if (i < 0) pv = d->v;
        else if (!strcmp(cat->segs[i].con, code)) pv = cat->segs[i].v1;
        else continue;
        double cosc = pv[0] * C[0] + pv[1] * C[1] + pv[2] * C[2];
        double t = sqrt(fmax(0, 1 - cosc * cosc)) / fmax(0.2, 1 + cosc);
        if (t > maxX) maxX = t;
    }
    double cx = box.x + box.width / 2, cy = box.y + box.height / 2;
    double sc_ = (box.width < box.height ? box.width : box.height) / 2.0 / maxX * 0.82;
    #define FM_PROJ(pv, out) do { \
        double cosc = (pv)[0] * C[0] + (pv)[1] * C[1] + (pv)[2] * C[2]; \
        double kk = 1.0 / (1 + cosc); \
        double X = kk * ((pv)[0] * era[0] + (pv)[1] * era[1] + (pv)[2] * era[2]); \
        double Y = kk * ((pv)[0] * edec[0] + (pv)[1] * edec[1] + (pv)[2] * edec[2]); \
        (out).x = (float)(cx - X * sc_); \
        (out).y = (float)(cy - Y * sc_); \
    } while (0)
    // background stars
    for (int i = 0; i < cat->nstars; i++) {
        const Star *st = &cat->stars[i];
        if (st->mag > 6.0f) break;
        double cosc = st->v[0] * C[0] + st->v[1] * C[1] + st->v[2] * C[2];
        if (cosc < 0.6) continue;
        Vector2 sp;
        FM_PROJ(st->v, sp);
        if (sp.x < box.x + 3 || sp.y < box.y + 3 ||
            sp.x > box.x + box.width - 3 || sp.y > box.y + box.height - 3)
            continue;
        float r = (6.4f - st->mag) * 0.42f;
        if (r < 0.6f) r = 0.6f;
        DrawCircleV(sp, r, (Color){ 205, 210, 222, 235 });
    }
    // the figure
    for (int i = 0; i < cat->nsegs; i++) {
        if (strcmp(cat->segs[i].con, code)) continue;
        Vector2 a, b;
        FM_PROJ(cat->segs[i].v1, a);
        FM_PROJ(cat->segs[i].v2, b);
        bool ain = a.x > box.x && a.x < box.x + box.width && a.y > box.y &&
                   a.y < box.y + box.height;
        bool bin = b.x > box.x && b.x < box.x + box.width && b.y > box.y &&
                   b.y < box.y + box.height;
        if (ain || bin)
            DrawLineV(a, b, (Color){ 70, 95, 135, 220 });
    }
    // the object
    Vector2 op;
    FM_PROJ(d->v, op);
    if (op.x > box.x && op.x < box.x + box.width && op.y > box.y &&
        op.y < box.y + box.height) {
        DrawCircleLines((int)op.x, (int)op.y, 6, (Color){ 220, 90, 70, 255 });
        DrawLine((int)op.x - 10, (int)op.y, (int)op.x - 4, (int)op.y, (Color){ 220, 90, 70, 255 });
        DrawLine((int)op.x + 4, (int)op.y, (int)op.x + 10, (int)op.y, (Color){ 220, 90, 70, 255 });
        DrawText(d->id, (int)op.x + 9, (int)op.y - 12, 10, (Color){ 220, 120, 100, 255 });
    }
    DrawText(cat->cons[ci].name, (int)box.x + 8, (int)box.y + 6, 10,
             (Color){ 120, 140, 170, 255 });
    DrawText("N up", (int)(box.x + box.width) - 34, (int)box.y + 6, 10,
             (Color){ 90, 100, 120, 200 });
    #undef FM_PROJ
}

// A completed program's certificate: a small framed plaque (SPEC 13.8).
static void draw_cert_plaque(Rectangle r, const char *prog, const char *site,
                             const char *date) {
    DrawRectangleRec(r, (Color){ 24, 21, 15, 255 });
    DrawRectangleLinesEx(r, 3, (Color){ 124, 98, 52, 255 });
    DrawRectangleLinesEx((Rectangle){ r.x + 7, r.y + 7, r.width - 14,
                                      r.height - 14 }, 1,
                         (Color){ 92, 74, 44, 255 });
    int cx = (int)(r.x + r.width / 2);
    const char *hdr = "FIRST LIGHT  -  OBSERVING PROGRAM";
    DrawText(hdr, cx - MeasureText(hdr, 10) / 2, (int)r.y + 16, 10,
             (Color){ 168, 140, 86, 255 });
    DrawText(prog, cx - MeasureText(prog, 16) / 2, (int)r.y + 34, 16,
             (Color){ 236, 228, 208, 255 });
    char who[48];
    snprintf(who, sizeof who, "the observer at %s",
             site[0] ? site : "the home site");
    DrawText(who, cx - MeasureText(who, 10) / 2, (int)r.y + 60, 10,
             (Color){ 170, 162, 140, 255 });
    DrawText(date, cx - MeasureText(date, 10) / 2, (int)r.y + 78, 10,
             (Color){ 200, 170, 100, 255 });
}

// Journal "Programs" tab: the observing programs (progress derived live
// from the ledger), earned certificates, and the achievement list. All
// chains run from night one — collections don't wait for a finish line.
static void journal_programs_tab(const Programs *pg, const Save *sv) {
    Color grey = { 150, 158, 175, 255 }, gold = { 235, 210, 140, 255 };
    Color green = { 110, 170, 110, 255 };
    int y = 100;
    for (int i = 0; i < PROGS_N; i++) {
        const ProgramDef *pd = &PROGS_DEFS[i];
        bool done = pg->done[i];
        DrawText(pd->name, 24, y, 14, done ? gold : RAYWHITE);
        DrawText(TextFormat("%d / %d", pg->count[i], pd->target),
                 280, y + 2, 12, grey);
        if (done)
            DrawText(TextFormat("CERTIFICATE  %s", pg->done_date[i]),
                     366, y + 2, 12, gold);
        else
            DrawText(TextFormat("+%ld RP", pd->reward), 366, y + 2, 12, grey);
        DrawRectangle(24, y + 20, 330, 7, (Color){ 40, 44, 52, 255 });
        int fill = (int)(330.0f * (pg->count[i] > pd->target
                                       ? pd->target : pg->count[i]) / pd->target);
        DrawRectangle(24, y + 20, fill, 7, done ? gold : green);
        y += 40; // 13 programs + achievements must clear 800px
    }

    y += 12;
    DrawText("ACHIEVEMENTS", 24, y, 12, grey);
    DrawText(TextFormat("(%d RP each)", PROGS_ACH_RP),
             24 + MeasureText("ACHIEVEMENTS", 12) + 10, y + 2, 10, grey);
    y += 20;
    for (int i = 0; i < PROGS_NACH; i++) {
        int col = i / 5, row = i % 5;
        int ax = 24 + col * 330, ay = y + row * 17;
        bool got = pg->ach[i];
        DrawText(got ? "*" : "-", ax, ay, 10, got ? gold : (Color){ 80, 86, 100, 255 });
        DrawText(TextFormat("%s - %s", PROGS_ACH[i].name, PROGS_ACH[i].desc),
                 ax + 14, ay, 10,
                 got ? (Color){ 220, 210, 180, 255 } : (Color){ 100, 106, 120, 255 });
    }

    // certificate wall
    int nc = 0;
    for (int i = 0; i < PROGS_N; i++) {
        if (!pg->done[i]) continue;
        int col = nc % 2, row = nc / 2;
        draw_cert_plaque((Rectangle){ (float)(692 + col * 276),
                                      (float)(96 + row * 118), 264, 104 },
                         PROGS_DEFS[i].name, sv->site,
                         pg->done_date[i][0] ? pg->done_date[i] : "-");
        nc++;
    }
    if (!nc)
        DrawText("no certificates yet - finish a program and it hangs here",
                 700, 110, 12, (Color){ 100, 106, 120, 255 });
    DrawText(TextFormat("%d night%s in the logbook", pg->nights,
                        pg->nights == 1 ? "" : "s"),
             700, (int)GetScreenHeight() - 40, 10, grey);
}

static int best_scope(unsigned owned);
static int lowest_power_ep(unsigned owned);

static MountMode next_mount_mode(MountMode m, int level) {
    return m == MOUNT_ALTAZ ? MOUNT_EQ
         : (m == MOUNT_EQ && level >= 2) ? MOUNT_EQ_TRACK : MOUNT_ALTAZ;
}

// Naked-eye limit at which each constellation becomes traceable: the
// magnitude of its 60th-percentile figure star (you need to see most of the
// figure, not just its lucida). Computed once from the star catalog.
static void compute_con_need(const Catalog *cat, float *need) {
    for (int ci = 0; ci < cat->ncons && ci < 128; ci++) {
        float mags[96];
        int n = 0;
        for (int si = 0; si < cat->nsegs && n < 94; si++) {
            if (cat->segs[si].con_idx != ci) continue;
            const float *ends[2] = { cat->segs[si].v1, cat->segs[si].v2 };
            for (int e = 0; e < 2; e++) {
                float best = 5.6f; // unmatched endpoints assumed faint
                float bd = 0.99996f; // ~0.5 deg
                for (int st = 0; st < cat->nstars; st++) {
                    if (cat->stars[st].mag > 6.8f) break;
                    float dot = ends[e][0] * cat->stars[st].v[0]
                              + ends[e][1] * cat->stars[st].v[1]
                              + ends[e][2] * cat->stars[st].v[2];
                    if (dot > bd) { bd = dot; best = cat->stars[st].mag; }
                }
                mags[n++] = best;
            }
        }
        if (n == 0) { need[ci] = 4.0f; continue; }
        // insertion sort (tiny arrays)
        for (int i = 1; i < n; i++)
            for (int j2 = i; j2 > 0 && mags[j2] < mags[j2 - 1]; j2--) {
                float t = mags[j2]; mags[j2] = mags[j2 - 1]; mags[j2 - 1] = t;
            }
        float v = mags[(int)(n * 0.6f)];
        need[ci] = v < 3.0f ? 3.0f : (v > 6.2f ? 6.2f : v);
    }
}

// Bring a loaded/created save to life: site, logbook, knowledge, gear, mount.
static void activate_save(Config *cfg, const Catalog *cat, Save *sv, Journal *jr,
                          bool *con_learned, int *scope_i, int *ep_i,
                          Loadout *gear, Mount *mnt, EyepieceState *eps,
                          const char *obs_path) {
    sv->owned_scopes |= SCOPE_MASK_EYE; // you always own your eyes
    if (sv->lat != 0 || sv->lon != 0) {
        cfg->latitude = sv->lat;
        cfg->longitude = sv->lon;
        if (sv->bortle > 0) cfg->home_bortle = sv->bortle;
    }
    journal_init(jr, obs_path);
    jr->dwell_need_s = cfg->log_dwell_seconds;
    jr->best_view_frac = cfg->best_view_frac;
    jr->special_mult = (float)cfg->special_mult;
    jr->rp_glimpse_vis = (float)cfg->rp_glimpse_vis;
    jr->rp_seen_vis = (float)cfg->rp_seen_vis;
    jr->rp_glimpse_frac = (float)cfg->rp_glimpse_frac;
    jr->rp_seen_frac = (float)cfg->rp_seen_frac;
    jr->rp_multiplier = cfg->rp_multiplier;
    for (int i = 0; i < 128; i++)
        con_learned[i] = i < cat->ncons && save_is_learned(sv, cat->cons[i].con);
    *scope_i = best_scope(sv->owned_scopes);
    *ep_i = lowest_power_ep(sv->owned_eps);
    gear->scope = &OPTICS_SCOPES[*scope_i];
    gear->ep = &OPTICS_EYEPIECES[*ep_i];
    gear->filter = FILT_NONE;
    mount_init(mnt);
    mnt->drift_mult = cfg->drift_multiplier;
    mount_set_mode(mnt, sv->mount_level >= 2 ? MOUNT_EQ_TRACK
                       : sv->mount_level == 1 ? MOUNT_EQ : MOUNT_ALTAZ);
    eyepiece_init(eps);
    events_init(sv->world_seed);
}

// First Steps: a derived onboarding checklist — no save data needed, every
// step is inferred from what the player has actually done. Night one gets a
// routed first wow (SPEC 14.B4): if the Moon or a bright planet is up during
// dark hours, the checklist points straight at it; otherwise the plain flow.
// *total is the step count shown (8 while the wow step is live, else 7).
static int first_steps(const Catalog *cat, const Save *sv, const Journal *jr,
                       long night, const Config *cfg, const char **label,
                       int *total) {
    static const char *STEPS[7] = {
        "Click a ? on the chart and trace your first constellation",
        "Center something in your view and log it (dwell ring -> Log)",
        "Trace constellations to afford the 7x50 binoculars (400 RP)",
        "Log three different objects",
        "Sweep the Moon and log a mare",
        "Save up for your first telescope (1500 RP)",
        "Split a double star (try Albireo or Mizar at high power)",
    };
    // tonight's guaranteed spectacle, if any (cached per night)
    static long sp_night = -1;
    static char sp_label[80];
    static bool sp_have = false;
    if (night != sp_night) {
        sp_night = night;
        sp_have = false;
        sp_label[0] = 0;
        double noon = night + 0.17;
        // Sample from CIVIL twilight: the Moon and Venus are easy naked-eye
        // targets while the sky is still bright, and an evening Venus is
        // often gone by full dark (the demo week's Venus sits at 18 deg at
        // civil dusk and was never routed when sampling started at -9).
        double dark0 = sun_cross(noon, noon + 0.6, -6.0, cfg);
        double best_alt = 0;
        for (int s = 0; s < 3 && !sp_have; s++) { // early-evening samples
            double t = dark0 + s * 1.5 / 24.0;
            const SolarBody *sb = solarsys_get(t);
            double alt, az;
            astro_altaz_from_j2000(t, cfg->longitude, cfg->latitude,
                                   sb[0].ra, sb[0].dec, &alt, &az);
            if (alt > 15 && sb[0].illum > 0.04) { // the Moon, with a terminator
                sp_have = true;
                snprintf(sp_label, sizeof sp_label,
                         "Point at the Moon - find the terminator, "
                         "where the shadows are longest");
            }
        }
        if (!sp_have) { // Venus / Jupiter / Saturn above 20 deg: take the highest
            static const int WOWP[3] = { 2, 4, 5 };
            for (int s = 0; s < 3; s++) {
                double t = dark0 + s * 1.5 / 24.0;
                const SolarBody *sb = solarsys_get(t);
                for (int k = 0; k < 3; k++) {
                    double alt, az;
                    astro_altaz_from_j2000(t, cfg->longitude, cfg->latitude,
                                           sb[WOWP[k]].ra, sb[WOWP[k]].dec,
                                           &alt, &az);
                    // Venus (mag -4) is findable low in a bright sky; the
                    // gas giants need more altitude and darkness to impress.
                    double bar = k == 0 ? 10 : 20;
                    if (alt > bar && alt > best_alt) {
                        best_alt = alt;
                        sp_have = true;
                        snprintf(sp_label, sizeof sp_label,
                                 "Point at %s - it's up right now", sb[WOWP[k]].name);
                    }
                }
            }
        }
    }
    bool wow_step = sp_have && jr->nlogged == 0;
    if (total) *total = wow_step ? 8 : 7;

    static int memo_step = -2;
    static int memo_nlogged = -1;
    static unsigned memo_scopes;
    static char memo_learned0 = -1;
    static long memo_night = -1;
    if (jr->nlogged == memo_nlogged && sv->owned_scopes == memo_scopes &&
        sv->learned[0] == memo_learned0 && night == memo_night &&
        memo_step != -2) {
        if (wow_step) { *label = sp_label; return 0; }
        if (memo_step >= 0) *label = STEPS[memo_step];
        return memo_step;
    }
    memo_nlogged = jr->nlogged;
    memo_scopes = sv->owned_scopes;
    memo_learned0 = sv->learned[0];
    memo_night = night;

    bool done[7];
    done[0] = sv->learned[0] != 0;
    done[1] = jr->nlogged > 0;
    done[2] = (sv->owned_scopes & (SCOPE_MASK_BINOS | SCOPE_MASK_TELESCOPES)) != 0;
    done[3] = jr->nlogged >= 3;
    done[4] = false;
    int nlun;
    const LunarFeature *lf = solarsys_features(&nlun);
    const Dso *lund = solarsys_feature_dsos();
    for (int i = 0; i < nlun && !done[4]; i++)
        if (lf[i].type == LF_MARE && journal_ever_logged(jr, lund[i].id))
            done[4] = true;
    done[5] = (sv->owned_scopes & SCOPE_MASK_TELESCOPES) != 0;
    done[6] = false;
    for (int i = 0; i < cat->ndbls && !done[6]; i++)
        if (journal_ever_logged(jr, cat->dbl_dsos[i].id)) done[6] = true;
    memo_step = -1;
    for (int i = 0; i < 7; i++)
        if (!done[i]) {
            memo_step = i;
            break;
        }
    if (wow_step) { *label = sp_label; return 0; }
    if (memo_step >= 0) *label = STEPS[memo_step];
    return memo_step;
}

// Polaris (HYG): the alignment mini-game's guide star.
#define POLARIS_RA 37.95
#define POLARIS_OFF 0.74   // degrees from the true pole

static int best_scope(unsigned owned) {
    int best = 0;
    float ap = 0;
    for (int i = 0; i < OPTICS_NSCOPES; i++)
        if ((owned >> i) & 1u && !OPTICS_SCOPES[i].club && OPTICS_SCOPES[i].aperture_mm > ap) {
            ap = OPTICS_SCOPES[i].aperture_mm;
            best = i;
        }
    return best;
}

static int lowest_power_ep(unsigned owned) {
    int best = 1;
    float fl = 0;
    for (int i = 0; i < OPTICS_NEYEPIECES; i++)
        if ((owned >> i) & 1u && OPTICS_EYEPIECES[i].focal_mm > fl) {
            fl = OPTICS_EYEPIECES[i].focal_mm;
            best = i;
        }
    return best;
}

int game_run(Config *cfg, Catalog *cat) {
    Save sv;
    double now = cfg->start_jd > 0 ? cfg->start_jd
                                   : astro_jd_from_unix((double)time(NULL));
#ifdef STARGAZER_DEMO
    now = demo_first_night() + 0.5; // every demo save begins on the first night
#endif
    // three save slots; a legacy single save becomes slot 1
    if (FileExists("save.txt") && !FileExists("save1.txt")) {
        rename("save.txt", "save1.txt");
        rename("observations.csv", "observations1.csv");
    }
    int slot = 1;
    char save_path[16], obs_path[24];
    snprintf(save_path, sizeof save_path, "save%d.txt", slot);
    snprintf(obs_path, sizeof obs_path, "observations%d.csv", slot);
    bool have_save = save_load(&sv, save_path);
    if (!have_save) save_defaults(&sv, now);
#ifdef STARGAZER_DEMO
    if (sv.today < demo_first_night()) sv.today = demo_first_night();
#endif

    // pristine site defaults from settings.cfg — per-save overrides must
    // never leak back into the global file via config_save
    double def_lat = cfg->latitude, def_lon = cfg->longitude;
    int def_bortle = cfg->home_bortle;

    Journal journal;
    Mount mnt;
    int scope_i, ep_i;
    Loadout gear;
    bool con_learned[128];
    EyepieceState eps;
    activate_save(cfg, cat, &sv, &journal, con_learned, &scope_i, &ep_i,
                  &gear, &mnt, &eps, obs_path);
    float con_need[128];
    compute_con_need(cat, con_need);

    // observing programs + achievements (all derived from the ledger)
    Programs progs;
    progs_reset(&progs);
    Screen cer_from = SCR_CALENDAR;   // Messier 110 ceremony state
    float cer_t = 0;
    long cer_nights = 0;
    double cer_jd = 0;

    // Messier Marathon (SPEC 14 C1): one-night score attack, outside the save
    // slots. While mar.active the session runs on an ephemeral Journal and
    // nothing is written to disk; leaving marathon mode reloads the real save.
    Marathon mar;
    marathon_reset(&mar);
    bool mar_confirm = false; // abandon-confirm dialog in the session

    ChartView chart;
    chart_init(&chart);

    Screen screen = SCR_MENU;
    Screen journal_from = SCR_CALENDAR; // who opened the journal (14 C5)
    Screen trace_from = SCR_SESSION;    // who opened the trace mini-game (14 C5)
    // new-game form state
    char ng_site[28], ng_lat[12], ng_lon[12];
    int ng_bortle = 4, ng_focus = -1;
    bool ng_confirm = false;
    snprintf(ng_site, sizeof ng_site, "GHRO");
    snprintf(ng_lat, sizeof ng_lat, "34.696");
    snprintf(ng_lon, sizeof ng_lon, "-80.537");
    ChartView menu_sky;
    chart_init(&menu_sky);
    menu_sky.center_alt = 52;
    menu_sky.scale = 980;
    menu_sky.hide_hud = true;
    menu_sky.show_dsos = false;
    menu_sky.show_labels = false;
    int sel = 0, shop_sel = 0, journal_sel = 0, shop_tab = 0, jtab = 0;
    bool skip_confirm = false;
    bool in_eyepiece = false;
    bool paused = false;              // SPACE freezes session time (14.A5)
    bool help_open = getenv("STARGAZER_HELP") != NULL; // H: the controls card
    float endnight_arm = 0;           // end-night confirm countdown (14.C5)
    // first-wow beat (14.B4): settle timer + the one understated line
    float wow_t = 0;
    char wow_line[64] = { 0 };
    // spotting teach-beat (14 A1): Steffes explains averted vision once,
    // the first time a detail is actually live in the eyepiece
    float teach_t = 0;
    // FIRST LIGHT banner (14.B4): a scope's first-ever log
    float flight_t = 0;
    char flight_scope[64] = { 0 };
    double jd = 0, night_end = 0;
    Weather wx = { 0 };
    double chart_speed = cfg->time_scale_chart;
    int observe_mode = 0;      // 0 home, 1 dark site
    int arrive_opt = 0;        // 13.2: 0 sunset, 1 22:00, 2 01:00, 3 04:00
    float session_bortle = (float)cfg->home_bortle;
    unsigned session_scopes = sv.owned_scopes;
    // meteor shower streaks
    float met_az[6], met_alt[6];
    double met_born[6] = { -10, -10, -10, -10, -10, -10 };
    int met_slot = 0, met_seen = 0;
    // polar alignment mini-game state
    double al_x = 0, al_y = 0;
    // GoTo state
    bool goto_open = false, goto_synced = false;
    char gbuf[20] = { 0 };
    int glen = 0;
    // transient message
    char toast[96] = { 0 };
    float toast_t = 0;
    // per-night countdowns (13.3) + dawn summary card (13.7)
    long sess_night = -1;
    int sess_slot = -1;
    double sess_dark0 = 0, sess_dark1 = 0, sess_moonrise = 0;
    long sess_csv0 = 0;
    int sess_nlog0 = 0, sess_learn0 = 0;
    struct { char id[16]; long rp; bool first; } sum_rows[24];
    int sum_nrows = 0, sum_traced = 0;
    long sum_rp = 0, sum_best_rp = 0;
    char sum_best[16] = { 0 };
    double sum_dark_used = 0, sum_dark_avail = 0;
    // dawn-summary glow-up (14.C4): best-catch context + the tomorrow hook
    char sum_best_desc[48] = { 0 };   // type / common name of the best catch
    char sum_best_cond[96] = { 0 };   // conditions one-liner
    int sum_notes = 0;                // logs with detail notes (quality > 1)
    char tom_special[64] = { 0 }, tom_moon[64] = { 0 };
    char tom_event[80] = { 0 }, tom_sugg[80] = { 0 };
    // incident deck (SPEC 14 B6) + Jupiter events (14 C2), per session
    Incident inc = { INC_NONE, false, 0, 0, 0, 1.0f };
    IncidentNow inow = { 0, 1.0f, false, false };
    bool inc_toasted = false, sat_shown = false;
    float sat_t = 0;                  // satellite streak, real seconds left
    char sum_incident[64] = { 0 };    // dawn-summary note when one fired
    char jev_what[40] = { 0 };        // "GRS transits" etc., "" = none
    double jev_t0 = 0, jev_t1 = 0;    // tonight's Jupiter-event bonus window
    bool jev_paid = false;
    // constellation trace mini-game state
    int trace_con = -1;
    float tn_x[48], tn_y[48];          // node screen coords
    float tn_mag[48];
    int tn_n = 0;
    int ts_a[64], ts_b[64];            // segment node indices
    bool ts_done[64];
    int ts_n = 0;
    int trace_sel = -1;
    float trace_flash = 0, trace_done_t = 0;

    const char *shot = getenv("STARGAZER_SHOT");
    int shot_frame = getenv("STARGAZER_SHOT_FRAME")
                         ? atoi(getenv("STARGAZER_SHOT_FRAME")) : 30;
    const char *env_log = getenv("STARGAZER_LOG"); // test hook: force-log an id
    bool autosession = getenv("STARGAZER_AUTOSESSION") != NULL;
    bool autoend = getenv("STARGAZER_AUTOEND") != NULL; // session -> summary
    const char *env_journal = getenv("STARGAZER_JOURNAL");
    if (env_journal) {
        screen = SCR_JOURNAL;
        if (!strcmp(env_journal, "programs")) jtab = 6;
        else if (!strcmp(env_journal, "stats")) jtab = 7;
        else if (!strcmp(env_journal, "session")) journal_from = SCR_SESSION;
        else if (!strcmp(env_journal, "caldwell")) jtab = 2;
        else if (!strcmp(env_journal, "ngc")) jtab = 1;
        else if (env_journal[0] == 'M') // shot rig: select a Messier id
            for (int i = 0; i < cat->nmessier; i++)
                if (!strcmp(cat->dsos[i].id, env_journal)) {
                    journal_sel = i;
                    break;
                }
    }
    const char *env_goto = getenv("STARGAZER_GOTO"); // shot hook: open + slew
    if (getenv("STARGAZER_SHOP")) screen = SCR_SHOP; // shot hook
    if (autosession) screen = SCR_CALENDAR;
    if (getenv("STARGAZER_CALENDAR")) screen = SCR_CALENDAR; // stay for shots
    if (getenv("STARGAZER_MENU_SHOT")) screen = SCR_MENU;
    if (getenv("STARGAZER_JUSTOBS")) { // smoke hook: straight into C7
        Config jo = *cfg;
        jo.latitude = def_lat;
        jo.longitude = def_lon;
        jo.home_bortle = def_bortle;
        jo.start_jd = 0;
        sandbox_run_mode(&jo, cat, true);
        if (shot) return 0; // the sandbox took the screenshot; don't redo it
    }
    if (getenv("STARGAZER_NEWGAME")) screen = SCR_NEWGAME; // shot rig
    if (getenv("STARGAZER_CEREMONY")) { // shot rig: the M110 beat
        cer_t = 0;
        cer_nights = 87;
        cer_jd = now;
        cer_from = SCR_CALENDAR;
        screen = SCR_CEREMONY;
    }
    // marathon hooks: =1 opens the briefing; _RUN autostarts night 0, classic
    // rig; _SKIP_MIN jumps N sim-minutes past dusk (HUD shots)
    if (getenv("STARGAZER_MARATHON")) screen = SCR_MAR_BRIEF;
    bool mar_autorun = getenv("STARGAZER_MARATHON_RUN") != NULL;
    if (mar_autorun) screen = SCR_MAR_BRIEF;
    const char *env_trace = getenv("STARGAZER_TRACE");
    if (env_trace) {
        for (int ci = 0; ci < cat->ncons; ci++)
            if (!strcmp(cat->cons[ci].con, env_trace)) {
                trace_con = ci;
                trace_build(cat, ci, tn_x, tn_y, tn_mag, &tn_n,
                            ts_a, ts_b, ts_done, &ts_n);
                jd = now;
                screen = SCR_TRACE;
                break;
            }
    }
    int frame = 0;

    while (!WindowShouldClose()) {
        frame++;
        if (shot && frame == shot_frame) {
            TakeScreenshot(shot);
            break;
        }
        if (env_log && frame == 2) { // after the first (quiet) programs poll
            journal_award(&journal, now, env_log, 10, "test-hook");
            env_log = NULL;
        }
        // test hook: mid-session awards (comma list) so the dawn summary
        // diff has rows to show in screenshot rigs
        static const char *env_logn;
        if (frame == 1) env_logn = getenv("STARGAZER_LOG_NIGHT");
        if (env_logn && frame == 5 && screen == SCR_SESSION) {
            char tmpl[128];
            snprintf(tmpl, sizeof tmpl, "%s", env_logn);
            long hrp = 150;
            for (char *tk = strtok(tmpl, ","); tk; tk = strtok(NULL, ","))
                journal_award(&journal, jd, tk, (hrp = hrp > 40 ? hrp - 35 : 25),
                              "60mm f/12 achromat");
            env_logn = NULL;
        }
        audio_update(screen == SCR_SESSION, screen == SCR_SESSION && mnt.slewing);
        // generated music: a drone under the menu, the piece for the 110th
        audio_music(screen == SCR_MENU ? AUDIO_MUS_MENU
                    : screen == SCR_CEREMONY ? AUDIO_MUS_CEREMONY
                                             : AUDIO_MUS_NONE);
        long rp_avail = journal.rp - sv.rp_spent;

        if (IsKeyPressed(KEY_F11)) { // fullscreen anywhere, persisted (14 C5)
            apply_fullscreen(cfg, !IsWindowFullscreen());
            Config tosave = *cfg; // never persist the save's site override
            tosave.latitude = def_lat;
            tosave.longitude = def_lon;
            tosave.home_bortle = def_bortle;
            config_save(&tosave, "settings.cfg");
        }

        // observing programs & achievements: derived from the ledger, so a
        // cheap poll pays out the one-time awards the moment it crosses a
        // threshold (log, trace, shower, ISS — every path lands here)
        // (not during a marathon: that journal is ephemeral and off-economy)
        if (!mar.active) {
            int pf = progs_poll(&progs, &journal, cat, &sv, jd > 0 ? jd : now,
                                cfg->longitude, toast, sizeof toast);
            if (pf) {
                toast_t = 6;
                audio_sting_certificate();
                rp_avail = journal.rp - sv.rp_spent;
            }
            if (pf & 2) { // the 110th Messier: the game's ending beat
                cer_from = screen;
                cer_t = 0;
                cer_nights = progs.nights;
                cer_jd = jd > 0 ? jd : now;
                screen = SCR_CEREMONY;
            }
        }

        if (screen == SCR_MENU) {
            // tonight's sky at ~23:00 local; the wobble is bounded so the
            // backdrop can never drift into daylight no matter how long the
            // app has been running
            double mjd = sv.today + 0.17 + 11.0 / 24.0
                       + sin(GetTime() * 0.01) * 0.007;
            BeginDrawing();
            chart_draw(&menu_sky, cat, cfg, mjd, NULL, NULL, NULL, NULL, 2);
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                          (Color){ 6, 8, 14, 170 });
            ui_frame_start();
            int mx = GetScreenWidth() / 2;
            int H2 = GetScreenHeight();
            // ground silhouette with a little dob pointed at a bright star
            {
                int gy = H2 - 64;
                DrawRectangle(0, gy, GetScreenWidth(), 64, (Color){ 10, 13, 10, 255 });
                for (int x = 0; x < GetScreenWidth(); x += 4) {
                    int hh3 = (int)(10 + 7 * sinf(x * 0.012f) + 4 * sinf(x * 0.043f));
                    DrawRectangle(x, gy - hh3, 4, hh3 + 2, (Color){ 10, 13, 10, 255 });
                }
                float sx = mx + 330, sy2 = (float)gy - 6;
                // dobsonian: rocker box + tube aimed up-left at the star
                Color sil = { 15, 19, 15, 255 };
                DrawRectangle((int)sx - 20, (int)sy2 - 22, 40, 22, sil);
                DrawCircleV((Vector2){ sx, sy2 - 24 }, 11, sil);
                Vector2 base = { sx + 18, sy2 - 12 };
                Vector2 aim = { sx - 62, sy2 - 100 };
                DrawLineEx(base, aim, 13, sil);
                // moonlit rim on the tube's upper edge
                DrawLineEx((Vector2){ base.x - 4, base.y - 7 },
                           (Vector2){ aim.x - 4, aim.y - 7 }, 1.5f,
                           (Color){ 95, 110, 135, 110 });
                // the star it's pointed at, on the tube's axis
                Vector2 st = { aim.x + (aim.x - base.x) * 0.9f,
                               aim.y + (aim.y - base.y) * 0.9f };
                float tw2 = 0.85f + 0.15f * sinf((float)GetTime() * 2.1f);
                DrawLineEx((Vector2){ st.x - 15 * tw2, st.y }, (Vector2){ st.x + 15 * tw2, st.y },
                           1.5f, (Color){ 255, 252, 240, 210 });
                DrawLineEx((Vector2){ st.x, st.y - 15 * tw2 }, (Vector2){ st.x, st.y + 15 * tw2 },
                           1.5f, (Color){ 255, 252, 240, 210 });
                DrawCircleV(st, 3.2f, (Color){ 255, 253, 245, 255 });
                DrawCircleV(st, 7.5f, (Color){ 255, 250, 230, 60 });
            }
            // title with a soft glow
            {
                int tx4 = mx - MeasureText(GAME_TITLE, 44) / 2, ty4 = 128;
                for (int dx2 = -2; dx2 <= 2; dx2++)
                    for (int dy2 = -2; dy2 <= 2; dy2++)
                        if (dx2 || dy2)
                            DrawText(GAME_TITLE, tx4 + dx2, ty4 + dy2, 44,
                                     (Color){ 120, 150, 210, 14 });
                DrawText(GAME_TITLE, tx4, ty4, 44, RAYWHITE);
                int rw2 = MeasureText(GAME_TITLE, 44);
                DrawLineEx((Vector2){ (float)tx4, 182 }, (Vector2){ (float)(tx4 + rw2), 182 },
                           1, (Color){ 120, 140, 180, 160 });
            }
            const char *tag = "learn the night sky, one eyepiece at a time";
            DrawText(tag, mx - MeasureText(tag, 14) / 2, 192, 14,
                     (Color){ 160, 170, 190, 255 });
            float bw = 380, bx2 = mx - bw / 2, by3 = 250;
            static Save peeks[3];
            static bool peek_occ[3];
            static int peek_certs[3];
            static double peeked_at = -10;
            if (GetTime() - peeked_at > 1.0) { // don't hit the disk per frame
                for (int sl = 0; sl < 3; sl++) {
                    char sp2[24];
                    snprintf(sp2, sizeof sp2, "save%d.txt", sl + 1);
                    peek_occ[sl] = save_load(&peeks[sl], sp2);
                    snprintf(sp2, sizeof sp2, "observations%d.csv", sl + 1);
                    peek_certs[sl] = peek_occ[sl] ? progs_cert_count(sp2) : 0;
                }
                peeked_at = GetTime();
            }
            for (int sl = 1; sl <= 3; sl++) {
                Save peek = peeks[sl - 1];
                bool occ = peek_occ[sl - 1];
                if (occ) {
                    int yy, mm, dd, hh2, mi2, ss2;
                    astro_jd_to_civil(peek.today + 0.5, &yy, &mm, &dd, &hh2, &mi2, &ss2);
                    if (ui_button((Rectangle){ bx2, by3, bw - 74, 44 },
                                  TextFormat("%d: %s  %04d-%02d-%02d", sl,
                                             peek.site[0] ? peek.site : "observer",
                                             yy, mm, dd))) {
                        slot = sl;
                        snprintf(save_path, sizeof save_path, "save%d.txt", sl);
                        snprintf(obs_path, sizeof obs_path, "observations%d.csv", sl);
                        save_load(&sv, save_path);
#ifdef STARGAZER_DEMO
                        if (sv.today < demo_first_night())
                            sv.today = demo_first_night();
#endif
                        activate_save(cfg, cat, &sv, &journal, con_learned,
                                      &scope_i, &ep_i, &gear, &mnt, &eps, obs_path);
                        progs_reset(&progs);
                        sel = 0;
                        screen = SCR_CALENDAR;
                    }
                    if (ui_button((Rectangle){ bx2 + bw - 66, by3, 66, 44 }, "Reset")) {
                        slot = sl;
                        ng_confirm = false;
                        screen = SCR_NEWGAME;
                    }
                    if (peek_certs[sl - 1] > 0) // the certificate shelf
                        DrawText(TextFormat("Certificates: %d", peek_certs[sl - 1]),
                                 (int)(bx2 + bw) + 12, (int)by3 + 17, 10,
                                 (Color){ 200, 170, 100, 220 });
                } else {
                    if (ui_button((Rectangle){ bx2, by3, bw, 44 },
                                  TextFormat("%d: empty - begin a new observer", sl))) {
                        slot = sl;
                        ng_confirm = false;
                        screen = SCR_NEWGAME;
                    }
                }
                by3 += 54;
            }
            by3 += 8;
#ifndef STARGAZER_DEMO
            // Messier Marathon (SPEC 14 C1): one night, no save touched.
            // Hidden in the demo — the marathon would be the whole game.
            if (ui_button((Rectangle){ bx2, by3, bw, 40 },
                          "MESSIER MARATHON - one night, all 110")) {
                marathon_reset(&mar);
                screen = SCR_MAR_BRIEF;
            }
            by3 += 48;
#endif
            // Just Observe (SPEC 14 C7): the sandbox dressed as a menu
            // option — tonight's real sky over the home site, no economy.
            bool do_justobs =
                ui_button((Rectangle){ bx2, by3, bw, 40 },
                          "JUST OBSERVE - tonight's sky, no clock, no score");
            by3 += 48;
            if (ui_button((Rectangle){ bx2, by3, 180, 40 }, "Settings"))
                screen = SCR_SETTINGS;
            if (ui_button((Rectangle){ bx2 + bw - 180, by3, 180, 40 }, "Quit")) break;
            DrawText(TextFormat("observer: %s (%.2f, %.2f)  Bortle %d",
                                sv.site, sv.lat, sv.lon,
                                sv.bortle > 0 ? sv.bortle : cfg->home_bortle),
                     12, GetScreenHeight() - 24, 10, (Color){ 130, 140, 160, 200 });
            DrawText(GAME_VERSION,
                     GetScreenWidth() - MeasureText(GAME_VERSION, 10) - 12,
                     GetScreenHeight() - 24, 10, (Color){ 130, 140, 160, 200 });
#ifdef STARGAZER_DEMO
            DrawText("DEMO",
                     GetScreenWidth() - MeasureText(GAME_VERSION, 10) - 12
                         - MeasureText("DEMO", 10) - 10,
                     GetScreenHeight() - 24, 10, (Color){ 235, 210, 140, 255 });
#endif
            EndDrawing();
            if (do_justobs) {
                // pristine settings site, the real clock (a planetarium is
                // not gameplay — determinism governs everything else), all
                // gear; sandbox_run_mode returns here on ESC
                Config jo = *cfg;
                jo.latitude = def_lat;
                jo.longitude = def_lon;
                jo.home_bortle = def_bortle;
                jo.start_jd = 0;
                audio_music(AUDIO_MUS_NONE);
                sandbox_run_mode(&jo, cat, true);
            }

        } else if (screen == SCR_NEWGAME) {
            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 14, 16, 22, 255 });
            DrawText("NEW OBSERVER", 24, 20, 20, RAYWHITE);
            DrawText("Where do you observe from?", 24, 50, 12,
                     (Color){ 150, 158, 175, 255 });

            struct { const char *name; const char *la, *lo; int b; } presets[] = {
                { "GHRO", "34.696", "-80.537", 4 },
                { "Suburban backyard", "40.0", "-75.2", 6 },
                { "City balcony", "40.75", "-74.0", 8 },
            };
            for (int i = 0; i < 3; i++)
                if (ui_button((Rectangle){ (float)(24 + i * 190), 74, 180, 30 },
                              presets[i].name)) {
                    snprintf(ng_site, sizeof ng_site, "%s", presets[i].name);
                    snprintf(ng_lat, sizeof ng_lat, "%s", presets[i].la);
                    snprintf(ng_lon, sizeof ng_lon, "%s", presets[i].lo);
                    ng_bortle = presets[i].b;
                }

            const char *flab[3] = { "site name", "latitude (+N)", "longitude (+E)" };
            char *fbuf[3] = { ng_site, ng_lat, ng_lon };
            int fcap[3] = { 27, 11, 11 };
            for (int i = 0; i < 3; i++) {
                int fy = 130 + i * 52;
                DrawText(flab[i], 24, fy, 10, (Color){ 130, 140, 160, 255 });
                Rectangle fr = { 24, (float)fy + 14, 300, 26 };
                bool foc = ng_focus == i;
                DrawRectangleRec(fr, (Color){ 8, 10, 14, 255 });
                DrawRectangleLinesEx(fr, 1, foc ? (Color){ 200, 110, 90, 255 }
                                               : (Color){ 90, 98, 118, 255 });
                DrawText(TextFormat(foc ? "%s_" : "%s", fbuf[i]),
                         (int)fr.x + 8, (int)fr.y + 7, 12, RAYWHITE);
                if (CheckCollisionPointRec(GetMousePosition(), fr) &&
                    IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
                    ng_focus = i;
            }
            if (ng_focus >= 0) {
                int ch2;
                int len = (int)strlen(fbuf[ng_focus]);
                while ((ch2 = GetCharPressed()) > 0) {
                    bool ok2 = ng_focus == 0 ? (ch2 >= 32 && ch2 < 127)
                             : ((ch2 >= '0' && ch2 <= '9') || ch2 == '.' || ch2 == '-');
                    if (ok2 && len < fcap[ng_focus]) {
                        fbuf[ng_focus][len++] = (char)ch2;
                        fbuf[ng_focus][len] = 0;
                    }
                }
                if (IsKeyPressed(KEY_BACKSPACE) && len > 0) fbuf[ng_focus][len - 1] = 0;
                if (IsKeyPressed(KEY_TAB)) ng_focus = (ng_focus + 1) % 3;
            }

            DrawText("sky quality (Bortle: 1 pristine .. 9 inner city)", 24, 292, 10,
                     (Color){ 130, 140, 160, 255 });
            if (ui_button((Rectangle){ 24, 308, 30, 26 }, "-") && ng_bortle > 1) ng_bortle--;
            DrawText(TextFormat("%d", ng_bortle), 66, 314, 14, RAYWHITE);
            if (ui_button((Rectangle){ 88, 308, 30, 26 }, "+") && ng_bortle < 9) ng_bortle++;

            DrawText("you start with your eyes, a planisphere, and the logbook.",
                     24, 368, 10, (Color){ 130, 140, 160, 255 });

            double plat = atof(ng_lat), plon = atof(ng_lon);
            bool valid = plat > -89 && plat < 89 && plon >= -180 && plon <= 180 &&
                         ng_site[0];
            if (!valid)
                DrawText("latitude/longitude out of range", 24, 430, 10,
                         (Color){ 220, 130, 90, 255 });
            char ng_sp[16];
            snprintf(ng_sp, sizeof ng_sp, "save%d.txt", slot);
            bool ng_occupied = FileExists(ng_sp);
            if (ng_occupied && !ng_confirm) {
                if (ui_button((Rectangle){ 24, 452, 260, 36 }, "Start (erases this save)")
                    && valid)
                    ng_confirm = true;
            } else {
                if (ui_button((Rectangle){ 24, 452, 260, 36 },
                              ng_confirm ? "Really start over?" : "Start observing")
                    && valid) {
                    snprintf(save_path, sizeof save_path, "save%d.txt", slot);
                    snprintf(obs_path, sizeof obs_path, "observations%d.csv", slot);
                    save_defaults(&sv, now);
                    snprintf(sv.site, sizeof sv.site, "%s", ng_site);
                    sv.lat = plat;
                    sv.lon = plon;
                    sv.bortle = ng_bortle;
                    sv.owned_scopes |= SCOPE_MASK_EYE;
                    cfg->latitude = sv.lat;
                    cfg->longitude = sv.lon;
                    cfg->home_bortle = sv.bortle;
                    FILE *tf = fopen(obs_path, "w");
                    if (tf) fclose(tf); // fresh logbook
                    save_commit(&sv, save_path, mar.active);
                    activate_save(cfg, cat, &sv, &journal, con_learned, &scope_i,
                                  &ep_i, &gear, &mnt, &eps, obs_path);
                    progs_reset(&progs);
                    have_save = true;
                    sel = 0;
                    screen = SCR_CALENDAR;
                }
            }
            if (ui_button((Rectangle){ 296, 452, 100, 36 }, "Back")) screen = SCR_MENU;
            { // the inherited logbook (14.B1): why the journal isn't blank
                Color ink = { 168, 146, 110, 255 };
                DrawText("The 60mm in the case was " MENTOR_NAME "'s, who taught you the sky",
                         24, 512, 12, ink);
                DrawText("from a gravel pullout north of town. Their logbook came with it -",
                         24, 530, 12, ink);
                DrawText("the Messier list half finished, in pencil, the last entry two springs ago.",
                         24, 548, 12, ink);
                DrawText("Someone should finish it.", 24, 566, 12, ink);
            }
            EndDrawing();

        } else if (screen == SCR_SETTINGS) {
            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 14, 16, 22, 255 });
            DrawText("SETTINGS", 24, 20, 20, RAYWHITE);
            DrawText("saved to settings.cfg - these apply to every observer", 24, 48,
                     10, (Color){ 130, 140, 160, 255 });
            int sy2 = 84;
            bool ch3 = false;
            #define SROW(label, valfmt, dec, inc) do { \
                DrawText(label, 24, sy2 + 6, 12, (Color){ 200, 206, 220, 255 }); \
                if (ui_button((Rectangle){ 330, (float)sy2, 28, 24 }, "-")) { dec; ch3 = true; } \
                DrawText(valfmt, 368, sy2 + 5, 12, RAYWHITE); \
                if (ui_button((Rectangle){ 470, (float)sy2, 28, 24 }, "+")) { inc; ch3 = true; } \
                sy2 += 34; } while (0)
            SROW("chart time speed", TextFormat("%.0fx", cfg->time_scale_chart),
                 { // never below the chart-speed floor (SPEC 13.3)
                   if (cfg->time_scale_chart / 2 >= cfg->time_scale_chart_min)
                       cfg->time_scale_chart /= 2;
                   else cfg->time_scale_chart = cfg->time_scale_chart_min; },
                 { if (cfg->time_scale_chart < 240) cfg->time_scale_chart *= 2; });
            SROW("observation dwell (sim s)", TextFormat("%.0f", cfg->log_dwell_seconds),
                 { if (cfg->log_dwell_seconds > 5) cfg->log_dwell_seconds -= 5; },
                 { if (cfg->log_dwell_seconds < 60) cfg->log_dwell_seconds += 5; });
            SROW("faint-object difficulty", TextFormat("%+.1f", cfg->dso_vis_offset),
                 { cfg->dso_vis_offset -= 0.1; }, { cfg->dso_vis_offset += 0.1; });
            SROW("averted vision strength", TextFormat("%.1f mag", cfg->averted_gain_mag),
                 { if (cfg->averted_gain_mag > 0) cfg->averted_gain_mag -= 0.1; },
                 { if (cfg->averted_gain_mag < 1.2) cfg->averted_gain_mag += 0.1; });
            SROW("red-dot finder error", TextFormat("%.2f deg", cfg->reddot_error_deg),
                 { if (cfg->reddot_error_deg > 0.25) cfg->reddot_error_deg -= 0.25; },
                 { if (cfg->reddot_error_deg < 3) cfg->reddot_error_deg += 0.25; });
            SROW("realistic eyepiece flip", cfg->realistic_orientation ? "on" : "off",
                 { cfg->realistic_orientation = false; },
                 { cfg->realistic_orientation = true; });
            SROW("fullscreen (F11)", cfg->fullscreen ? "on" : "off",
                 { apply_fullscreen(cfg, false); },
                 { apply_fullscreen(cfg, true); });
            SROW("dark-site Bortle", TextFormat("%d", cfg->darksite_bortle),
                 { if (cfg->darksite_bortle > 1) cfg->darksite_bortle--; },
                 { if (cfg->darksite_bortle < 5) cfg->darksite_bortle++; });
            SROW("sound volume", TextFormat("%.0f%%", cfg->sound_volume * 100),
                 { if (cfg->sound_volume > 0.05) cfg->sound_volume -= 0.1;
                   else cfg->sound_volume = 0;
                   audio_set_volume((float)cfg->sound_volume); },
                 { if (cfg->sound_volume < 1) cfg->sound_volume += 0.1;
                   audio_set_volume((float)cfg->sound_volume); });
            SROW("music volume", TextFormat("%.0f%%", cfg->music_volume * 100),
                 { if (cfg->music_volume > 0.05) cfg->music_volume -= 0.1;
                   else cfg->music_volume = 0;
                   audio_set_music_volume((float)cfg->music_volume); },
                 { if (cfg->music_volume < 1) cfg->music_volume += 0.1;
                   audio_set_music_volume((float)cfg->music_volume); });
            SROW("ambience volume", TextFormat("%.0f%%", cfg->ambience_volume * 100),
                 { if (cfg->ambience_volume > 0.05) cfg->ambience_volume -= 0.1;
                   else cfg->ambience_volume = 0;
                   audio_set_ambience_volume((float)cfg->ambience_volume); },
                 { if (cfg->ambience_volume < 1) cfg->ambience_volume += 0.1;
                   audio_set_ambience_volume((float)cfg->ambience_volume); });
            #undef SROW
            if (ch3) {
                Config tosave = *cfg; // don't persist the save's site override
                tosave.latitude = def_lat;
                tosave.longitude = def_lon;
                tosave.home_bortle = def_bortle;
                config_save(&tosave, "settings.cfg");
                journal.dwell_need_s = cfg->log_dwell_seconds;
            }
            if (ui_button((Rectangle){ 24, (float)sy2 + 12, 120, 34 }, "Back"))
                screen = SCR_MENU;
            EndDrawing();

        } else if (screen == SCR_MAR_BRIEF) {
            // Messier Marathon briefing: pick a night and a kit, then the run
            // borrows sv/journal IN MEMORY — nothing is written to disk.
            int mact;
            if (mar_autorun) {
                mar.night_i = 0;
                mar.gear = 0;
                mact = 1;
                mar_autorun = false;
            } else {
                mact = marathon_brief_frame(&mar);
            }
            if (mact < 0) screen = SCR_MENU;
            if (mact > 0) {
                mar.active = true;
                mar.night = marathon_night_jd(mar.night_i);
                if (mar.gear > 0) { // a save slot's gear (read-only peek)
                    char gp[16];
                    snprintf(gp, sizeof gp, "save%d.txt", mar.gear);
                    if (!save_load(&sv, gp)) mar.gear = 0;
                }
                if (mar.gear == 0) { // the classic rig
                    sv.owned_scopes = (1u << 4) | SCOPE_MASK_EYE; // 200mm Dob
                    sv.owned_eps = (1u << OPTICS_NEYEPIECES) - 1u;
                    sv.owned_filters = 1u << FILT_NONE;
                    sv.owned_acc = (1u << ACC_TELRAD) | (1u << ACC_FINDER_9X50)
                                 | (1u << ACC_FULL_ATLAS);
                    sv.mount_level = 0;
                }
                sv.today = mar.night;
                sv.world_seed = fl_hash2((unsigned)mar.night, 0x3A11u);
                sv.targets[0] = 0;
                sv.club_booked_night = 0;
                sv.rp_spent = 0; // RP is not the score tonight
                if (sv.lat != 0 || sv.lon != 0) {
                    cfg->latitude = sv.lat;
                    cfg->longitude = sv.lon;
                    if (sv.bortle > 0) cfg->home_bortle = sv.bortle;
                }
                journal_init(&journal, ""); // fresh, and never touches a CSV
                journal.ephemeral = true;
                journal.dwell_need_s = cfg->log_dwell_seconds * 0.5; // a race
                events_init(sv.world_seed);
                for (int ci = 0; ci < 128; ci++) // you know the sky by now
                    con_learned[ci] = true;
                scope_i = best_scope(sv.owned_scopes);
                ep_i = lowest_power_ep(sv.owned_eps);
                gear.scope = &OPTICS_SCOPES[scope_i];
                gear.ep = &OPTICS_EYEPIECES[ep_i];
                gear.filter = FILT_NONE;
                mount_init(&mnt);
                mount_set_mode(&mnt, sv.mount_level >= 2 ? MOUNT_EQ_TRACK
                                   : sv.mount_level == 1 ? MOUNT_EQ
                                                         : MOUNT_ALTAZ);
                eyepiece_init(&eps);
                wx = weather_for_night(mar.night, sv.world_seed);
                wx.cloud = 0; // marathon nights run clear (it's an event)
                session_bortle = (float)cfg->home_bortle;
                session_scopes = sv.owned_scopes;
                met_seen = 0;
                double noon = mar.night + 0.17;
                double mset = sun_cross(noon, noon + 0.5, -0.5, cfg);
                night_end = sun_cross(mar.night + 0.6, mar.night + 1.1, -5.0, cfg);
                jd = mset - 15.0 / 1440.0; // the marathon starts at dusk
                if (getenv("STARGAZER_MARATHON_SKIP_MIN"))
                    jd += atoi(getenv("STARGAZER_MARATHON_SKIP_MIN")) / 1440.0;
                mar.start_jd = jd;
                chart_speed = cfg->time_scale_chart;
                in_eyepiece = false;
                goto_open = false;
                goto_synced = false;
                mar_confirm = false;
                sess_night = -1; // force a fresh session snapshot
                if (sv.mount_level >= 1) {
                    unsigned hs = fl_hash2((unsigned)mar.night, sv.world_seed);
                    al_x = 0.5 + (hs >> 8 & 0xFF) / 255.0 * 1.2;
                    al_y = ((hs >> 20 & 0xFF) / 255.0 - 0.5) * 2.0;
                    mnt.polar_error_deg = sqrt(al_x * al_x + al_y * al_y);
                    screen = SCR_ALIGN;
                } else {
                    screen = SCR_SESSION;
                }
            }

        } else if (screen == SCR_MAR_END) {
            // marathon score card; Continue reloads the untouched real save
            if (marathon_card_frame(&mar, cfg)) {
                marathon_reset(&mar);
                have_save = save_load(&sv, save_path);
                if (!have_save) save_defaults(&sv, now);
                cfg->latitude = def_lat;
                cfg->longitude = def_lon;
                cfg->home_bortle = def_bortle;
                activate_save(cfg, cat, &sv, &journal, con_learned, &scope_i,
                              &ep_i, &gear, &mnt, &eps, obs_path);
                progs_reset(&progs);
                sess_night = -1;
                screen = SCR_MENU;
            }

        } else if (screen == SCR_CALENDAR) {
            // ---------- input (keyboard mirrors of the buttons) ----------
            bool do_observe = IsKeyPressed(KEY_ENTER) || autosession;
            autosession = false;
            if (do_observe) observe_mode = 0; // keyboard observe = from home
            // a booking you skipped past has lapsed
            if (sv.club_booked_night && sv.club_booked_night < sv.today)
                sv.club_booked_night = 0;
            bool do_shop = IsKeyPressed(KEY_S);
            bool do_quit = false;
            if (IsKeyPressed(KEY_RIGHT)) { sel = (sel + 1) % 28; skip_confirm = false; }
            if (IsKeyPressed(KEY_LEFT))  { sel = (sel + 27) % 28; skip_confirm = false; }
            if (IsKeyPressed(KEY_DOWN))  { sel = (sel + 7) % 28; skip_confirm = false; }
            if (IsKeyPressed(KEY_UP))    { sel = (sel + 21) % 28; skip_confirm = false; }
            if (IsKeyPressed(KEY_ESCAPE)) {
                if (skip_confirm) skip_confirm = false;
                else do_quit = true;
            }
#ifdef STARGAZER_DEMO
            // the calendar holds inside the demo week; past it, the end card
            bool demo_over = sv.today > DEMO_LAST_NIGHT;
            int demo_max_sel = (int)(DEMO_LAST_NIGHT - sv.today);
            if (demo_max_sel < 0) demo_max_sel = 0;
            if (sel > demo_max_sel) { sel = demo_max_sel; skip_confirm = false; }
            if (demo_over) do_observe = false;
#endif

            // ---------- draw ----------
            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 14, 16, 22, 255 });
            int y0, mo0, d0, hh, mi, ss;
            astro_jd_to_civil(sv.today + 0.17, &y0, &mo0, &d0, &hh, &mi, &ss);
            DrawText(TextFormat("FIRST LIGHT - %s      %04d-%02d-%02d      RP %ld",
                                sv.site[0] ? sv.site : "observer",
                                y0, mo0, d0, rp_avail), 24, 20, 20, RAYWHITE);
            DrawText("click a night to plan it", 24, 46, 12, (Color){ 140, 150, 170, 255 });

            // event badges + almanac (13.6), recomputed when the month scrolls
            static long badge_day = -1;
            static unsigned char badge[28]; // 1 shower, 2 peak, 4 comet, 8 ISS
                                            // 16 marathon, 32 Jupiter (14 C2)
            static char alm_shower[48], alm_comet[72], alm_moon[24];
            static char alm_jup[56], alm_libr[48]; // 14 C2: tonight's lines
            if (badge_day != sv.today) {
                badge_day = sv.today;
                for (int i = 0; i < 28; i++) {
                    bool pk;
                    badge[i] = 0;
                    if (events_shower_on_night(sv.today + i, &pk))
                        badge[i] |= pk ? 3 : 1;
                    if (events_comet_on_night(sv.today + i, NULL, 0, NULL))
                        badge[i] |= 4;
                    if (events_iss_on_night(sv.today + i)) badge[i] |= 8;
                    if (events_marathon_night(sv.today + i)) badge[i] |= 16;
                    // Jupiter badge (14 C2): near opposition a GRS transit
                    // happens most nights (9h55m rotation vs a 13h night) —
                    // badge only the convenient ones, before ~1am local, so
                    // 'j' stays a plan and not wallpaper. Galilean limb
                    // events are rarer and always badge.
                    double jmid2;
                    char jw2[32];
                    bool jev2 = events_jupiter_on_night(sv.today + i,
                                                        cfg->longitude,
                                                        cfg->latitude, jw2,
                                                        sizeof jw2, &jmid2,
                                                        NULL, NULL);
                    if (jev2 && (strncmp(jw2, "GRS", 3) != 0
                                 || jmid2 < sv.today + i + 0.71))
                        badge[i] |= 32;
                    if (i == 0) { // tonight's almanac line: reuse this result
                        alm_jup[0] = 0;
                        if (jev2) {
                            char jt[8];
                            fmt_time(jmid2, cfg, jt, sizeof jt);
                            snprintf(alm_jup, sizeof alm_jup, "%s %s tonight",
                                     jw2, jt);
                        }
                    }
                }
                { // well-presented limb features this week
                    alm_libr[0] = 0;
                    char lids[3][16];
                    if (events_libration_features(sv.today, lids, 3) > 0)
                        snprintf(alm_libr, sizeof alm_libr,
                                 "%s presented well this week", lids[0]);
                }
                int ay2, am2, ad2, ah2, ai2, as2;
                snprintf(alm_shower, sizeof alm_shower, "none soon");
                for (int k = 0; k < 366; k++) {
                    bool pk;
                    const Shower *sh = events_shower_on_night(sv.today + k, &pk);
                    if (!sh || !pk) continue;
                    // display the peak night's calendar-cell date
                    astro_jd_to_civil(sv.today + k + 0.17, &ay2, &am2, &ad2,
                                      &ah2, &ai2, &as2);
                    snprintf(alm_shower, sizeof alm_shower, "%s %d/%d (ZHR %.0f)",
                             sh->name, am2, ad2, sh->zhr);
                    break;
                }
                // comet storyline (14 C2): the named apparition arc's phase
                if (!events_comet_story(sv.today, alm_comet, sizeof alm_comet))
                    snprintf(alm_comet, sizeof alm_comet, "no comet in the sky");
                double bestfr = 2.0;
                long bestd = sv.today;
                for (int k = 0; k < 31; k++) { // nightly illumination minimum
                    double fr2;
                    bool wax2;
                    astro_moon_phase(sv.today + k + 0.35, &fr2, &wax2);
                    if (fr2 < bestfr) { bestfr = fr2; bestd = sv.today + k; }
                }
                astro_jd_to_civil(bestd + 0.17, &ay2, &am2, &ad2, &ah2, &ai2, &as2);
                snprintf(alm_moon, sizeof alm_moon, "new moon %d/%d", am2, ad2);
            }

            int cw = (GetScreenWidth() - 48 - 300) / 7;
            int ch = 92;
            for (int i = 0; i < 28; i++) {
                long day = sv.today + i;
                int cx = 24 + (i % 7) * cw, cy = 76 + (i / 7) * ch;
                bool is_sel = i == sel;
#ifdef STARGAZER_DEMO
                bool demo_locked = day > DEMO_LAST_NIGHT;
#endif
                Rectangle cell = { (float)cx, (float)cy, (float)(cw - 6), (float)(ch - 6) };
                if (CheckCollisionPointRec(GetMousePosition(), cell)
#ifdef STARGAZER_DEMO
                    && !demo_locked
#endif
                ) {
                    DrawRectangleRec(cell, (Color){ 26, 30, 40, 255 });
                    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                        sel = i;
                        skip_confirm = false;
                    }
                }
                DrawRectangleLines(cx, cy, cw - 6, ch - 6,
                                   is_sel ? (Color){ 220, 90, 70, 255 }
                                          : (Color){ 60, 66, 80, 255 });
                int yy, mm, dd;
                astro_jd_to_civil(day + 0.17, &yy, &mm, &dd, &hh, &mi, &ss);
#ifdef STARGAZER_DEMO
                if (demo_locked) { // beyond the demo week: visible, not playable
                    DrawText(TextFormat("%d/%d", mm, dd), cx + 8, cy + 6, 12,
                             (Color){ 70, 76, 90, 255 });
                    double dfrac;
                    bool dwax;
                    astro_moon_phase(day + 0.35, &dfrac, &dwax);
                    moon_glyph(cx + cw - 26, cy + 16, 8, dfrac, dwax);
                    DrawText("full game", cx + 8, cy + 34, 10,
                             (Color){ 120, 108, 82, 255 });
                    continue;
                }
#endif
                DrawText(TextFormat("%d/%d", mm, dd), cx + 8, cy + 6, 12,
                         i == 0 ? RAYWHITE : (Color){ 150, 158, 175, 255 });
                double frac;
                bool wax;
                astro_moon_phase(day + 0.35, &frac, &wax);
                moon_glyph(cx + cw - 26, cy + 16, 8, frac, wax);
                if (i <= 2) {
                    float conf;
                    Weather f = weather_forecast(day, sv.today, sv.world_seed, &conf);
                    // the forecast must agree with the insured first night
                    if (day == sv.today && sv.last_night == 0)
                        weather_insure_first_night(&f);
                    DrawText(TextFormat("cloud %d%%%s", (int)(f.cloud * 100),
                                        i == 2 ? "?" : ""),
                             cx + 8, cy + 34, 10, (Color){ 160, 170, 150, 255 });
                    DrawText(TextFormat("seeing %.1f\"", f.seeing_arcsec),
                             cx + 8, cy + 48, 10, (Color){ 140, 150, 140, 255 });
                } else {
                    DrawText("wx: --", cx + 8, cy + 34, 10, (Color){ 80, 86, 100, 255 });
                }
                if (i == 0)
                    DrawText("TONIGHT", cx + 8, cy + ch - 24, 10, (Color){ 220, 90, 70, 255 });
                else if (day == sv.club_booked_night)
                    DrawText("CLUB", cx + 8, cy + ch - 24, 10, (Color){ 120, 180, 130, 230 });
                if (badge[i]) { // event glyphs, bottom-right corner (13.6)
                    int bx3 = cx + cw - 16;
                    if (badge[i] & 32) { // Jupiter event (14 C2)
                        DrawText("j", bx3, cy + ch - 22, 10,
                                 (Color){ 205, 170, 125, 230 });
                        bx3 -= 10;
                    }
                    if (badge[i] & 16) {
                        DrawText("M", bx3, cy + ch - 22, 10,
                                 (Color){ 225, 185, 105, 255 });
                        bx3 -= 10;
                    }
                    if (badge[i] & 8) {
                        DrawText("i", bx3, cy + ch - 22, 10, (Color){ 150, 150, 130, 210 });
                        bx3 -= 10;
                    }
                    if (badge[i] & 4) {
                        DrawText("c", bx3, cy + ch - 22, 10, (Color){ 110, 165, 155, 220 });
                        bx3 -= 10;
                    }
                    if (badge[i] & 1)
                        DrawText("*", bx3, cy + ch - 20, 12,
                                 (badge[i] & 2) ? (Color){ 225, 185, 105, 255 }
                                                : (Color){ 165, 140, 90, 190 });
                }
            }

            // legend + THIS MONTH almanac strip under the grid (13.6)
            {
                int gy2 = 76 + 4 * ch;
                DrawText("* meteor peak (+-1 night, bright = the peak)   "
                         "c comet in the sky   i ISS pass   j Jupiter event   "
                         "M Messier Marathon   CLUB booked night",
                         24, gy2 + 2, 10, (Color){ 110, 118, 135, 255 });
                DrawText("THIS MONTH", 24, gy2 + 22, 10, (Color){ 150, 158, 175, 255 });
                DrawText(TextFormat("next shower peak: %s", alm_shower),
                         24, gy2 + 38, 12, (Color){ 200, 175, 110, 255 });
                DrawText(alm_comet, 360, gy2 + 38, 12,
                         (Color){ 130, 190, 180, 255 });
                DrawText(alm_moon, 660, gy2 + 38, 12, (Color){ 170, 178, 195, 255 });
                // tonight's moonlit-content lines (14 C2), when there are any
                if (alm_jup[0])
                    DrawText(alm_jup, 24, gy2 + 54, 12,
                             (Color){ 205, 170, 125, 255 });
                if (alm_libr[0])
                    DrawText(alm_libr, 360, gy2 + 54, 12,
                             (Color){ 180, 185, 200, 255 });
            }

            // right panel: selected night detail
            int px = GetScreenWidth() - 290;
            DrawRectangleLines(px, 76, 266, 4 * ch - 6, (Color){ 60, 66, 80, 255 });
            long day = sv.today + sel;
            int yy, mm, dd;
            astro_jd_to_civil(day + 0.17, &yy, &mm, &dd, &hh, &mi, &ss);
            DrawText(TextFormat("Night of %04d-%02d-%02d", yy, mm, dd), px + 12, 88, 14, RAYWHITE);
            static long sun_day = -1;
            static double sunset, dark;
            if (sun_day != day) { // ~220 ephemeris scans; cache per day
                double noon = day + 0.17;
                sunset = sun_cross(noon, noon + 0.5, -0.5, cfg);
                dark = sun_cross(noon, noon + 0.6, -18.0, cfg);
                sun_day = day;
            }
            char t1[8], t2[8];
            fmt_time(sunset, cfg, t1, sizeof t1);
            fmt_time(dark, cfg, t2, sizeof t2);
            DrawText(TextFormat("sunset %s   dark %s", t1, t2), px + 12, 112, 12,
                     (Color){ 170, 178, 195, 255 });
            double frac; bool wax;
            astro_moon_phase(day + 0.35, &frac, &wax);
            DrawText(TextFormat("moon %d%% %s", (int)(frac * 100),
                                wax ? "waxing" : "waning"), px + 12, 132, 12,
                     (Color){ 170, 178, 195, 255 });
            {
                const Dso *spn = special_for_night(day, sv.world_seed, cat, cfg);
                if (spn)
                    DrawText(TextFormat("Tonight's special: %s  x%.1f RP",
                                        spn->id, cfg->special_mult),
                             px + 12, 146, 10, (Color){ 235, 210, 140, 255 });
            }
            if (sel <= 2) {
                float conf;
                Weather f = weather_forecast(day, sv.today, sv.world_seed, &conf);
                if (day == sv.today && sv.last_night == 0)
                    weather_insure_first_night(&f);
                DrawText(TextFormat("forecast (conf %d%%):", (int)(conf * 100)),
                         px + 12, 158, 12, (Color){ 150, 160, 145, 255 });
                DrawText(TextFormat("cloud %d%%  seeing %.1f\"", (int)(f.cloud * 100),
                                    f.seeing_arcsec), px + 12, 174, 12,
                         (Color){ 150, 160, 145, 255 });
                DrawText(TextFormat("transparency %d%%", (int)(f.transparency * 100)),
                         px + 12, 190, 12, (Color){ 150, 160, 145, 255 });
            } else {
                DrawText("no forecast yet", px + 12, 158, 12, (Color){ 100, 106, 120, 255 });
            }
            { // last night at a glance (14 C5): ledger-derived, so the dawn
              // summary's numbers stay visible after the card is dismissed
                static long ln_day = -1, ln_rpkey = -1;
                static int ln_slot = -1, ln_logs = 0;
                static long ln_rp = 0;
                if (ln_day != sv.today || ln_slot != slot ||
                    ln_rpkey != journal.rp) {
                    ln_day = sv.today;
                    ln_slot = slot;
                    ln_rpkey = journal.rp;
                    ln_logs = 0;
                    ln_rp = 0;
                    FILE *lf2 = fopen(obs_path, "r");
                    if (lf2) {
                        char lb[256];
                        if (fgets(lb, sizeof lb, lf2))
                            while (fgets(lb, sizeof lb, lf2)) {
                                int y2, mo2, d2, h2, mi2;
                                char lid[16];
                                long lrp;
                                if (sscanf(lb, "%d-%d-%dT%d:%d,%15[^,],%ld",
                                           &y2, &mo2, &d2, &h2, &mi2,
                                           lid, &lrp) != 7)
                                    continue;
                                if (night_of_jd(astro_jd_from_civil(
                                        y2, mo2, d2, h2, mi2, 0)) != sv.today - 1)
                                    continue;
                                ln_rp += lrp;
                                bool is_con2 = false;
                                for (int c2 = 0; c2 < cat->ncons && !is_con2; c2++)
                                    if (!strcmp(cat->cons[c2].con, lid))
                                        is_con2 = true;
                                if (!ledger_row_is_mech(lid) && !is_con2)
                                    ln_logs++;
                            }
                        fclose(lf2);
                    }
                }
                if (sel == 0 && (ln_logs > 0 || ln_rp != 0))
                    DrawText(TextFormat("last night: %d log%s, %+ld RP", ln_logs,
                                        ln_logs == 1 ? "" : "s", ln_rp),
                             px + 12, 204, 10, (Color){ 150, 158, 175, 255 });
            }
            DrawText(TextFormat("gear: %s", gear.scope->name), px + 12, 220, 10,
                     (Color){ 140, 148, 165, 255 });
            DrawText(TextFormat("mount: %s", MOUNT_NAMES[sv.mount_level > 2 ? 2 : sv.mount_level]),
                     px + 12, 234, 10, (Color){ 140, 148, 165, 255 });

            // panel buttons
#ifdef STARGAZER_DEMO
            if (!demo_over)
#endif
            if (ui_button((Rectangle){ (float)(px + 12), 262, 242, 30 },
                          sel == 0 ? (sv.club_booked_night == sv.today
                                          ? "Observe tonight (club)"
                                          : "Observe tonight")
                                   : TextFormat("Skip ahead & observe (+%d)", sel))) {
                do_observe = true;
                observe_mode = 0;
            }
            { // arrival-time picker (13.2)
                static const char *ARR[4] = { "sunset", "22:00", "01:00", "04:00" };
                for (int a = 0; a < 4; a++)
                    if (ui_button((Rectangle){ (float)(px + 12 + a * 62), 296, 56, 20 },
                                  a == arrive_opt ? TextFormat("[%s]", ARR[a])
                                                  : ARR[a]))
                        arrive_opt = a;
            }
#ifdef STARGAZER_DEMO
            // membership can't be bought in the demo, but a full-game save
            // might carry it over — its venues wait for the full game
            if (ACC_HAS(sv.owned_acc, ACC_MEMBERSHIP))
                DrawText("club nights & dark-site trips: full game",
                         px + 12, 397, 10, (Color){ 120, 108, 82, 255 });
#else
            if (ACC_HAS(sv.owned_acc, ACC_MEMBERSHIP)) { // member: alternate venues
                bool ds_ok = rp_avail >= cfg->darksite_cost_rp;
                if (ui_button((Rectangle){ (float)(px + 12), 388, 116, 28 },
                              TextFormat(ds_ok ? "Dark site -%d RP"
                                               : "Dark site (%d RP)",
                                         cfg->darksite_cost_rp))) {
                    if (ds_ok) {
                        do_observe = true;
                        observe_mode = 1;
                    } else {
                        snprintf(toast, sizeof toast,
                                 "the dark-site trip costs %d RP - not enough",
                                 cfg->darksite_cost_rp);
                        toast_t = 3;
                    }
                }
                // club scope bookings (13.5): >=2 nights out, 2 per 30 nights,
                // availability rolled at booking time
                if (sv.club_booked_night == sv.today) {
                    DrawText("club night: TONIGHT", px + 138, 397, 10,
                             (Color){ 130, 190, 130, 255 });
                } else if (sv.club_booked_night > sv.today) {
                    int bmm, bdd;
                    astro_jd_to_civil(sv.club_booked_night + 0.17, &yy, &bmm, &bdd,
                                      &hh, &mi, &ss);
                    DrawText(TextFormat("club: booked %d/%d", bmm, bdd),
                             px + 138, 397, 10, (Color){ 130, 190, 130, 255 });
                } else {
                    int lead = sv.club_voucher ? 1 : 2;
                    int quota = (sv.club_book1 && sv.club_book1 > day - 30)
                              + (sv.club_book2 && sv.club_book2 > day - 30);
                    if (sel < lead)
                        DrawText(TextFormat("club: book %d+ nights out", lead),
                                 px + 138, 397, 10, (Color){ 110, 116, 130, 255 });
                    else if (quota >= 2)
                        DrawText("club: quota used (2/30)", px + 138, 397, 10,
                                 (Color){ 110, 116, 130, 255 });
                    else if (ui_button((Rectangle){ (float)(px + 138), 388, 116, 28 },
                                       sv.club_voucher ? "Book club (voucher)"
                                                       : "Book club scope")) {
                        if ((fl_hash2((unsigned)day, sv.world_seed ^ 0xC1u) & 0xFF)
                            < 178) {
                            sv.club_booked_night = day;
                            sv.club_book2 = sv.club_book1;
                            sv.club_book1 = day;
                            sv.club_voucher = 0;
                            save_commit(&sv, save_path, mar.active);
                            snprintf(toast, sizeof toast,
                                     "club slot booked for %d/%d", mm, dd);
                        } else {
                            // the bump has a face (14.B2)
                            static const char *bumps[3] = {
                                "D. Okafor has a school group on the 24\"",
                                "R. Chen has the mirror out for a wash",
                                "P. Suzuki got there first - doubles list",
                            };
                            snprintf(toast, sizeof toast,
                                     "no club slot that night - %s",
                                     bumps[fl_hash2((unsigned)day,
                                                    sv.world_seed ^ 0xB0B0u) % 3]);
                        }
                        toast_t = 4;
                    }
                }
            }
#endif
            if (ui_button((Rectangle){ (float)(px + 12), 320, 116, 30 }, "Shop"))
                do_shop = true;
            bool do_journal = ui_button((Rectangle){ (float)(px + 138), 320, 116, 30 }, "Journal");
            if (ui_button((Rectangle){ (float)(px + 12), 354, 242, 30 }, "Save & menu"))
                do_quit = true;

            {
                const char *step;
                int stot;
                int sn = first_steps(cat, &sv, &journal, sv.today, cfg, &step,
                                     &stot);
                if (sn >= 0) {
                    DrawText(TextFormat("FIRST STEPS %d/%d", sn + 1, stot),
                             px + 12, 424, 10, (Color){ 235, 210, 140, 255 });
                    DrawText(step, 24, GetScreenHeight() - 58, 12,
                             (Color){ 235, 210, 140, 255 });
                }
            }
            bool study_shown = false;
            { // clouded out tonight? study the charts instead (14 C5): the
              // trace mini-game straight from the calendar, no session needed
                static long sc_day = -1;
                static int sc_slot = -1, sc_cand = -1, sc_nlearn = -1;
                static bool sc_cloudy = false;
                int nlearn2 = 0;
                for (int c2 = 0; c2 < cat->ncons && c2 < 128; c2++)
                    if (con_learned[c2]) nlearn2++;
                if (sc_day != sv.today || sc_slot != slot || sc_nlearn != nlearn2) {
                    sc_day = sv.today;
                    sc_slot = slot;
                    sc_nlearn = nlearn2;
                    Weather twx = weather_for_night(sv.today, sv.world_seed);
                    events_weather_insurance(sv.today, &twx);
                    if (sv.last_night == 0) weather_insure_first_night(&twx);
                    sc_cloudy = twx.cloud >= 0.6f;
                    sc_cand = -1;
                    double eve = sv.today + 0.17 + 10.0 / 24.0; // ~22:00 local
                    for (int c2 = 0; c2 < cat->ncons && c2 < 128 && sc_cand < 0;
                         c2++) {
                        if (con_learned[c2]) continue;
                        double cra = atan2(cat->cons[c2].v[1],
                                           cat->cons[c2].v[0]) * 57.29577951;
                        if (cra < 0) cra += 360.0;
                        double cdec = asin(cat->cons[c2].v[2]) * 57.29577951;
                        double calt, caz;
                        astro_altaz_from_j2000(eve, cfg->longitude, cfg->latitude,
                                               cra, cdec, &calt, &caz);
                        if (calt > 15) sc_cand = c2;
                    }
                }
                if (sel == 0 && sc_cloudy && sc_cand >= 0) {
                    study_shown = true;
                    DrawText("tonight looks clouded out", px + 12, 442, 10,
                             (Color){ 160, 170, 150, 255 });
                    if (ui_button((Rectangle){ (float)(px + 12), 456, 242, 26 },
                                  "Study the charts")) {
                        trace_con = sc_cand;
                        trace_sel = -1;
                        trace_flash = 0;
                        trace_done_t = 0;
                        trace_build(cat, sc_cand, tn_x, tn_y, tn_mag, &tn_n,
                                    ts_a, ts_b, ts_done, &ts_n);
                        jd = sv.today + 0.17 + 10.0 / 24.0; // row dated tonight
                        trace_from = SCR_CALENDAR;
                        screen = SCR_TRACE;
                    }
                }
            }
            // club corkboard (14.B2): the club has people in it. One note
            // when the selected night gives them a reason to be around.
            if (ACC_HAS(sv.owned_acc, ACC_MEMBERSHIP) && !study_shown) {
                const char *ck = NULL;
                unsigned ch4 = fl_hash2((unsigned)day, sv.world_seed ^ 0xC0B0u);
                if (day == sv.club_booked_night) {
                    static const char *hosts[3] = {
                        "R. Chen leaves the dome key out for you.",
                        "P. Suzuki is in early, after doubles.",
                        "E. Walsh is sketching the terminator.",
                    };
                    ck = hosts[ch4 % 3];
                } else if (badge[sel] & 16) {
                    ck = (ch4 & 1) ? "R. Chen pinned up the marathon dusk order."
                                   : "M. Veltri is fueling the van. all 110.";
                } else if (badge[sel] & 2) {
                    ck = (ch4 & 1) ? "M. Veltri is driving out for the peak."
                                   : "D. Okafor is bringing the scouts to count.";
                }
                if (ck) {
                    DrawText("CLUB CORKBOARD", px + 12, 448, 10,
                             (Color){ 168, 146, 110, 255 });
                    DrawText(ck, px + 12, 462, 10, (Color){ 150, 134, 104, 255 });
                }
            }
            if (toast_t > 0) {
                toast_t -= GetFrameTime();
                DrawText(toast, (GetScreenWidth() - MeasureText(toast, 14)) / 2,
                         GetScreenHeight() - 84, 14, (Color){ 235, 210, 140, 255 });
            }
            if (skip_confirm) {
                DrawText(TextFormat("Skip %d night%s? They don't come back.",
                                    sel, sel == 1 ? "" : "s"),
                         24, GetScreenHeight() - 36, 14, (Color){ 230, 150, 90, 255 });
                if (ui_button((Rectangle){ 380, (float)(GetScreenHeight() - 42), 110, 28 },
                              "Yes, skip"))
                    do_observe = true;
                if (ui_button((Rectangle){ 500, (float)(GetScreenHeight() - 42), 90, 28 },
                              "Cancel"))
                    skip_confirm = false;
            }
#ifdef STARGAZER_DEMO
            DrawText("DEMO WEEK - Aug 8-14, 2026", 24, GetScreenHeight() - 20,
                     10, (Color){ 235, 210, 140, 180 });
            if (demo_over) { // past the last night: the card stays
                int cwd = 560, chd = 170;
                int ex = (GetScreenWidth() - cwd) / 2;
                int ey = (GetScreenHeight() - chd) / 2 - 50;
                DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                              (Color){ 8, 10, 16, 150 });
                DrawRectangle(ex, ey, cwd, chd, (Color){ 14, 16, 24, 250 });
                DrawRectangleLines(ex, ey, cwd, chd, (Color){ 120, 140, 180, 255 });
                int emx = ex + cwd / 2;
                const char *e1 = "the demo week is over";
                const char *e2 = DEMO_END_LINE;
                const char *e3 = "wishlist First Light for the rest of the year";
                const char *e4 = "(reset a slot from the main menu to replay the week)";
                DrawText(e1, emx - MeasureText(e1, 12) / 2, ey + 26, 12,
                         (Color){ 150, 158, 175, 255 });
                DrawText(e2, emx - MeasureText(e2, 16) / 2, ey + 56, 16, RAYWHITE);
                DrawText(e3, emx - MeasureText(e3, 12) / 2, ey + 92, 12,
                         (Color){ 235, 210, 140, 255 });
                DrawText(e4, emx - MeasureText(e4, 10) / 2, ey + 124, 10,
                         (Color){ 130, 140, 160, 255 });
            }
#endif
            EndDrawing();

            // ---------- act ----------
            if (do_journal) {
                journal_from = SCR_CALENDAR;
                screen = SCR_JOURNAL;
                continue;
            }
            if (do_shop) { screen = SCR_SHOP; shop_sel = 0; continue; }
            if (do_quit) { save_commit(&sv, save_path, mar.active); screen = SCR_MENU; continue; }
            if (do_observe) {
                if (sel > 0 && !skip_confirm) {
                    skip_confirm = true;
                } else {
                    sv.today += sel;          // skipped nights are gone
                    sel = 0;
                    skip_confirm = false;
                    long night = sv.today;
                    wx = weather_for_night(night, sv.world_seed);
                    events_weather_insurance(night, &wx);
                    if (sv.last_night == 0) weather_insure_first_night(&wx);
                    const Dso *sp0 = special_for_night(night, sv.world_seed, cat, cfg);
                    journal.special_id[0] = 0;
                    if (sp0)
                        snprintf(journal.special_id, sizeof journal.special_id,
                                 "%s", sp0->id);
                    journal.marathon = events_marathon_night(night);
                    session_bortle = (float)cfg->home_bortle;
                    session_scopes = sv.owned_scopes;
                    met_seen = 0;
                    if (observe_mode == 1) {
                        sv.rp_spent += cfg->darksite_cost_rp; // fuel money (13.5)
                        session_bortle = (float)cfg->darksite_bortle;
                        static const char *ds_who[3] = { // the trip has company (14.B2)
                            "M. Veltri brought the coffee.",
                            "E. Walsh called the horizon clear.",
                            "P. Suzuki is already on doubles.",
                        };
                        snprintf(toast, sizeof toast,
                                 "dark-site trip -%d RP: Bortle %d skies. %s",
                                 cfg->darksite_cost_rp, cfg->darksite_bortle,
                                 ds_who[fl_hash2((unsigned)night,
                                                 sv.world_seed ^ 0xDA12u) % 3]);
                        toast_t = 5;
                    }
                    if (sv.club_booked_night == night) { // booked night (13.5)
                        sv.club_booked_night = 0;
                        session_scopes |= optics_club_mask();
                        if (wx.cloud >= 0.6f) {
                            sv.club_voucher = 1;
                            snprintf(toast, sizeof toast,
                                     "clouded out at the club - rain-check "
                                     "voucher for your next booking");
                        } else {
                            static const char *keyhold[3] = { // 14.B2
                                "R. Chen", "E. Walsh", "D. Okafor" };
                            snprintf(toast, sizeof toast,
                                     "club night - %s left the key out. "
                                     "the big scopes are in the switcher (T)",
                                     keyhold[fl_hash2((unsigned)night,
                                                      sv.world_seed ^ 0xC10Eu) % 3]);
                        }
                        toast_t = 7;
                    }
                    if (journal.marathon && toast_t <= 0) {
                        snprintf(toast, sizeof toast,
                                 "MESSIER MARATHON - every Messier pays "
                                 "double tonight. all 110 are up there");
                        toast_t = 7;
                    }
                    double noon = night + 0.17; // ~local noon in JD terms
                    double sunset = sun_cross(noon, noon + 0.5, -0.5, cfg);
                    night_end = sun_cross(night + 0.6, night + 1.1, -5.0, cfg);
                    // arrival time (13.2): sunset-15min, or a late start —
                    // clamped inside [sunset-15min, night_end]
                    static const double ARRIVE_HRS[4] = { 0, 10.0, 13.0, 16.0 };
                    jd = arrive_opt == 0 ? sunset - 15.0 / 1440.0
                                         : noon + ARRIVE_HRS[arrive_opt] / 24.0;
                    if (jd < sunset - 15.0 / 1440.0) jd = sunset - 15.0 / 1440.0;
                    if (jd > night_end) jd = night_end;
                    chart_speed = cfg->time_scale_chart;
                    in_eyepiece = false;
                    goto_open = false;
                    goto_synced = false;
                    paused = false;
                    endnight_arm = 0;
                    wow_t = 0;
                    flight_t = 0;
                    if (sv.mount_level >= 1) {
                        // sloppy starting alignment; the mini-game tightens it
                        unsigned hs = fl_hash2((unsigned)night, sv.world_seed);
                        al_x = 0.5 + (hs >> 8 & 0xFF) / 255.0 * 1.2;
                        al_y = ((hs >> 20 & 0xFF) / 255.0 - 0.5) * 2.0;
                        mnt.polar_error_deg = sqrt(al_x * al_x + al_y * al_y);
                        screen = SCR_ALIGN;
                    } else {
                        screen = SCR_SESSION;
                    }
                }
            }

        } else if (screen == SCR_ALIGN) {
            // Polar alignment mini-game: put Polaris where it belongs.
            double lst = astro_lst_deg(jd, cfg->longitude);
            double ang = (lst - POLARIS_RA) * 3.14159265 / 180.0;
            double px_ = POLARIS_OFF * cos(ang), py_ = POLARIS_OFF * sin(ang);
            bool have_ps = ACC_HAS(sv.owned_acc, ACC_POLAR_SCOPE);

            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 10, 12, 16, 255 });
            int cx = (GetScreenWidth() - 240) / 2, cy = GetScreenHeight() / 2 + 10;
            float R = 270, sc_ = R / 2.2f; // view spans +/-2.2 deg
            DrawText("POLAR ALIGNMENT", 24, 20, 20, RAYWHITE);
            DrawText("Adjust the mount's alt/az bolts until Polaris sits in the right spot.",
                     24, 46, 12, (Color){ 150, 158, 175, 255 });
            DrawText(have_ps ? "The ring sits off the crosshair on purpose: Polaris circles"
                             : "Without a polar scope you can only guess by centering Polaris (~0.7 deg off).",
                     24, 62, 12, (Color){ 150, 158, 175, 255 });
            if (have_ps)
                DrawText("the true pole 0.74 deg away. Dot in ring = crosshair on the pole.",
                         24, 78, 12, (Color){ 150, 158, 175, 255 });
            DrawCircle(cx, cy, R, (Color){ 6, 8, 12, 255 });
            DrawCircleLines(cx, cy, R, (Color){ 60, 66, 80, 255 });
            DrawLine(cx - 14, cy, cx + 14, cy, (Color){ 120, 60, 60, 200 });
            DrawLine(cx, cy - 14, cx, cy + 14, (Color){ 120, 60, 60, 200 });
            if (have_ps) {
                // engraved reticle: the circle Polaris rides when aligned.
                // The target ring sits ON this circle — deliberately NOT at
                // the crosshair, because the pole is not Polaris.
                DrawCircleLines(cx, cy, (float)(POLARIS_OFF * sc_),
                                (Color){ 90, 50, 45, 160 });
                // faint marker: where the true pole currently points
                float gpx = (float)(-al_x * sc_), gpy = (float)(-al_y * sc_);
                if (gpx * gpx + gpy * gpy < R * R * 0.9f) {
                    DrawLine(cx + (int)gpx - 5, cy - (int)gpy,
                             cx + (int)gpx + 5, cy - (int)gpy, (Color){ 80, 110, 80, 140 });
                    DrawLine(cx + (int)gpx, cy - (int)gpy - 5,
                             cx + (int)gpx, cy - (int)gpy + 5, (Color){ 80, 110, 80, 140 });
                    DrawText("true pole", cx + (int)gpx + 8, cy - (int)gpy + 6, 10,
                             (Color){ 80, 110, 80, 160 });
                }
            }
            // a few dim background stars for feel
            for (int k = 0; k < 24; k++) {
                unsigned hs = (unsigned)k * 2654435761u + 7u;
                hs ^= hs >> 15; hs *= 0x846ca68bu;
                float sx = ((hs >> 8 & 0xFFF) / 4095.0f - 0.5f) * 2 * R;
                float sy = ((hs >> 20 & 0xFFF) / 4095.0f - 0.5f) * 2 * R;
                if (sx * sx + sy * sy < R * R * 0.92f)
                    DrawCircle(cx + (int)sx, cy + (int)sy, 1.0f, (Color){ 90, 95, 105, 160 });
            }
            // Polaris: pole sits at (-al) from center; Polaris rides its circle
            float pol_x = (float)((-al_x + px_) * sc_);
            float pol_y = (float)((-al_y + py_) * sc_);
            if (pol_x * pol_x + pol_y * pol_y < R * R)
                DrawCircle(cx + (int)pol_x, cy - (int)pol_y, 4.0f, RAYWHITE);
            if (have_ps) { // target ring where Polaris should sit
                float tx = (float)(px_ * sc_), ty2 = (float)(py_ * sc_);
                DrawCircleLines(cx + (int)tx, cy - (int)ty2, 9, (Color){ 220, 90, 70, 220 });
            }
            // bolts (hold)
            double rate = 0.25 * GetFrameTime();
            float bx2 = (float)(GetScreenWidth() - 220), by2 = 120;
            DrawText("azimuth bolt", (int)bx2, (int)by2 - 18, 10, (Color){ 130, 140, 160, 255 });
            if (ui_button_held((Rectangle){ bx2, by2, 60, 34 }, "left")) al_x -= rate;
            if (ui_button_held((Rectangle){ bx2 + 66, by2, 60, 34 }, "right")) al_x += rate;
            DrawText("altitude bolt", (int)bx2, (int)by2 + 48, 10, (Color){ 130, 140, 160, 255 });
            if (ui_button_held((Rectangle){ bx2, by2 + 62, 60, 34 }, "up")) al_y += rate;
            if (ui_button_held((Rectangle){ bx2 + 66, by2 + 62, 60, 34 }, "down")) al_y -= rate;

            double err = sqrt(al_x * al_x + al_y * al_y);
            const char *qual = err < 0.15 ? "excellent" : err < 0.4 ? "good"
                              : err < 0.9 ? "fair" : "poor";
            if (have_ps)
                DrawText(TextFormat("axis error: %.2f deg (%s)", err, qual),
                         (int)bx2, (int)by2 + 120, 12, RAYWHITE);
            else
                DrawText(TextFormat("feels %s", qual), (int)bx2, (int)by2 + 120, 12, RAYWHITE);
            DrawText(TextFormat("tracking drift ~%.1f'/min", err * 3.0),
                     (int)bx2, (int)by2 + 138, 10, (Color){ 150, 158, 175, 255 });

            bool accept = ui_button((Rectangle){ bx2, (float)GetScreenHeight() - 100, 126, 34 }, "Accept");
            bool skipal = ui_button((Rectangle){ bx2, (float)GetScreenHeight() - 58, 126, 30 }, "Skip (sloppy)");
            EndDrawing();
            if (accept || skipal || IsKeyPressed(KEY_ENTER) || env_goto) {
                mnt.polar_error_deg = err;
                mount_set_mode(&mnt, sv.mount_level >= 2 ? MOUNT_EQ_TRACK : MOUNT_EQ);
                screen = SCR_SESSION;
            }

        } else if (screen == SCR_SESSION) {
            mount_update(&mnt, jd, cfg->longitude, cfg->latitude);

            if (sess_night != sv.today || sess_slot != slot) {
                // first frame of tonight's session: fix the dark window,
                // moonrise, and the ledger snapshots the dawn summary diffs
                sess_night = sv.today;
                sess_slot = slot;
                double noon2 = sv.today + 0.17;
                sess_dark0 = sun_cross(noon2, noon2 + 0.6, -18.0, cfg);
                sess_dark1 = sun_cross(sess_dark0 + 0.02, sv.today + 1.1, -18.0, cfg);
                double mid = (sess_dark0 + sess_dark1) * 0.5, mra, mdec, malt, maz;
                astro_sun_radec(mid, &mra, &mdec);
                astro_altaz_from_j2000(mid, cfg->longitude, cfg->latitude,
                                       mra, mdec, &malt, &maz);
                if (malt > -18.0) sess_dark0 = sess_dark1 = 0; // no astro dark
                sess_moonrise = moon_rise_time(jd, night_end, cfg);
                sess_nlog0 = journal.nlogged;
                sess_learn0 = 0;
                for (int ci = 0; ci < cat->ncons && ci < 128; ci++)
                    if (con_learned[ci]) sess_learn0++;
                sess_csv0 = 0;
                FILE *cf = fopen(obs_path, "rb");
                if (cf) {
                    fseek(cf, 0, SEEK_END);
                    sess_csv0 = ftell(cf);
                    fclose(cf);
                }
                // tonight's incident card (SPEC 14 B6) + Jupiter event window
                // and libration picks (14 C2) — all deterministic per night
                inc = incident_for_night(sv.today, sv.world_seed, &wx,
                                         observe_mode == 0, sv.mount_level,
                                         sv.owned_acc);
                inc_toasted = sat_shown = false;
                sat_t = 0;
                sum_incident[0] = 0;
                jev_what[0] = 0;
                jev_t0 = jev_t1 = 0;
                jev_paid = false;
                events_jupiter_on_night(sv.today, cfg->longitude, cfg->latitude,
                                        jev_what, sizeof jev_what, NULL,
                                        &jev_t0, &jev_t1);
                journal.nlibration = events_libration_features(
                    sv.today, journal.libration_ids, 3);
                // test hooks (screenshot rigs; same spirit as AUTOSESSION)
                if (getenv("STARGAZER_JUMP_H")) // jump N hours into the night
                    jd += atof(getenv("STARGAZER_JUMP_H")) / 24.0;
                if (getenv("STARGAZER_EYEPIECE")) in_eyepiece = true;
                if (getenv("STARGAZER_PAUSE")) paused = true;
                if (getenv("STARGAZER_SCOPE")) { // force a scope by index
                    int fsc = atoi(getenv("STARGAZER_SCOPE"));
                    if (fsc >= 0 && fsc < OPTICS_NSCOPES &&
                        (session_scopes >> fsc & 1u)) {
                        scope_i = fsc;
                        gear.scope = &OPTICS_SCOPES[scope_i];
                    }
                }
                if (getenv("STARGAZER_FLIGHT")) { // banner render check
                    flight_t = 4.0f;
                    snprintf(flight_scope, sizeof flight_scope, "%s",
                             getenv("STARGAZER_FLIGHT"));
                }
                const char *aim = getenv("STARGAZER_AIM");
                if (aim) { // aim the tube at a solar-system body by name
                    const SolarBody *ab = solarsys_get(jd);
                    for (int i = 0; i < SOLAR_NBODIES; i++)
                        if (!strcmp(ab[i].name, aim)) {
                            double aalt, aaz;
                            astro_altaz_from_j2000(jd, cfg->longitude,
                                                   cfg->latitude, ab[i].ra,
                                                   ab[i].dec, &aalt, &aaz);
                            mount_reddot_point(&mnt, aaz, aalt, 0, 1u);
                            break;
                        }
                }
            }

            // one ESC ladder: close the dialog, leave the eyepiece, then
            // (marathon) the abandon prompt — one meaning per press
            if (IsKeyPressed(KEY_ESCAPE)) {
                if (goto_open) goto_open = false;
                else if (in_eyepiece) in_eyepiece = false;
                else if (mar.active) mar_confirm = !mar_confirm;
            }
            if (IsKeyPressed(KEY_TAB)) {
                in_eyepiece = !in_eyepiece;
                goto_open = false; // the dialog never survives a view switch
            }
            // every gear/speed hotkey is gated on the GoTo dialog, so
            // typing a target name ("mars") never switches equipment
            int gdir = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)
                           ? -1 : 1;
            // mouse wheel at the eyepiece = the focuser knob (you focus
            // constantly, you swap glass rarely); shift+wheel changes power
            float ewheel = in_eyepiece && !goto_open && !eps.sketch_open
                               ? GetMouseWheelMove() : 0;
            if (!goto_open && IsKeyPressed(KEY_H)) help_open = !help_open;
            bool swap_ep = !goto_open && IsKeyPressed(KEY_E);
            if (ewheel != 0 && gdir < 0) swap_ep = true;
            if (swap_ep) {
                int d = ewheel != 0 ? (ewheel > 0 ? 1 : -1) : gdir;
                ep_i = next_owned(sv.owned_eps, ep_i, OPTICS_NEYEPIECES, d);
                gear.ep = &OPTICS_EYEPIECES[ep_i];
                eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
            }
            if (ewheel != 0 && gdir > 0) { // wheel: rack the focuser
                eps.focus_pos += ewheel > 0 ? 0.03f : -0.03f;
                if (eps.focus_pos < 0) eps.focus_pos = 0;
                if (eps.focus_pos > 1) eps.focus_pos = 1;
                audio_focus_tick();
            }
            if (!goto_open && IsKeyPressed(KEY_T)) {
                scope_i = next_owned(session_scopes, scope_i, OPTICS_NSCOPES,
                                     gdir);
                gear.scope = &OPTICS_SCOPES[scope_i];
                eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
            }
            if (!goto_open && IsKeyPressed(KEY_F)) {
                gear.filter = (FilterId)next_owned(sv.owned_filters, gear.filter,
                                                   FILT_COUNT, gdir);
            }
            if (!goto_open && IsKeyPressed(KEY_G) && sv.mount_level >= 3 &&
                !in_eyepiece) {
                goto_open = true;
                while (GetCharPressed() > 0) {} // the G must not type itself
            }
            { // club scopes come with a person (14.B2): once per scope a
              // night, whoever checked you out on it gets a name.
                static long club_ck_night = -1;
                static unsigned club_ck_mask = 0;
                if (club_ck_night != sv.today) {
                    club_ck_night = sv.today;
                    club_ck_mask = 0;
                }
                if (gear.scope->club && !(club_ck_mask >> scope_i & 1u) &&
                    toast_t <= 0) {
                    club_ck_mask |= 1u << scope_i;
                    const ClubMember *m =
                        &CLUB_ROSTER[fl_hash2((unsigned)scope_i,
                                              sv.world_seed ^ 0xC10Cu) % CLUB_N];
                    const char *nm = gear.scope->name; // drop the "Club " prefix
                    if (!strncmp(nm, "Club ", 5)) nm += 5;
                    snprintf(toast, sizeof toast,
                             "%s checked you out on the %s.", m->name, nm);
                    toast_t = 5;
                }
            }
            if (!goto_open && IsKeyPressed(KEY_M) && sv.mount_level > 0)
                mount_set_mode(&mnt, next_mount_mode(mnt.mode, sv.mount_level));
            // pause (14.A5): time stops, the telescope doesn't
            if (IsKeyPressed(KEY_SPACE) && !goto_open) paused = !paused;

            double speed;
            if (in_eyepiece) {
                speed = cfg->time_scale_eyepiece;
            } else {
                // chart time never runs slower than the floor (SPEC 13.3)
                if (!goto_open && IsKeyPressed(KEY_ONE))
                    chart_speed = cfg->time_scale_chart_min;
                if (!goto_open && IsKeyPressed(KEY_TWO))
                    chart_speed = cfg->time_scale_chart;
                if (!goto_open && IsKeyPressed(KEY_THREE)) chart_speed = 600.0;
                if (chart_speed < cfg->time_scale_chart_min)
                    chart_speed = cfg->time_scale_chart_min;
                speed = chart_speed;
            }
            double sim_dt = paused ? 0 : GetFrameTime() * speed;
            jd += sim_dt / 86400.0;

            double sun_ra, sun_dec, sun_alt, sun_az;
            astro_sun_radec(jd, &sun_ra, &sun_dec);
            astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                   sun_ra, sun_dec, &sun_alt, &sun_az);
            const SolarBody *sol0 = solarsys_get(jd);
            double moon_alt, moon_az;
            astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                   sol0[0].ra, sol0[0].dec, &moon_alt, &moon_az);
            float cloud_now = weather_cloud_at(&wx, sv.today, sv.world_seed, jd);
            static float cloud_prev = 0;
            // don't stomp an active toast (e.g. the rain-check voucher note)
            if (cloud_prev <= 0.5f && cloud_now > 0.5f && toast_t <= 0) {
                snprintf(toast, sizeof toast, "clouds rolling in...");
                toast_t = 5;
            } else if (cloud_prev > 0.5f && cloud_now <= 0.5f && cloud_prev > 0) {
                snprintf(toast, sizeof toast, "clearing up - back to it");
                toast_t = 5;
            }
            cloud_prev = cloud_now;
            float seeing_now = weather_seeing_at(&wx, sv.today, sv.world_seed, jd);
            static long settle_toast_night = -1;
            if (settle_toast_night != sv.today && toast_t <= 0
                && jd > sv.today + 0.67
                && seeing_now < wx.seeing_arcsec - 0.45f) {
                settle_toast_night = sv.today;
                snprintf(toast, sizeof toast,
                         "the air is settling - steady seeing. "
                         "a good hour for planets and doubles");
                toast_t = 5;
            }
            // ---- incident deck (SPEC 14 B6): the night develops a texture.
            // Onset toast once (the satellite announces itself only when the
            // streak actually crosses the field, below); effects per frame.
            if (inc.kind != INC_NONE && !inc_toasted && jd >= inc.onset_jd) {
                inc_toasted = true;
                if (inc.kind != INC_SATELLITE) {
                    snprintf(toast, sizeof toast, "%s", incident_toast(&inc));
                    toast_t = 6;
                }
            }
            incident_apply(&inc, jd, &inow);
            // battery sag doubles the drive's drift; manual modes unaffected
            mnt.drift_mult = cfg->drift_multiplier *
                             (mnt.mode == MOUNT_EQ_TRACK ? inow.drift_mult : 1.0f);
            Optics optics = optics_derive(&gear, cfg->realistic_orientation);

            // ---- guaranteed first wow (14.B4): the first time the Moon or a
            // bright planet sits centered in the eyepiece, hold the moment —
            // a ~2 s settle (the air steadies) and one understated line.
            if (in_eyepiece && wow_t <= 0 && !scope_is_eye(gear.scope) &&
                (!sv.wow_moon || !sv.wow_planet)) {
                static const int WOWP[3] = { 2, 4, 5 }; // Venus, Jupiter, Saturn
                double d2r = 3.14159265358979 / 180.0;
                for (int wi = -1; wi < 3 && wow_t <= 0; wi++) {
                    bool is_moon = wi < 0;
                    if (is_moon ? sv.wow_moon != 0 : sv.wow_planet != 0)
                        continue;
                    const SolarBody *b = &sol0[is_moon ? 0 : WOWP[wi]];
                    double balt, baz;
                    astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                           b->ra, b->dec, &balt, &baz);
                    // Venus gets the router's low-twilight bar (mag -4 is
                    // unmistakable at 10 deg); the gas giants need darkness
                    if (balt < (is_moon ? 2.0 : (wi == 0 ? 10.0 : 20.0)))
                        continue;
                    double csep = sin(balt * d2r) * sin(mnt.aim_alt * d2r)
                                + cos(balt * d2r) * cos(mnt.aim_alt * d2r)
                                  * cos((baz - mnt.aim_az) * d2r);
                    double sep = acos(csep > 1 ? 1 : csep) / d2r;
                    if (sep > optics.tfov_deg * 0.22) continue; // well centered
                    wow_t = 6.0f; // 2 s settle + ~4 s for the line
                    snprintf(wow_line, sizeof wow_line, "%s",
                             !is_moon && WOWP[wi] == 5
                                 ? "the rings. everyone remembers this one."
                                 : "there it is.");
                    if (is_moon) sv.wow_moon = 1; else sv.wow_planet = 1;
                    save_commit(&sv, save_path, mar.active);
                    audio_wow();
                }
            }
            if (wow_t > 0) {
                wow_t -= GetFrameTime();
                if (wow_t > 4.0f) { // settle phase: the air steadies for a breath
                    float u = (6.0f - wow_t) / 2.0f;
                    seeing_now *= 1.0f - 0.72f * sinf(3.14159265f * u);
                }
            }

            { // ambience mixer (SPEC 14 B3): the night tells you about itself.
              // Wind tracks seeing (worse = windier), crickets track the
              // season and go quiet under thickening cloud, the home site
              // keeps a faint mains hum and the occasional neighbor's dog;
              // dark-site nights are windier and owl country instead.
                int ay, am, ad, ah2, am2, as2;
                astro_jd_to_civil(jd, &ay, &am, &ad, &ah2, &am2, &as2);
                static const float CRICK_SEASON[12] = {
                    0.02f, 0.03f, 0.10f, 0.35f, 0.70f, 0.95f,
                    1.00f, 0.95f, 0.75f, 0.40f, 0.10f, 0.03f
                };
                float crick = CRICK_SEASON[(am - 1) % 12];
                if (cloud_now > 0.45f) // they mind the damp before we do
                    crick *= fmaxf(0.0f, 1.0f - (cloud_now - 0.45f) / 0.15f);
                float wind = (seeing_now - 1.2f) / 3.0f; // 1.2" calm .. 4.2" boil
                if (wind < 0.15f) wind = 0.15f;
                if (wind > 1.0f) wind = 1.0f;
                bool dark_site = session_bortle <= 2.5f;
                if (dark_site) wind = fminf(1.0f, wind + 0.25f); // open field
                audio_ambience(wind, crick,
                               observe_mode == 0 ? 0.5f : 0.0f,  // mains hum
                               dark_site ? 1.0f : 0.25f,         // owls
                               observe_mode == 0 ? 1.0f : 0.0f); // the dog
            }
            SkyState sky = {
                .sun_alt_deg = sun_alt,
                .bortle = session_bortle,
                .seeing_arcsec = seeing_now,
                .transparency = wx.transparency * (1.0f - cloud_now * 0.6f),
                .dso_vis_offset = (float)cfg->dso_vis_offset,
                .moon_alt_deg = (float)moon_alt,
                .moon_illum = sol0[0].illum,
                // chair steadiness, minus tonight's incident (dew/headlights)
                .limit_bonus_mag = (ACC_HAS(sv.owned_acc, ACC_CHAIR) ? 0.2f : 0)
                                   - inow.lim_penalty_mag,
            };

            bool over = jd >= night_end;
            if (autoend && frame > 12) over = true;

            BeginDrawing();
            if (in_eyepiece) {
                EyepieceActions act;
                long ep_got =
                    eyepiece_frame(&eps, cat, cfg, &sky, &mnt, &gear, &journal, jd,
                                   sim_dt, sv.owned_eps, sv.owned_filters,
                                   sv.rp_spent, sv.mount_level >= 3, sv.owned_acc, &act);
                // Teach the spotting layer once (14 A1): the first time a
                // detail of the tracked target is genuinely perceivable,
                // Steffes says how noting works. One-shot, persisted.
                if (!sv.taught_spotting && teach_t <= 0)
                    for (int k = 0; k < eps.det_n; k++)
                        if (eps.det[k].perceivable && !eps.det[k].noted) {
                            sv.taught_spotting = 1;
                            save_commit(&sv, save_path, mar.active);
                            teach_t = 12.0f;
                            break;
                        }
                // FIRST LIGHT (14.B4): a log just landed — if this scope has
                // never logged before, that row is its first. Derived from
                // the ledger itself (programs.c owns the achievement; this is
                // only the moment).
                if (ep_got > 0 && !scope_is_eye(gear.scope) && !mar.active) {
                    int nrows = 0;
                    FILE *ff = fopen(obs_path, "r");
                    if (ff) {
                        char ln2[256];
                        while (fgets(ln2, sizeof ln2, ff) && nrows < 2) {
                            char sc2[64];
                            if (sscanf(ln2, "%*[^,],%*[^,],%*[^,],%63[^,\n]",
                                       sc2) == 1 &&
                                !strcmp(sc2, gear.scope->name))
                                nrows++;
                        }
                        fclose(ff);
                    }
                    if (nrows == 1) {
                        flight_t = 4.0f;
                        snprintf(flight_scope, sizeof flight_scope, "%s",
                                 gear.scope->name);
                        audio_sting_firstlight();
                    }
                }
                // Jupiter event bonus (SPEC 14 C2): logging Jupiter inside a
                // GRS-transit / Galilean-limb window pays +50% as a separate
                // award row — once a night, never stacking with the special.
                if (ep_got > 0 && jev_t1 > 0 && !jev_paid && !mar.active
                    && jd >= jev_t0 && jd <= jev_t1
                    && strcmp(journal.special_id, "Jupiter")) {
                    // the frame that logged it tells us the id directly
                    if (!strcmp(act.logged_id, "Jupiter")) {
                        char jid[16];
                        snprintf(jid, sizeof jid, "jev-%ld", sv.today);
                        long jb = ep_got / 2;
                        if (jb < 5) jb = 5;
                        if (journal_award(&journal, jd, jid, jb,
                                          "jupiter event") > 0) {
                            jev_paid = true;
                            snprintf(toast, sizeof toast,
                                     "%s - +%ld RP event bonus", jev_what, jb);
                            toast_t = 5;
                        }
                    }
                }
                { // incident overlays (SPEC 14 B6), over the view circle
                    int vW = GetScreenWidth(), vH = GetScreenHeight();
                    float ecx = (vW - 250) / 2.0f, ecy = vH / 2.0f;
                    float eR = (ecx < ecy ? ecx : ecy) - 18.0f;
                    if (inow.bloom) { // dewed optics: a soft milky bloom
                        float p = inow.lim_penalty_mag / 0.8f;
                        if (p > 1) p = 1;
                        DrawCircleGradient((int)ecx, (int)ecy, eR,
                                           (Color){ 185, 200, 215,
                                                    (unsigned char)(16 * p) },
                                           (Color){ 185, 200, 215,
                                                    (unsigned char)(66 * p) });
                    }
                    // the satellite crosses once, only if you're at the glass
                    if (inow.sat_window && !sat_shown) {
                        sat_shown = true;
                        sat_t = 8.0f; // real-time seconds across the field
                        snprintf(toast, sizeof toast, "%s",
                                 incident_toast(&inc));
                        toast_t = 4;
                    }
                    if (sat_t > 0) {
                        sat_t -= GetFrameTime();
                        unsigned sh2 = fl_hash2((unsigned)sv.today,
                                                sv.world_seed ^ 0x5A7u);
                        float th = (sh2 & 0xFF) / 255.0f * 6.28318f;
                        float off = ((sh2 >> 8 & 0xFF) / 255.0f - 0.5f)
                                    * 0.8f * eR;
                        float dxs = cosf(th), dys = sinf(th);
                        float mx2 = ecx - dys * off, my2 = ecy + dxs * off;
                        float half = sqrtf(fmaxf(0.0f, eR * eR - off * off));
                        float us = 1.0f - sat_t / 8.0f;
                        for (int k2 = 0; k2 < 6; k2++) { // point + fading trail
                            float ub = us - k2 * 0.014f;
                            if (ub < 0) break;
                            float bx3 = mx2 + dxs * (ub * 2 - 1) * half;
                            float by3 = my2 + dys * (ub * 2 - 1) * half;
                            DrawCircle((int)bx3, (int)by3, k2 ? 1.3f : 2.2f,
                                       (Color){ 235, 240, 250,
                                                (unsigned char)(230 - k2 * 36) });
                        }
                    }
                }
                // the first-wow line, under the view circle, understated
                if (teach_t > 0) { // the logbook's one lesson, in his hand
                    teach_t -= GetFrameTime();
                    float a = teach_t > 11.0f ? (12.0f - teach_t)
                            : teach_t < 1.5f ? teach_t / 1.5f : 1.0f;
                    static const char *TL[3] = {
                        "there's more in there than you've seen.",
                        "don't look straight at it - let your eye drift aside,",
                        "hold still, and note what flickers.  - " MENTOR_NAME,
                    };
                    int vw = GetScreenWidth() - 250;
                    int ly = GetScreenHeight() - 118;
                    for (int li = 0; li < 3; li++) {
                        int tw4 = MeasureText(TL[li], 14);
                        DrawText(TL[li], (vw - tw4) / 2, ly + li * 18, 14,
                                 (Color){ 196, 202, 184,
                                          (unsigned char)(a * 200) });
                    }
                }
                if (wow_t > 0 && wow_t < 4.5f && wow_line[0]) {
                    float a = wow_t > 4.0f ? (4.5f - wow_t) * 2.0f
                            : wow_t < 1.0f ? wow_t : 1.0f;
                    int vw = GetScreenWidth() - 250; // view area sans rail
                    int tw3 = MeasureText(wow_line, 16);
                    DrawText(wow_line, (vw - tw3) / 2,
                             GetScreenHeight() - 64, 16,
                             (Color){ 205, 210, 220, (unsigned char)(a * 210) });
                }
                if (act.select_ep >= 0) {
                    ep_i = act.select_ep;
                    gear.ep = &OPTICS_EYEPIECES[ep_i];
                    eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
                }
                if (act.select_filter >= 0) gear.filter = (FilterId)act.select_filter;
                if (act.cycle_scope) {
                    scope_i = next_owned(session_scopes, scope_i, OPTICS_NSCOPES,
                                         act.cycle_scope);
                    gear.scope = &OPTICS_SCOPES[scope_i];
                    eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
                }
                if (act.to_chart) in_eyepiece = false;

                // tonight's plan, glanceable while observing (under the finder)
                if (sv.targets[0]) {
                    int py2 = 258;
                    DrawText("PLAN", 16, py2 - 14, 10, (Color){ 150, 158, 175, 255 });
                    char tmp2[256];
                    snprintf(tmp2, sizeof tmp2, "%s", sv.targets);
                    int prow = 0;
                    for (char *tok = strtok(tmp2, ","); tok && prow < 10;
                         tok = strtok(NULL, ",")) {
                        const Dso *td = NULL;
                        for (int i2 = 0; i2 < cat->ndsos && !td; i2++)
                            if (!strcmp(cat->dsos[i2].id, tok)) td = &cat->dsos[i2];
                        for (int i2 = 0; i2 < cat->ndbls && !td; i2++)
                            if (!strcmp(cat->dbl_dsos[i2].id, tok))
                                td = &cat->dbl_dsos[i2];
                        if (!td) continue;
                        double talt, taz;
                        astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                               td->ra, td->dec, &talt, &taz);
                        bool got = journal_ever_logged(&journal, td->id);
                        Color rc = got ? (Color){ 110, 170, 110, 255 }
                                 : talt > 20 ? (Color){ 190, 210, 190, 255 }
                                 : talt > 0 ? (Color){ 200, 190, 150, 255 }
                                            : (Color){ 120, 116, 120, 255 };
                        DrawText(TextFormat("%s %s", got ? "*" : " ", td->id),
                                 16, py2 + prow * 15, 10, rc);
                        DrawText(talt > 0 ? TextFormat("%.0f", talt) : "set",
                                 118, py2 + prow * 15, 10, rc);
                        prow++;
                    }
                }
                if (act.sync_clicked) {
                    goto_synced = true;
                    snprintf(toast, sizeof toast, "GoTo synced - pointing tightened");
                    toast_t = 3;
                }
            } else {
                chart_handle_input(&chart, &mnt, cfg, jd, sv.owned_acc);
                int atlas = ACC_HAS(sv.owned_acc, ACC_FULL_ATLAS) ? 2
                            : ACC_HAS(sv.owned_acc, ACC_POCKET_ATLAS) ? 1 : 0;
                chart_draw(&chart, cat, cfg, jd, &mnt, &optics, con_learned,
                           &journal, atlas);
                ui_frame_start();
                // unlearned constellations invite you to trace them — but
                // only once their stars are actually out
                float nelm_now = sky_nelm(&sky);
                if (chart.show_conlines)
                    for (int ci = 0; ci < cat->ncons && ci < 128; ci++) {
                        if (con_learned[ci]) continue;
                        if (nelm_now < con_need[ci]) continue;
                        Vector2 sc;
                        if (!chart_project(&chart, cfg, jd, cat->cons[ci].v, &sc))
                            continue;
                        if (sc.y > GetScreenHeight() - 70) continue;
                        Rectangle qr = { sc.x - 9, sc.y - 9, 18, 18 };
                        bool hov = CheckCollisionPointRec(GetMousePosition(), qr);
                        DrawCircleV(sc, 8, hov ? (Color){ 80, 66, 40, 255 }
                                               : (Color){ 40, 40, 30, 200 });
                        DrawText("?", (int)sc.x - 3, (int)sc.y - 5, 10,
                                 (Color){ 235, 200, 120, hov ? 255 : 180 });
                        if (hov)
                            DrawText("trace this constellation", (int)sc.x + 12,
                                     (int)sc.y - 5, 10, (Color){ 235, 200, 120, 220 });
                        if (hov && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                            trace_con = ci;
                            trace_sel = -1;
                            trace_flash = 0;
                            trace_done_t = 0;
                            trace_build(cat, ci, tn_x, tn_y, tn_mag, &tn_n,
                                        ts_a, ts_b, ts_done, &ts_n);
                            trace_from = SCR_SESSION;
                            screen = SCR_TRACE;
                        }
                    }
                // bottom button bar
                float bx = 10, by = (float)GetScreenHeight() - 44;
                if (ui_button((Rectangle){ bx, by, 96, 34 }, "Eyepiece")) in_eyepiece = true;
                bx += 104;
                double spds[3] = { cfg->time_scale_chart_min,
                                   fmax(cfg->time_scale_chart,
                                        cfg->time_scale_chart_min), 600.0 };
                for (int i = 0; i < 3; i++) {
                    bool on = fabs(chart_speed - spds[i]) < 0.5;
                    if (ui_button((Rectangle){ bx, by, 52, 34 },
                                  TextFormat(on ? "[%.0fx]" : "%.0fx", spds[i])))
                        chart_speed = spds[i];
                    bx += 58;
                }
                bx += 10;
                if (ui_button((Rectangle){ bx, by, 170, 34 }, gear.scope->name)) {
                    scope_i = next_owned(session_scopes, scope_i, OPTICS_NSCOPES, 1);
                    gear.scope = &OPTICS_SCOPES[scope_i];
                    eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
                }
                bx += 178;
                if (ui_button((Rectangle){ bx, by, 150, 34 },
                              TextFormat("Mount: %s", mnt.mode == MOUNT_ALTAZ ? "alt-az"
                                         : mnt.mode == MOUNT_EQ ? "EQ" : "EQ+track"))
                    && sv.mount_level > 0)
                    mount_set_mode(&mnt, next_mount_mode(mnt.mode, sv.mount_level));
                bx += 158;
                if (sv.mount_level >= 3) {
                    if (ui_button((Rectangle){ bx, by, 64, 34 }, "GoTo"))
                        goto_open = !goto_open;
                    bx += 70;
                }
                if (!mar.active) { // marathon runs on an ephemeral journal
                    if (ui_button((Rectangle){ bx, by, 70, 34 }, "Journal")) {
                        // browse mid-night (14 C5): the clock keeps running
                        journal_from = SCR_SESSION;
                        screen = SCR_JOURNAL;
                    }
                    bx += 78;
                }
                chart_draw_toggles(&chart, bx, by + 4);
                // end-night confirmation (14.C5): first click arms, second
                // ends; the arm quietly lapses — matches skip-ahead's pattern
                if (endnight_arm > 0) endnight_arm -= GetFrameTime();
                if (ui_button((Rectangle){ (float)GetScreenWidth() - 110, by, 100, 34 },
                              endnight_arm > 0 ? "Sure?" : "End night")) {
                    if (endnight_arm > 0) over = true;
                    else endnight_arm = 3.0f;
                }
                if (endnight_arm > 0) {
                    const char *warn = "end the night? click again";
                    int ww = MeasureText(warn, 12);
                    hud_backdrop(GetScreenWidth() - 16 - ww, (int)by - 18, ww, 12);
                    DrawText(warn, GetScreenWidth() - 16 - ww, (int)by - 18, 12,
                             (Color){ 230, 150, 90, 255 });
                }

                // ---- tonight's plan: your picked targets, live ----
                // (hidden in marathon mode: the HUD strip is the plan)
                const Dso *spx = mar.active ? NULL
                    : special_for_night(sv.today, sv.world_seed, cat, cfg);
                if ((sv.targets[0] && !mar.active) || spx) {
                    static char plan_hl[16] = "";
                    static double plan_hl_at = -100;
                    char tmp2[256];
                    snprintf(tmp2, sizeof tmp2, "%s", sv.targets);
                    int prow = 0;
                    { // backdrop sized by a quick token count (14.C5)
                        int nrow = spx && !save_has_target(&sv, spx->id) ? 1 : 0;
                        for (const char *c2 = sv.targets; *c2; c2++)
                            if (*c2 == ',') nrow++;
                        if (sv.targets[0]) nrow++;
                        if (nrow > 10) nrow = 10;
                        hud_backdrop(12, 44, 200, 14 + nrow * 18);
                    }
                    DrawText("TONIGHT'S PLAN", 12, 44, 10, (Color){ 150, 158, 175, 255 });
                    for (char *tok = strtok(tmp2, ","); tok && prow < 10;
                         tok = strtok(NULL, ",")) {
                        const Dso *td = NULL;
                        for (int i2 = 0; i2 < cat->ndsos && !td; i2++)
                            if (!strcmp(cat->dsos[i2].id, tok)) td = &cat->dsos[i2];
                        for (int i2 = 0; i2 < cat->ndbls && !td; i2++)
                            if (!strcmp(cat->dbl_dsos[i2].id, tok)) td = &cat->dbl_dsos[i2];
                        if (!td) continue;
                        double talt, taz;
                        astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                               td->ra, td->dec, &talt, &taz);
                        Rectangle rr = { 10, (float)(58 + prow * 18), 148, 17 };
                        Color rc = talt > 20 ? (Color){ 190, 210, 190, 255 }
                                 : talt > 0 ? (Color){ 200, 190, 150, 255 }
                                            : (Color){ 120, 116, 120, 255 };
                        if (spx && !strcmp(td->id, spx->id))
                            rc = (Color){ 235, 210, 140, 255 }; // tonight's special
                        if (ui_row(rr, td->id,
                                   talt > 0 ? TextFormat("%.0f deg", talt) : "set",
                                   !strcmp(plan_hl, td->id), rc)) {
                            snprintf(plan_hl, sizeof plan_hl, "%s", td->id);
                            plan_hl_at = GetTime();
                            if (talt > 0) { // center the chart on it
                                chart.center_az = taz;
                                chart.center_alt = talt;
                            }
                        }
                        // locator ring: pulses for a few seconds, then fades
                        double hl_age = GetTime() - plan_hl_at;
                        if (!strcmp(plan_hl, td->id) && hl_age < 8.0) {
                            Vector2 ts2;
                            if (chart_project(&chart, cfg, jd, td->v, &ts2)) {
                                float pulse = 10 + 4 * sinf((float)GetTime() * 4);
                                float fade = hl_age < 6.0 ? 1.0f
                                           : (float)(1.0 - (hl_age - 6.0) / 2.0);
                                DrawCircleLines((int)ts2.x, (int)ts2.y, pulse,
                                                (Color){ 235, 210, 140,
                                                         (unsigned char)(230 * fade) });
                            }
                        }
                        prow++;
                    }
                    // the special rides along even when it wasn't planned
                    if (spx && !save_has_target(&sv, spx->id) && prow < 10) {
                        double talt, taz;
                        astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                               spx->ra, spx->dec, &talt, &taz);
                        Rectangle rr = { 10, (float)(58 + prow * 18), 148, 17 };
                        if (ui_row(rr, spx->id,
                                   TextFormat("x%.1f", cfg->special_mult),
                                   !strcmp(plan_hl, spx->id),
                                   (Color){ 235, 210, 140, 255 })) {
                            snprintf(plan_hl, sizeof plan_hl, "%s", spx->id);
                            plan_hl_at = GetTime();
                            // lunar features live on the Moon, not at ra/dec
                            if (talt > 0 && strcmp(spx->type, "LUN")) {
                                chart.center_az = taz;
                                chart.center_alt = talt;
                            }
                        }
                        DrawText("special", 162, 58 + prow * 18 + 4, 10,
                                 (Color){ 235, 210, 140, 200 });
                    }
                }

                // ---- sky events (naked-eye, chart view only) ----
                const Shower *shw = events_active_shower(jd);
                if (shw && sun_alt < -9) {
                    // ZHR is per sim-hour; scale by time compression
                    double prob = shw->zhr / 3600.0 * speed * GetFrameTime();
                    unsigned rh = fl_hash2(fl_jd_ticks(jd), 3u);
                    if ((rh & 0xFFFF) / 65535.0 < prob) {
                        met_az[met_slot] = (rh >> 16 & 0xFF) / 255.0f * 360.0f;
                        met_alt[met_slot] = 25.0f + (rh >> 24) / 255.0f * 50.0f;
                        met_born[met_slot] = GetTime();
                        met_slot = (met_slot + 1) % 6;
                        met_seen++;
                        if (met_seen == 8) {
                            long got = journal_award(&journal, jd, shw->name, 60, "naked eye");
                            snprintf(toast, sizeof toast,
                                     got ? "%s meteor shower logged  +60 RP"
                                         : "%s putting on a show", shw->name);
                            toast_t = 4;
                        }
                    }
                    float rvec[3];
                    astro_radec_to_vec(shw->ra, shw->dec, rvec);
                    Vector2 rsc;
                    bool rok = chart_project(&chart, cfg, jd, rvec, &rsc);
                    for (int mi2 = 0; mi2 < 6; mi2++) {
                        double age = GetTime() - met_born[mi2];
                        if (age > 0.45) continue;
                        float mv[3];
                        altaz_vec_j2000(jd, cfg, met_az[mi2], met_alt[mi2], mv);
                        Vector2 ms;
                        if (!chart_project(&chart, cfg, jd, mv, &ms)) continue;
                        Vector2 dir = { 0.7f, 0.7f };
                        if (rok) {
                            float ddx = ms.x - rsc.x, ddy = ms.y - rsc.y;
                            float dl = sqrtf(ddx * ddx + ddy * ddy);
                            if (dl > 1) { dir.x = ddx / dl; dir.y = ddy / dl; }
                        }
                        float fade = (float)(1.0 - age / 0.45);
                        DrawLineEx(ms,
                                   (Vector2){ ms.x + dir.x * 46, ms.y + dir.y * 46 },
                                   2.0f, (Color){ 255, 255, 245,
                                                  (unsigned char)(200 * fade) });
                    }
                }
                double iss_t0, iss_dur;
                float iss_az0, iss_sweep, iss_peak;
                if (events_iss_pass(sv.today, &iss_t0, &iss_dur, &iss_az0,
                                    &iss_sweep, &iss_peak) &&
                    jd >= iss_t0 && jd <= iss_t0 + iss_dur) {
                    double u = (jd - iss_t0) / iss_dur;
                    float iv[3];
                    altaz_vec_j2000(jd, cfg, iss_az0 + iss_sweep * u,
                                    iss_peak * sin(3.14159 * u), iv);
                    Vector2 is2;
                    if (chart_project(&chart, cfg, jd, iv, &is2)) {
                        DrawCircleV(is2, 3.5f, (Color){ 255, 250, 230, 255 });
                        DrawText("ISS", (int)is2.x + 7, (int)is2.y - 4, 10,
                                 (Color){ 230, 220, 180, 220 });
                        long got = journal_award(&journal, jd, "ISS", 40, "naked eye");
                        if (got) {
                            snprintf(toast, sizeof toast,
                                     "ISS pass logged  +40 RP");
                            toast_t = 4;
                        }
                    }
                }
                const Dso *cm = events_comet(jd);
                if (cm) {
                    Vector2 cs;
                    if (chart_project(&chart, cfg, jd, cm->v, &cs)) {
                        double sra2, sdec2;
                        astro_sun_radec(jd, &sra2, &sdec2);
                        float sv3[3];
                        astro_radec_to_vec(sra2, sdec2, sv3);
                        Vector2 ss2;
                        Vector2 tdir = { 0.7f, -0.7f };
                        if (chart_project(&chart, cfg, jd, sv3, &ss2)) {
                            float tdx = cs.x - ss2.x, tdy = cs.y - ss2.y;
                            float tl = sqrtf(tdx * tdx + tdy * tdy);
                            if (tl > 1) { tdir.x = tdx / tl; tdir.y = tdy / tl; }
                        }
                        DrawLineEx(cs, (Vector2){ cs.x + tdir.x * 26,
                                                  cs.y + tdir.y * 26 },
                                   3.0f, (Color){ 160, 220, 210, 90 });
                        DrawCircleV(cs, 4, (Color){ 190, 235, 225, 230 });
                        if (chart.show_labels)
                            DrawText(cm->id, (int)cs.x + 8, (int)cs.y + 4, 10,
                                     (Color){ 170, 220, 210, 230 });
                    }
                }
                {
                    const char *help = "right-click chart: aim red-dot finder"
                                       "  |  drag/wheel: pan/zoom  |  H: controls";
                    hud_backdrop(12, (int)by - 16, MeasureText(help, 10), 10);
                    DrawText(help, 12, (int)by - 16, 10,
                             (Color){ 140, 148, 165, 200 });
                }
                if (!mar.active) {
                    const char *step;
                    int stot;
                    int sn = first_steps(cat, &sv, &journal, sv.today, cfg,
                                         &step, &stot);
                    if (sn >= 0) {
                        const char *fs = TextFormat("FIRST STEPS %d/%d: %s",
                                                    sn + 1, stot, step);
                        hud_backdrop(12, (int)by - 34, MeasureText(fs, 12), 12);
                        DrawText(fs, 12, (int)by - 34, 12,
                                 (Color){ 235, 210, 140, 255 });
                    }
                }
                {
                    const char *rps = TextFormat("RP %ld   cloud %d%%   seeing %.1f\"",
                                                 rp_avail, (int)(cloud_now * 100),
                                                 seeing_now);
                    hud_backdrop(GetScreenWidth() - 260, 40,
                                 MeasureText(rps, 14), 14);
                    DrawText(rps, GetScreenWidth() - 260, 40, 14,
                             (Color){ 235, 210, 140, 255 });
                }
                const char *venue = NULL;
                if (session_scopes != sv.owned_scopes)
                    venue = "CLUB DOMES OPEN - big scopes in the switcher";
                else if (session_bortle <= (float)cfg->darksite_bortle + 0.1f &&
                         session_bortle < (float)cfg->home_bortle)
                    venue = TextFormat("DARK SITE - Bortle %.0f skies",
                                       session_bortle);
                if (venue) {
                    hud_backdrop(GetScreenWidth() - 320, 60,
                                 MeasureText(venue, 12), 12);
                    DrawText(venue, GetScreenWidth() - 320, 60, 12,
                             (Color){ 140, 200, 150, 255 });
                }
                // the night is a budget you can see draining (SPEC 13.3)
                if (sess_dark1 > 0) {
                    char hm[12];
                    char dline[32] = { 0 }, mline[32] = { 0 };
                    if (sun_alt < -18.0 && jd < sess_dark1) {
                        fmt_dur(sess_dark1 - jd, hm, sizeof hm);
                        snprintf(dline, sizeof dline, "DARK REMAINING %s", hm);
                    } else if (jd < sess_dark0) {
                        fmt_dur(sess_dark0 - jd, hm, sizeof hm);
                        snprintf(dline, sizeof dline, "DARK IN %s", hm);
                    }
                    if (moon_alt < 0 && sess_moonrise > jd &&
                        sess_moonrise < sess_dark1) {
                        fmt_dur(sess_moonrise - jd, hm, sizeof hm);
                        snprintf(mline, sizeof mline, "moon rises in %s", hm);
                    }
                    int hy = 78;
                    int bw = MeasureText(dline, 12);
                    int mw = MeasureText(mline, 12);
                    if (mw > bw) bw = mw;
                    if (dline[0] || mline[0])
                        hud_backdrop(GetScreenWidth() - 200, hy, bw,
                                     (dline[0] && mline[0]) ? 28 : 12);
                    if (dline[0]) {
                        DrawText(dline, GetScreenWidth() - 200, hy, 12,
                                 (Color){ 170, 178, 195, 255 });
                        hy += 16;
                    }
                    if (mline[0])
                        DrawText(mline, GetScreenWidth() - 200, hy, 12,
                                 (Color){ 200, 190, 150, 255 });
                }
            }
            if (mar.active) // marathon strip: count, dawn clock, setting-soon
                marathon_hud(&mar, cat, &journal, cfg, jd, night_end);
            if (env_goto && frame == 5 && !in_eyepiece) { // shot hook: prefill
                goto_open = true;
                snprintf(gbuf, sizeof gbuf, "%s", env_goto);
                glen = (int)strlen(gbuf);
            }
            if (goto_open && !in_eyepiece) {
                int gx = GetScreenWidth() / 2 - 180, gy = GetScreenHeight() / 2 - 70;
                DrawRectangle(gx, gy, 360, 130, (Color){ 20, 24, 32, 245 });
                DrawRectangleLines(gx, gy, 360, 130, (Color){ 90, 98, 118, 255 });
                DrawText("GoTo target (e.g. M13, Jupiter, Albireo):",
                         gx + 16, gy + 12, 12, RAYWHITE);
                int ch2;
                while ((ch2 = GetCharPressed()) > 0)
                    if (glen < (int)sizeof gbuf - 2 && ch2 >= 32 && ch2 < 127)
                        gbuf[glen++] = (char)(ch2 >= 'a' && ch2 <= 'z' ? ch2 - 32 : ch2);
                if (IsKeyPressed(KEY_BACKSPACE) && glen > 0) glen--;
                gbuf[glen] = 0;
                DrawRectangle(gx + 16, gy + 34, 200, 26, (Color){ 8, 10, 14, 255 });
                DrawText(TextFormat("%s_", gbuf), gx + 22, gy + 40, 14, RAYWHITE);
                DrawText(goto_synced ? "pointing: synced (tight)"
                                     : "pointing: unsynced (~0.7 deg error)",
                         gx + 16, gy + 66, 10, (Color){ 150, 158, 175, 255 });
                bool go = ui_button((Rectangle){ (float)gx + 16, (float)gy + 88, 120, 30 }, "Slew")
                          || IsKeyPressed(KEY_ENTER)
                          || (env_goto && frame == 10); // shot hook fires once
                if (ui_button((Rectangle){ (float)gx + 146, (float)gy + 88, 100, 30 }, "Cancel"))
                    goto_open = false;
                if (go && glen > 0) {
                    // everything slewable answers (14 C5): DSOs, planets +
                    // Moon, doubles, the comet in the sky — exact id first,
                    // then case-insensitive name prefix
                    const Dso *target = goto_find(cat, jd, gbuf);
                    if (!target) {
                        snprintf(toast, sizeof toast, "%s: nothing by that name",
                                 gbuf);
                        toast_t = 3;
                    } else {
                        double alt, az;
                        astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude,
                                               target->ra, target->dec, &alt, &az);
                        if (alt < 5) {
                            snprintf(toast, sizeof toast, "%s is below the horizon",
                                     target->id);
                            toast_t = 3;
                        } else {
                            double perr = goto_synced ? 0.08 : 0.7;
                            unsigned hs = fl_avalanche(fl_jd_ticks(jd));
                            double pa = (hs >> 8 & 0xFFFF) / 65535.0 * 6.28318;
                            alt += perr * cos(pa);
                            az += perr * sin(pa);
                            double ha, dec;
                            astro_altaz_to_hadec(alt, az, cfg->latitude, &ha, &dec);
                            mount_goto(&mnt, astro_lst_deg(jd, cfg->longitude) - ha, dec);
                            snprintf(toast, sizeof toast, "slewing to %s...",
                                     target->id);
                            toast_t = 3;
                            goto_open = false;
                        }
                    }
                }
            }
            if (toast_t > 0) {
                toast_t -= GetFrameTime();
                int tw2 = MeasureText(toast, 16);
                hud_backdrop((GetScreenWidth() - tw2) / 2, 70, tw2, 16);
                DrawText(toast, (GetScreenWidth() - tw2) / 2, 70,
                         16, (Color){ 235, 210, 140, 255 });
            }
            // FIRST LIGHT banner (14.B4): this scope's very first log
            if (flight_t > 0) {
                flight_t -= GetFrameTime();
                float a = flight_t > 3.4f ? (4.0f - flight_t) / 0.6f
                        : flight_t < 1.0f ? flight_t : 1.0f;
                const char *fl1 = "FIRST LIGHT";
                const char *fl2 = flight_scope;
                int w1 = MeasureText(fl1, 30), w2 = MeasureText(fl2, 16);
                int bw2 = (w1 > w2 ? w1 : w2) + 72;
                int bx2 = (GetScreenWidth() - bw2) / 2, by2 = 104;
                float glow = 0.6f + 0.4f * sinf((float)GetTime() * 2.2f);
                for (int g = 3; g >= 1; g--) // subtle layered glow
                    DrawRectangle(bx2 - g * 7, by2 - g * 5, bw2 + g * 14,
                                  76 + g * 10,
                                  (Color){ 235, 200, 110,
                                           (unsigned char)(a * glow * 9 * g) });
                DrawRectangle(bx2, by2, bw2, 76,
                              (Color){ 16, 15, 10, (unsigned char)(a * 215) });
                DrawRectangleLines(bx2, by2, bw2, 76,
                                   (Color){ 235, 205, 125,
                                            (unsigned char)(a * 230) });
                DrawText(fl1, (GetScreenWidth() - w1) / 2, by2 + 12, 30,
                         (Color){ 240, 215, 140, (unsigned char)(a * 255) });
                DrawText(fl2, (GetScreenWidth() - w2) / 2, by2 + 50, 16,
                         (Color){ 210, 200, 170, (unsigned char)(a * 240) });
            }
            // PAUSED indicator (14.A5), by the clock bar
            if (paused) {
                const char *pl = "PAUSED  -  SPACE to resume";
                hud_backdrop(16, 44, MeasureText(pl, 14), 14);
                DrawText(pl, 16, 44, 14, (Color){ 240, 205, 120, 255 });
            }
            if (help_open) { // the controls card (H) — context-aware
                static const char *CH[] = {
                    "TAB        eyepiece / chart",
                    "right-click  aim the finder",
                    "drag / wheel pan / zoom chart",
                    "W A S D    nudge the scope",
                    "arrows     pan the view",
                    "1 2 3      time  8x / 30x / 600x",
                    "SPACE      pause",
                    "E T F M    eyepiece/scope/filter/mount",
                    "shift+key  cycles backwards",
                    "G          GoTo (with the right mount)",
                    "F11        fullscreen",
                };
                static const char *EH[] = {
                    "TAB / ESC  back to the chart",
                    "W A S D    or arrows: nudge",
                    "wheel      focus   ([ ] too)",
                    "shift+wheel change eyepiece (power)",
                    "mouse      your gaze - look beside",
                    "           faint things (averted vision)",
                    "click      note a detail you can see",
                    "L          log the centered target",
                    "E T F M    eyepiece/scope/filter/mount",
                    "SPACE      pause",
                };
                const char **hl = in_eyepiece ? EH : CH;
                int hn = in_eyepiece ? (int)(sizeof EH / sizeof *EH)
                                     : (int)(sizeof CH / sizeof *CH);
                int hw = 330, hh = hn * 18 + 52;
                int hx0 = GetScreenWidth() / 2 - hw / 2;
                int hy0 = GetScreenHeight() / 2 - hh / 2;
                DrawRectangle(hx0, hy0, hw, hh, (Color){ 14, 17, 24, 242 });
                DrawRectangleLines(hx0, hy0, hw, hh, (Color){ 90, 98, 118, 255 });
                DrawText(in_eyepiece ? "AT THE EYEPIECE" : "UNDER THE SKY",
                         hx0 + 16, hy0 + 12, 14, (Color){ 235, 210, 140, 255 });
                for (int hi = 0; hi < hn; hi++)
                    DrawText(hl[hi], hx0 + 16, hy0 + 38 + hi * 18, 10,
                             (Color){ 185, 192, 205, 255 });
                DrawText("H closes this", hx0 + 16, hy0 + hh - 18, 10,
                         (Color){ 130, 140, 160, 255 });
            }
            if (cloud_now > 0.15f)
                DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                              (Color){ 120, 124, 132, (unsigned char)(cloud_now * cloud_now * 150) });
            // headlights (14 B6): the sweep itself, while the dazzle is full
            if (inc.kind == INC_HEADLIGHTS && inow.lim_penalty_mag > 1.3f)
                DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                              (Color){ 215, 218, 225,
                                       (unsigned char)((inow.lim_penalty_mag
                                                        - 1.3f) * 5.0f * 80) });
            if (mar.active && mar_confirm) { // abandon the marathon?
                int gx = GetScreenWidth() / 2 - 190;
                int gy = GetScreenHeight() / 2 - 60;
                DrawRectangle(gx, gy, 380, 120, (Color){ 20, 24, 32, 245 });
                DrawRectangleLines(gx, gy, 380, 120, (Color){ 90, 98, 118, 255 });
                DrawText("Abandon the marathon?", gx + 20, gy + 16, 16, RAYWHITE);
                DrawText("the night and the count are gone. no save is touched.",
                         gx + 20, gy + 42, 10, (Color){ 150, 158, 175, 255 });
                if (ui_button((Rectangle){ (float)gx + 20, (float)gy + 70,
                                           130, 32 }, "Abandon")) {
                    marathon_reset(&mar);
                    mar_confirm = false;
                    over = false;
                    have_save = save_load(&sv, save_path);
                    if (!have_save) save_defaults(&sv, now);
                    cfg->latitude = def_lat;
                    cfg->longitude = def_lon;
                    cfg->home_bortle = def_bortle;
                    activate_save(cfg, cat, &sv, &journal, con_learned,
                                  &scope_i, &ep_i, &gear, &mnt, &eps, obs_path);
                    progs_reset(&progs);
                    sess_night = -1;
                    screen = SCR_MENU;
                }
                if (ui_button((Rectangle){ (float)gx + 162, (float)gy + 70,
                                           130, 32 }, "Keep going"))
                    mar_confirm = false;
            }
            EndDrawing();

            if (over && mar.active) {
                // marathon dawn: the score card, not the dawn summary — and
                // no streak, no bonus, no save write
                marathon_finish(&mar, cat, &journal, cfg, jd);
                screen = SCR_MAR_END;
                over = false;
            }
            if (over) {
                // dawn summary (SPEC 13.7): diff the ledger against the
                // session-start snapshots, then settle the streak bonus
                long night = sv.today;
                sum_nrows = 0;
                sum_best_rp = 0;
                sum_best[0] = 0;
                sum_rp = 0;
                sum_notes = 0;
                sum_best_desc[0] = sum_best_cond[0] = 0;
                FILE *cf = fopen(obs_path, "r");
                if (cf) {
                    fseek(cf, sess_csv0, SEEK_SET);
                    char ln[256];
                    while (fgets(ln, sizeof ln, cf)) {
                        char oid[16], osc[64];
                        long orp;
                        float obor = 0, osee = 0, oq = 0;
                        int nf = sscanf(ln,
                                        "%*[^,],%15[^,],%ld,%63[^,],%*[^,],"
                                        "%*[^,],%f,%f,%f",
                                        oid, &orp, osc, &obor, &osee, &oq);
                        if (nf < 2) continue;
                        sum_rp += orp;
                        bool is_con = false;
                        for (int ci = 0; ci < cat->ncons && !is_con; ci++)
                            if (!strcmp(cat->cons[ci].con, oid)) is_con = true;
                        if (is_con) continue; // traces get their own line
                        if (nf >= 6 && oq > 1.001f) sum_notes++;
                        if (orp > sum_best_rp) {
                            sum_best_rp = orp;
                            snprintf(sum_best, sizeof sum_best, "%s", oid);
                            if (nf >= 5 && obor > 0)
                                snprintf(sum_best_cond, sizeof sum_best_cond,
                                         "%s, Bortle %.0f, seeing %.1f\"%s",
                                         osc, obor, osee,
                                         nf >= 6 && oq > 1.001f
                                             ? ", details noted" : "");
                            else
                                sum_best_cond[0] = 0;
                        }
                        if (sum_nrows < 24) {
                            snprintf(sum_rows[sum_nrows].id, 16, "%s", oid);
                            sum_rows[sum_nrows].rp = orp;
                            sum_rows[sum_nrows].first =
                                !logged_before(&journal, sess_nlog0, oid);
                            sum_nrows++;
                        }
                    }
                    fclose(cf);
                }
                // what WAS the best catch? (type/common name, for the card)
                if (sum_best[0]) {
                    const Dso *bd = NULL;
                    for (int i = 0; i < cat->ndsos && !bd; i++)
                        if (!strcmp(cat->dsos[i].id, sum_best)) bd = &cat->dsos[i];
                    for (int i = 0; i < cat->ndbls && !bd; i++)
                        if (!strcmp(cat->dbl_dsos[i].id, sum_best))
                            bd = &cat->dbl_dsos[i];
                    const Dso *sold2 = solarsys_dsos(jd);
                    for (int i = 0; i < SOLAR_NBODIES && !bd; i++)
                        if (!strcmp(sold2[i].id, sum_best)) bd = &sold2[i];
                    int nlun2;
                    solarsys_features(&nlun2);
                    const Dso *lund2 = solarsys_feature_dsos();
                    for (int i = 0; i < nlun2 && !bd; i++)
                        if (!strcmp(lund2[i].id, sum_best)) bd = &lund2[i];
                    if (bd)
                        snprintf(sum_best_desc, sizeof sum_best_desc, "%s",
                                 bd->common[0] ? bd->common
                                               : catalog_type_name(bd->type));
                }
                // ---- the TOMORROW hook (14.C4): sell the next night ----
                {
                    long tm = night + 1;
                    tom_special[0] = tom_moon[0] = tom_event[0] = tom_sugg[0] = 0;
                    const Dso *tsp = special_for_night(tm, sv.world_seed, cat, cfg);
                    if (tsp)
                        snprintf(tom_special, sizeof tom_special,
                                 "tomorrow's special: %s  x%.1f RP",
                                 tsp->id, cfg->special_mult);
                    double tfr;
                    bool twax;
                    astro_moon_phase(tm + 0.35, &tfr, &twax);
                    double tnoon = tm + 0.17;
                    double tset = sun_cross(tnoon, tnoon + 0.5, -0.5, cfg);
                    double tmrise = moon_rise_time(tset, tm + 1.2, cfg);
                    if (tfr < 0.08)
                        snprintf(tom_moon, sizeof tom_moon,
                                 "moon %d%% - dark skies all night",
                                 (int)(tfr * 100));
                    else if (tmrise > 0) {
                        char mt[8];
                        fmt_time(tmrise, cfg, mt, sizeof mt);
                        snprintf(tom_moon, sizeof tom_moon,
                                 "moon %d%% %s, rises %s", (int)(tfr * 100),
                                 twax ? "waxing" : "waning", mt);
                    } else
                        snprintf(tom_moon, sizeof tom_moon, "moon %d%% %s, up at dusk",
                                 (int)(tfr * 100), twax ? "waxing" : "waning");
                    // nearest event within 3 nights
                    for (int k = 1; k <= 3 && !tom_event[0]; k++) {
                        bool pk;
                        const Shower *sh2 = events_shower_on_night(night + k, &pk);
                        if (sh2 && pk)
                            snprintf(tom_event, sizeof tom_event,
                                     "%s peak in %d night%s (ZHR %.0f)",
                                     sh2->name, k, k == 1 ? "" : "s", sh2->zhr);
                        else if (events_marathon_night(night + k))
                            snprintf(tom_event, sizeof tom_event,
                                     "Messier Marathon window in %d night%s - "
                                     "2x RP on Messiers", k, k == 1 ? "" : "s");
                        else if (sv.club_booked_night == night + k)
                            snprintf(tom_event, sizeof tom_event,
                                     "club night booked - %d night%s away",
                                     k, k == 1 ? "" : "s");
                    }
                    if (!tom_event[0]) {
                        char cid2[16];
                        float cmag2;
                        if (events_comet_on_night(tm, cid2, sizeof cid2, &cmag2))
                            snprintf(tom_event, sizeof tom_event,
                                     "comet %s in the evening sky (mag %.1f)",
                                     cid2, cmag2);
                    }
                    // one well-placed unlogged target for tomorrow evening
                    double tdark = sun_cross(tnoon, tnoon + 0.6, -18.0, cfg);
                    double te1 = tdark + 1.0 / 24.0, te2 = tdark + 3.0 / 24.0;
                    const Dso *pick = NULL;
                    for (int i = 0; i < cat->ndsos; i++) {
                        const Dso *d2 = &cat->dsos[i];
                        if (d2->mag > 9.0f) continue;
                        if (journal_ever_logged(&journal, d2->id)) continue;
                        double a1, z1, a2, z2;
                        astro_altaz_from_j2000(te1, cfg->longitude, cfg->latitude,
                                               d2->ra, d2->dec, &a1, &z1);
                        if (a1 < 40) continue;
                        astro_altaz_from_j2000(te2, cfg->longitude, cfg->latitude,
                                               d2->ra, d2->dec, &a2, &z2);
                        if (a2 < 40) continue;
                        if (!pick || d2->mag < pick->mag) pick = d2;
                    }
                    if (pick)
                        snprintf(tom_sugg, sizeof tom_sugg,
                                 "%s well placed all evening - still unlogged",
                                 pick->id);
                }
                // incident note for the summary's left column (14 B6): only
                // if it actually fired before dawn (the satellite only if seen)
                if (inc.kind != INC_NONE && jd >= inc.onset_jd
                    && (inc.kind != INC_SATELLITE || sat_shown))
                    snprintf(sum_incident, sizeof sum_incident, "%s",
                             incident_summary_note(&inc));
                sum_traced = -sess_learn0;
                for (int ci = 0; ci < cat->ncons && ci < 128; ci++)
                    if (con_learned[ci]) sum_traced++;
                sum_dark_used = sum_dark_avail = 0;
                if (sess_dark1 > sess_dark0) {
                    double aend = sess_dark1 < night_end ? sess_dark1 : night_end;
                    sum_dark_avail = fmax(0, aend - sess_dark0);
                    sum_dark_used = fmax(0, fmin(jd, aend) - sess_dark0);
                }
                // SPEC 14 C6: the consecutive-night streak RP bonus is gone
                // (clouds are the game's weather, not the player's failure).
                // Old "streak-N" ledger rows still replay their RP; the
                // surfaced counter is the lifetime nights under the stars
                // (progs_lifetime_nights). Night bookkeeping stays for saves.
                // sv.streak/last_night are write-only legacy bookkeeping:
                // old saves carry the keys, nothing reads them anymore
                if (sv.last_night == night - 1) sv.streak += 1;
                else if (sv.last_night != night || sv.streak < 1) sv.streak = 1;
                sv.last_night = night;
                audio_sting_dawn(); // the night is over
                screen = SCR_SUMMARY;
            }

        } else if (screen == SCR_SUMMARY) {
            // dawn summary (SPEC 13.7, glow-up 14.C4): the night's payoff
            // card — best catch, the numbers, and the hook for tomorrow.
            int W = GetScreenWidth(), H = GetScreenHeight();
            BeginDrawing();
            ui_frame_start();
            // a hint of dawn creeping up from the horizon
            DrawRectangleGradientV(0, 0, W, H, (Color){ 11, 13, 20, 255 },
                                   (Color){ 40, 27, 28, 255 });
            DrawText("DAWN", 24, 20, 28, RAYWHITE);
            int yy, mm, dd, hh, mi, ss;
            astro_jd_to_civil(sv.today + 0.17, &yy, &mm, &dd, &hh, &mi, &ss);
            DrawText(TextFormat("the night of %04d-%02d-%02d is over", yy, mm, dd),
                     24, 54, 12, (Color){ 150, 158, 175, 255 });

            Color lab = { 150, 158, 175, 255 };
            Color dim = { 120, 126, 140, 255 };
            Color gold = { 235, 210, 140, 255 };

            // ---- left: the catch ----
            int ly = 92;
            if (sum_best[0]) { // BEST CATCH card
                Rectangle bc = { 24, (float)ly, 560, 92 };
                DrawRectangleRec(bc, (Color){ 24, 24, 24, 160 });
                DrawRectangleLinesEx(bc, 1, (Color){ 160, 140, 90, 255 });
                DrawText("BEST CATCH", 40, ly + 10, 10, gold);
                DrawText(sum_best, 40, ly + 26, 24, RAYWHITE);
                int bw3 = MeasureText(sum_best, 24);
                if (sum_best_desc[0])
                    DrawText(sum_best_desc, 40 + bw3 + 14, ly + 34, 12, lab);
                DrawText(TextFormat("+%ld RP", sum_best_rp),
                         (int)(bc.x + bc.width) - 24 -
                             MeasureText(TextFormat("+%ld RP", sum_best_rp), 20),
                         ly + 26, 20, gold);
                DrawText(sum_best_cond[0] ? sum_best_cond : "logged tonight",
                         40, ly + 62, 11, (Color){ 170, 178, 195, 255 });
                ly += 108;
            }
            DrawText(TextFormat("OBJECTS LOGGED: %d", sum_nrows), 24, ly, 12, lab);
            ly += 20;
            if (sum_nrows == 0) {
                DrawText("nothing logged - some nights are like that",
                         24, ly, 14, dim);
                DrawText("the sky isn't going anywhere.", 24, ly + 22, 12, dim);
            }
            { // two columns of up to 12 rows each
                int col0 = ly;
                for (int i = 0; i < sum_nrows; i++) {
                    int cx2 = 24 + (i / 12) * 290;
                    int cy2 = col0 + (i % 12) * 17;
                    DrawText(sum_rows[i].id, cx2, cy2, 12,
                             !strcmp(sum_rows[i].id, sum_best) ? gold : RAYWHITE);
                    DrawText(TextFormat("+%ld RP", sum_rows[i].rp), cx2 + 106,
                             cy2, 12, (Color){ 170, 178, 195, 255 });
                    if (sum_rows[i].first)
                        DrawText("FIRST", cx2 + 196, cy2, 12, gold);
                }
                ly = col0 + (sum_nrows > 12 ? 12 : sum_nrows) * 17 + 12;
            }
            if (sum_traced > 0) {
                DrawText(TextFormat("constellations traced: %d", sum_traced),
                         24, ly, 12, (Color){ 160, 210, 160, 255 });
                ly += 18;
            }
            if (sum_notes > 0) {
                DrawText(TextFormat("logs with detail notes: %d", sum_notes),
                         24, ly, 12, lab);
                ly += 18;
            }
            if (sum_incident[0]) { // tonight's incident, remembered (14 B6)
                DrawText(sum_incident, 24, ly, 12,
                         (Color){ 205, 170, 140, 255 });
                ly += 18;
            }

            // ---- right: the numbers ----
            int rx = 660, ry = 92;
            DrawText("RP EARNED TONIGHT", rx, ry, 10, lab);
            DrawText(TextFormat("%ld", sum_rp), rx, ry + 14, 40, gold);
            ry += 66;
            { // dark hours as a bar: used vs available
                char used[12], avail[12];
                fmt_dur(sum_dark_used, used, sizeof used);
                fmt_dur(sum_dark_avail, avail, sizeof avail);
                DrawText("DARK HOURS", rx, ry, 10, lab);
                ry += 14;
                int bw4 = 300, bh4 = 14;
                DrawRectangle(rx, ry, bw4, bh4, (Color){ 30, 34, 44, 255 });
                if (sum_dark_avail > 0) {
                    float fu = (float)(sum_dark_used / sum_dark_avail);
                    if (fu > 1) fu = 1;
                    DrawRectangle(rx, ry, (int)(bw4 * fu), bh4,
                                  (Color){ 96, 118, 168, 255 });
                }
                DrawRectangleLines(rx, ry, bw4, bh4, (Color){ 60, 66, 80, 255 });
                DrawText(sum_dark_avail > 0
                             ? TextFormat("%s of %s used", used, avail)
                             : "no astronomical darkness tonight",
                         rx + bw4 + 10, ry + 2, 11,
                         (Color){ 170, 178, 195, 255 });
                ry += 30;
            }
            DrawText(TextFormat("nights under the stars: %ld",
                                progs_lifetime_nights(&progs)),
                     rx, ry, 14, RAYWHITE);
            ry += 26;

            // ---- bottom: TOMORROW, the reason to come back ----
            {
                int ty4 = H - 236;
                Rectangle tp = { 24, (float)ty4, (float)(W - 48), 140 };
                DrawRectangleRec(tp, (Color){ 18, 20, 28, 200 });
                DrawRectangleLinesEx(tp, 1, (Color){ 60, 66, 80, 255 });
                DrawText("TOMORROW", 40, ty4 + 12, 12, gold);
                int tl = ty4 + 34;
                if (tom_special[0]) {
                    DrawText(tom_special, 40, tl, 13, gold);
                    tl += 22;
                }
                if (tom_moon[0]) {
                    DrawText(tom_moon, 40, tl, 13,
                             (Color){ 170, 178, 195, 255 });
                    tl += 22;
                }
                if (tom_event[0]) {
                    DrawText(tom_event, 40, tl, 13,
                             (Color){ 160, 210, 160, 255 });
                    tl += 22;
                }
                if (tom_sugg[0])
                    DrawText(tom_sugg, 40, tl, 13, RAYWHITE);
            }

            if (ui_button((Rectangle){ 24, (float)H - 64, 180, 38 },
                          "On to tomorrow") || IsKeyPressed(KEY_ENTER)) {
                sv.today += 1;
                save_commit(&sv, save_path, mar.active);
                screen = SCR_CALENDAR;
                sel = 0;
            }
            EndDrawing();

        } else if (screen == SCR_TRACE) {
            // Trace the constellation: click connected stars to ink the figure.
            const ConName *cn = &cat->cons[trace_con];
            // stereographic projection centered on the figure's centroid, north-up
            double C[3] = { cn->v[0], cn->v[1], cn->v[2] };
            if (tn_n > 0) {
                C[0] = C[1] = C[2] = 0;
                for (int k = 0; k < tn_n; k++) {
                    C[0] += tn_x[k]; C[1] += tn_y[k]; C[2] += tn_mag[k];
                }
                double cl = sqrt(C[0] * C[0] + C[1] * C[1] + C[2] * C[2]);
                C[0] /= cl; C[1] /= cl; C[2] /= cl;
            }
            double era[3] = { -C[1], C[0], 0 }; // pole x C (east)
            double el = sqrt(era[0] * era[0] + era[1] * era[1]);
            if (el < 1e-6) { era[0] = 1; era[1] = 0; el = 1; }
            era[0] /= el; era[1] /= el; era[2] = 0;
            double edec[3] = { C[1] * era[2] - C[2] * era[1],
                               C[2] * era[0] - C[0] * era[2],
                               C[0] * era[1] - C[1] * era[0] }; // C x east = north
            int cx = (GetScreenWidth() - 260) / 2, cy = GetScreenHeight() / 2 + 14;
            float box = (float)(cy - 90);
            // fit scale to the figure
            double maxX = 0.05;
            for (int k = 0; k < tn_n; k++) {
                double P[3] = { tn_x[k], tn_y[k], tn_mag[k] };
                double cosc = P[0] * C[0] + P[1] * C[1] + P[2] * C[2];
                double t = sqrt(fmax(0, 1 - cosc * cosc)) / fmax(0.2, 1 + cosc);
                if (t > maxX) maxX = t;
            }
            double sc_ = box / maxX * 0.9;
            Vector2 npos[48];
            for (int k = 0; k < tn_n; k++) {
                double P[3] = { tn_x[k], tn_y[k], tn_mag[k] };
                double cosc = P[0] * C[0] + P[1] * C[1] + P[2] * C[2];
                double kk = 1.0 / (1 + cosc);
                double X = kk * (P[0] * era[0] + P[1] * era[1] + P[2] * era[2]);
                double Y = kk * (P[0] * edec[0] + P[1] * edec[1] + P[2] * edec[2]);
                npos[k].x = (float)(cx - X * sc_);
                npos[k].y = (float)(cy - Y * sc_);
            }

            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 8, 10, 15, 255 });
            DrawText(TextFormat("TRACE: %s", cn->name), 24, 20, 20, RAYWHITE);
            DrawText("Click from star to star along the dotted figure to draw it.",
                     24, 46, 12, (Color){ 150, 158, 175, 255 });

            // real background star field (distractors included)
            for (int i = 0; i < cat->nstars; i++) {
                const Star *st = &cat->stars[i];
                if (st->mag > 6.3f) break;
                double cosc = st->v[0] * C[0] + st->v[1] * C[1] + st->v[2] * C[2];
                if (cosc < 0.5) continue;
                double kk = 1.0 / (1 + cosc);
                double X = kk * (st->v[0] * era[0] + st->v[1] * era[1] + st->v[2] * era[2]);
                double Y = kk * (st->v[0] * edec[0] + st->v[1] * edec[1] + st->v[2] * edec[2]);
                Vector2 sp = { (float)(cx - X * sc_), (float)(cy - Y * sc_) };
                if (sp.x < 20 || sp.y < 70 || sp.x > GetScreenWidth() - 260 ||
                    sp.y > GetScreenHeight() - 20) continue;
                float r = (6.8f - st->mag) * 0.45f;
                if (r < 0.7f) r = 0.7f;
                DrawCircleV(sp, r, (Color){ 210, 214, 225, 230 });
            }

            // segments: dotted guides, inked solid when done
            for (int sgi = 0; sgi < ts_n; sgi++) {
                Vector2 a = npos[ts_a[sgi]], b = npos[ts_b[sgi]];
                if (ts_done[sgi]) {
                    DrawLineEx(a, b, 2.0f, (Color){ 120, 170, 220, 230 });
                } else {
                    float dx2 = b.x - a.x, dy2 = b.y - a.y;
                    float len = sqrtf(dx2 * dx2 + dy2 * dy2);
                    int nd = (int)(len / 9);
                    for (int dd = 0; dd < nd; dd += 2) {
                        float t0 = (float)dd / nd, t1 = (float)(dd + 1) / nd;
                        DrawLineEx((Vector2){ a.x + dx2 * t0, a.y + dy2 * t0 },
                                   (Vector2){ a.x + dx2 * t1, a.y + dy2 * t1 },
                                   1.0f, (Color){ 70, 82, 105, 160 });
                    }
                }
            }

            // nodes: hover + selection
            Vector2 mp = GetMousePosition();
            int hov = -1;
            float hd = 15 * 15;
            for (int k = 0; k < tn_n; k++) {
                float dx2 = mp.x - npos[k].x, dy2 = mp.y - npos[k].y;
                float d2 = dx2 * dx2 + dy2 * dy2;
                if (d2 < hd) { hd = d2; hov = k; }
            }
            for (int k = 0; k < tn_n; k++) {
                if (k == trace_sel)
                    DrawCircleLines((int)npos[k].x, (int)npos[k].y, 8, (Color){ 235, 200, 120, 255 });
                else if (k == hov)
                    DrawCircleLines((int)npos[k].x, (int)npos[k].y, 8, (Color){ 150, 160, 180, 200 });
            }
            if (trace_flash > 0) {
                trace_flash -= GetFrameTime();
                DrawText("those two aren't connected", cx - 80, cy + (int)box - 6, 12,
                         (Color){ 220, 110, 90, 255 });
            }

            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && trace_done_t <= 0 &&
                !ui_mouse_over_ui()) {
                if (hov < 0) {
                    trace_sel = -1;
                } else if (trace_sel < 0 || trace_sel == hov) {
                    trace_sel = hov;
                } else {
                    bool matched = false;
                    for (int sgi = 0; sgi < ts_n; sgi++) {
                        if (ts_done[sgi]) continue;
                        if ((ts_a[sgi] == trace_sel && ts_b[sgi] == hov) ||
                            (ts_b[sgi] == trace_sel && ts_a[sgi] == hov)) {
                            ts_done[sgi] = true;
                            matched = true;
                            break;
                        }
                    }
                    if (matched) trace_sel = hov; // chain along the figure
                    else { trace_flash = 1.2f; trace_sel = hov; }
                }
            }

            int remaining = 0;
            for (int sgi = 0; sgi < ts_n; sgi++) if (!ts_done[sgi]) remaining++;
            DrawText(TextFormat("%d of %d strokes", ts_n - remaining, ts_n),
                     24, 72, 12, (Color){ 150, 158, 175, 255 });

            if (remaining == 0 && ts_n > 0 && trace_done_t <= 0) {
                trace_done_t = 1.6f;
                con_learned[trace_con] = true;
                save_learn(&sv, cn->con);
                save_commit(&sv, save_path, mar.active);
                long got = journal_award(&journal, jd, cn->con, 25, "star chart");
                snprintf(toast, sizeof toast, "%s learned%s", cn->name,
                         got ? "  +25 RP" : "");
                toast_t = 4;
                audio_sting_trace();
            }
            if (trace_done_t > 0) {
                trace_done_t -= GetFrameTime();
                DrawText(cn->name,
                         cx - MeasureText(cn->name, 30) / 2, cy - 20, 30,
                         (Color){ 160, 210, 160, 255 });
                if (trace_done_t <= 0) screen = trace_from;
            }
            if (ui_button((Rectangle){ (float)GetScreenWidth() - 180, (float)GetScreenHeight() - 56, 150, 34 },
                          trace_from == SCR_SESSION ? "Back to session"
                                                    : "Back to calendar")
                || IsKeyPressed(KEY_ESCAPE))
                screen = trace_from;
            EndDrawing();

        } else if (screen == SCR_SHOP) {
            bool do_back = IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_S);
            bool do_buy = IsKeyPressed(KEY_ENTER);
            // two-step purchase (14 C5): first click arms the row, a second
            // one (within 3 s, same item) spends the RP — the end-night
            // confirm's pattern, so a stray click can't vaporize 9,000 RP
            static int buy_arm = -1;
            static float buy_arm_t = 0;
            if (buy_arm >= 0) {
                buy_arm_t -= GetFrameTime();
                if (buy_arm_t <= 0 || buy_arm != shop_sel) buy_arm = -1;
            }
            static const char *TABS[5] = { "Scopes", "Eyepieces", "Filters",
                                           "Mounts", "Extras" };
            static const ItemKind TABKIND[5] = { IT_SCOPE, IT_EP, IT_FILTER,
                                                 IT_MOUNT, IT_ACC };
            int vis[NSHOP], nvis = 0;
            for (int i = 0; i < NSHOP; i++)
                if (SHOP[i].kind == TABKIND[shop_tab]) vis[nvis++] = i;
            // keep the selection inside the current tab
            bool selvis = false;
            for (int i = 0; i < nvis; i++)
                if (vis[i] == shop_sel) selvis = true;
            if (!selvis && nvis) shop_sel = vis[0];
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_UP)) {
                int pos = 0;
                for (int i = 0; i < nvis; i++)
                    if (vis[i] == shop_sel) pos = i;
                pos = (pos + (IsKeyPressed(KEY_DOWN) ? 1 : nvis - 1)) % (nvis ? nvis : 1);
                if (nvis) shop_sel = vis[pos];
            }
            if (getenv("STARGAZER_BUYARM") && buy_arm < 0) { // shot hook:
                for (int i = 0; i < nvis; i++) {  // arm a buyable row
                    const ShopItem *t2 = &SHOP[vis[i]];
                    if (!item_owned(&sv, t2) && rp_avail >= t2->price) {
                        shop_sel = vis[i];
                        break;
                    }
                }
                buy_arm = shop_sel;
                buy_arm_t = 3.0f;
            }

            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 14, 16, 22, 255 });
            DrawText(TextFormat("SHOP        RP %ld", rp_avail), 24, 20, 20, RAYWHITE);
            for (int t = 0; t < 5; t++)
                if (ui_button((Rectangle){ (float)(24 + t * 112), 52, 104, 28 },
                              t == shop_tab ? TextFormat("[%s]", TABS[t]) : TABS[t]))
                    shop_tab = t;
            for (int i = 0; i < nvis; i++) {
                const ShopItem *it = &SHOP[vis[i]];
                bool owned = item_owned(&sv, it);
                Color c = owned ? (Color){ 110, 170, 110, 255 }
                        : rp_avail >= it->price ? RAYWHITE : (Color){ 110, 116, 130, 255 };
                Rectangle row = { 20, (float)(94 + i * 28), (float)GetScreenWidth() - 340, 25 };
#ifdef STARGAZER_DEMO
                bool in_demo = demo_item_allowed(it);
                if (!in_demo && !owned) c = (Color){ 80, 86, 100, 255 };
                if (ui_row(row, item_name(it),
                           owned ? "owned"
                                 : in_demo ? TextFormat("%ld RP", it->price)
                                           : "full game",
                           vis[i] == shop_sel, c))
                    shop_sel = vis[i];
#else
                if (ui_row(row, item_name(it),
                           owned ? "owned" : TextFormat("%ld RP", it->price),
                           vis[i] == shop_sel, c))
                    shop_sel = vis[i];
#endif
                DrawText(it->note, (int)row.x + (int)row.width + 12,
                         (int)row.y + 8, 10, (Color){ 130, 138, 155, 255 });
            }
            const ShopItem *cur = &SHOP[shop_sel];
            bool prereq_ok = cur->kind != IT_MOUNT || sv.mount_level >= cur->index - 1;
            bool can_buy = !item_owned(&sv, cur) && rp_avail >= cur->price && prereq_ok;
#ifdef STARGAZER_DEMO
            if (!demo_item_allowed(cur)) can_buy = false;
#endif
            float by = (float)GetScreenHeight() - 48;
            bool armed = buy_arm == shop_sel;
            if (ui_button((Rectangle){ 24, by, 220, 36 },
                          item_owned(&sv, cur) ? "Already owned"
#ifdef STARGAZER_DEMO
                          : !demo_item_allowed(cur) ? "In the full game"
#endif
                          : !prereq_ok ? "Needs the previous mount first"
                          : rp_avail < cur->price ? "Not enough RP"
                          : armed ? TextFormat("Really buy for %ld RP?", cur->price)
                          : TextFormat("Buy - %ld RP", cur->price)))
                do_buy = true;
            if (ui_button((Rectangle){ 256, by, 140, 36 }, "Back")) do_back = true;
            DrawText("club membership: dark-site trips and club scope nights",
                     420, (int)by + 12, 12, (Color){ 110, 116, 130, 255 });
            EndDrawing();

            if (do_buy && can_buy && !armed) { // first click only arms
                buy_arm = shop_sel;
                buy_arm_t = 3.0f;
            } else if (do_buy && can_buy) {
                buy_arm = -1;
                audio_sting_purchase();
                sv.rp_spent += cur->price;
                switch (cur->kind) {
                    case IT_SCOPE:
                        sv.owned_scopes |= 1u << cur->index;
                        scope_i = cur->index; // new glass gets first light
                        gear.scope = &OPTICS_SCOPES[scope_i];
                        eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
                        break;
                    case IT_EP:     sv.owned_eps |= 1u << cur->index; break;
                    case IT_FILTER: sv.owned_filters |= 1u << cur->index; break;
                    case IT_MOUNT:
                        sv.mount_level = cur->index;
                        mount_set_mode(&mnt, sv.mount_level >= 2 ? MOUNT_EQ_TRACK : MOUNT_EQ);
                        break;
                    case IT_ACC:    sv.owned_acc |= 1u << cur->index; break;
                }
                save_commit(&sv, save_path, mar.active);
            }
            if (do_back) screen = SCR_CALENDAR;

        } else if (screen == SCR_CEREMONY) {
            // Messier 110 — the game's quiet ending beat. The night is
            // paused underneath; dismiss and the session resumes untouched.
            cer_t += GetFrameTime();
            float f1 = cer_t < 2.2f ? cer_t / 2.2f : 1.0f;              // title
            float f2 = cer_t < 1.6f ? 0
                     : cer_t < 3.8f ? (cer_t - 1.6f) / 2.2f : 1.0f;     // words
            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 3, 4, 8, 255 });
            int W2 = GetScreenWidth(), H3 = GetScreenHeight();
            for (int k = 0; k < 160; k++) { // a slow, breathing starfield
                unsigned hs = fl_avalanche((unsigned)k * 2654435761u + 17u);
                float sx2 = (hs >> 8 & 0xFFF) / 4095.0f * W2;
                float sy3 = (hs >> 20 & 0xFFF) / 4095.0f * H3;
                float tw3 = 0.7f + 0.3f * sinf((float)GetTime()
                                               * (0.6f + (hs & 7) * 0.25f) + k);
                unsigned char a2 = (unsigned char)(f1 * tw3 * ((hs & 3) ? 80 : 150));
                DrawCircleV((Vector2){ sx2, sy3 }, (hs & 3) ? 1.0f : 1.7f,
                            (Color){ 215, 220, 232, a2 });
            }
            int mx2 = W2 / 2, ty5 = H3 / 2 - 120;
            int tx5 = mx2 - MeasureText(GAME_TITLE, 56) / 2;
            for (int dx2 = -2; dx2 <= 2; dx2++) // the title screen's glow
                for (int dy2 = -2; dy2 <= 2; dy2++)
                    if (dx2 || dy2)
                        DrawText(GAME_TITLE, tx5 + dx2 * 2, ty5 + dy2 * 2, 56,
                                 (Color){ 120, 150, 210,
                                          (unsigned char)(f1 * 16) });
            DrawText(GAME_TITLE, tx5, ty5, 56,
                     (Color){ 245, 246, 250, (unsigned char)(f1 * 255) });
            DrawLineEx((Vector2){ (float)tx5, (float)(ty5 + 68) },
                       (Vector2){ (float)(tx5 + MeasureText(GAME_TITLE, 56)),
                                  (float)(ty5 + 68) },
                       1, (Color){ 120, 140, 180, (unsigned char)(f1 * 160) });
            unsigned char tb = (unsigned char)(f2 * 255);
            const char *l1 = "All 110 Messier objects observed";
            DrawText(l1, mx2 - MeasureText(l1, 16) / 2, ty5 + 96, 16,
                     (Color){ 235, 210, 140, tb });
            int cy3, cm3, cd3, chh, cmi, css;
            astro_jd_to_civil(cer_jd, &cy3, &cm3, &cd3, &chh, &cmi, &css);
            const char *l2 = TextFormat("%s   .   %04d-%02d-%02d   .   "
                                        "%ld night%s under the stars",
                                        sv.site[0] ? sv.site : "observer",
                                        cy3, cm3, cd3, cer_nights,
                                        cer_nights == 1 ? "" : "s");
            DrawText(l2, mx2 - MeasureText(l2, 12) / 2, ty5 + 128, 12,
                     (Color){ 170, 178, 195, tb });
            const char *l3 = "Messier catalogued these to avoid them. "
                             "You went looking.";
            DrawText(l3, mx2 - MeasureText(l3, 12) / 2, ty5 + 152, 12,
                     (Color){ 140, 150, 170, tb });
            { // the inherited logbook, closed (14.B1)
                float f3 = cer_t < 3.4f ? 0
                         : cer_t < 5.2f ? (cer_t - 3.4f) / 1.8f : 1.0f;
                const char *l5 = MENTOR_NAME "'s logbook is complete now. "
                                 "The last hand in it is yours.";
                DrawText(l5, mx2 - MeasureText(l5, 12) / 2, ty5 + 180, 12,
                         (Color){ 168, 146, 110, (unsigned char)(f3 * 255) });
            }
            if (cer_t > 3.0f) {
                float pp = 0.6f + 0.4f * sinf((float)GetTime() * 2.0f);
                const char *l4 = "click to return to the night";
                DrawText(l4, mx2 - MeasureText(l4, 10) / 2, H3 - 70, 10,
                         (Color){ 130, 140, 160, (unsigned char)(pp * 200) });
            }
            EndDrawing();
            if (cer_t > 1.0f &&
                (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) ||
                 IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER) ||
                 IsKeyPressed(KEY_SPACE)))
                screen = cer_from;

        } else { // SCR_JOURNAL
            bool back = IsKeyPressed(KEY_ESCAPE);
            // opened mid-session (14 C5): the night doesn't wait while you
            // read — pause first with SPACE if you want it to
            if (journal_from == SCR_SESSION && !paused)
                jd += GetFrameTime() * chart_speed / 86400.0;
            BeginDrawing();
            ui_frame_start();
            ClearBackground((Color){ 14, 16, 22, 255 });
            DrawText("OBSERVING JOURNAL", 24, 20, 20, RAYWHITE);

            // collections: first 110 dsos are Messier, the rest NGC/IC
            static const char *JTABS[8] = { "Messier", "NGC", "Caldwell",
                                            "Moon", "Doubles", "Solar system",
                                            "Programs", "Stats" };
            // Caldwell wall (SPEC 14 C3): one cell per Caldwell number,
            // backed by Dso copies so the detail pane and logging checks
            // work unchanged. C14 keeps its second half in cald_alt.
            static Dso cald_wall[PROGS_NCALD];
            static char cald_alt[PROGS_NCALD][16];
            static int cald_no[PROGS_NCALD];
            static int ncald = -1;
            if (ncald < 0) {
                ncald = 0;
                for (int t2 = 0; t2 < PROGS_NCALDTAGS; t2++) {
                    const Dso *src = NULL;
                    for (int i = 0; i < cat->ndsos; i++)
                        if (!strcmp(cat->dsos[i].id, PROGS_CALDWELL[t2].id)) {
                            src = &cat->dsos[i];
                            break;
                        }
                    if (!src) continue; // tagged object missing from the CSV
                    if (ncald > 0 &&
                        cald_no[ncald - 1] == PROGS_CALDWELL[t2].num) {
                        snprintf(cald_alt[ncald - 1], 16, "%s", src->id);
                        continue;
                    }
                    cald_wall[ncald] = *src;
                    cald_alt[ncald][0] = 0;
                    cald_no[ncald] = PROGS_CALDWELL[t2].num;
                    ncald++;
                }
            }
            int nlun = 0;
            const Dso *lund = solarsys_feature_dsos();
            solarsys_features(&nlun);
            const Dso *sold = solarsys_dsos(now);
            const Dso *coll[6] = { cat->dsos, cat->dsos + cat->nmessier,
                                   cald_wall, lund, cat->dbl_dsos, sold };
            int ncoll[6] = { cat->nmessier, cat->ndsos - cat->nmessier,
                             ncald, nlun, cat->ndbls, SOLAR_NBODIES };
            #define CALD_GOT(i) (journal_ever_logged(&journal, cald_wall[i].id) \
                || (cald_alt[i][0] && journal_ever_logged(&journal, cald_alt[i])))
            for (int t = 0; t < 8; t++) {
                int got2 = 0, den = 0;
                if (t < 6) {
                    den = ncoll[t];
                    for (int i = 0; i < ncoll[t]; i++)
                        if (t == 2 ? CALD_GOT(i)
                                   : journal_ever_logged(&journal, coll[t][i].id))
                            got2++;
                } else if (t == 6) { // Programs tab counts certificates earned
                    den = PROGS_N;
                    for (int i = 0; i < PROGS_N; i++)
                        if (progs.done[i]) got2++;
                } // the Stats tab (t == 7) carries no count
                if (ui_button((Rectangle){ (float)(24 + t * 122), 52,
                                           t == 7 ? 70 : 114, 26 },
                              den ? TextFormat(t == jtab ? "[%s %d/%d]" : "%s %d/%d",
                                               JTABS[t], got2, den)
                                  : TextFormat(t == jtab ? "[%s]" : "%s",
                                               JTABS[t]))) {
                    jtab = t;
                    journal_sel = 0;
                }
            }
            const Dso *wall = jtab < 6 ? coll[jtab] : NULL;
            int nwall = jtab < 6 ? ncoll[jtab] : 0;
            if (journal_sel >= nwall) journal_sel = 0;
            if (jtab == 6)
                journal_programs_tab(&progs, &sv);
            if (jtab == 7) { // STATS (14 C5): a life in the logbook, all
                             // derived from the ledger — no new save state
                static LedgerStats lst;
                static long lst_key = -1;
                static int lst_slot = -1;
                long lkey = journal.rp * 1000 + journal.nlogged;
                if (lkey != lst_key || slot != lst_slot) {
                    lst_key = lkey;
                    lst_slot = slot;
                    ledger_stats(obs_path, cat, now, &lst);
                }
                Color sgrey = { 150, 158, 175, 255 };
                Color sgold = { 235, 210, 140, 255 };
                int sy3 = 112;
                #define STATROW(label, val, col) do { \
                    DrawText(label, 24, sy3, 12, sgrey); \
                    DrawText(val, 310, sy3, 12, col); \
                    sy3 += 26; } while (0)
                DrawText("A LIFE IN THE LOGBOOK", 24, sy3, 12, sgold);
                sy3 += 28;
                STATROW("lifetime RP earned", TextFormat("%ld", journal.rp), sgold);
                STATROW("RP spent on gear & trips",
                        TextFormat("%ld", sv.rp_spent), RAYWHITE);
                STATROW("RP in hand", TextFormat("%ld", rp_avail), RAYWHITE);
                sy3 += 8;
                STATROW("nights under the stars",
                        TextFormat("%d", progs.nights), RAYWHITE);
                STATROW("observations logged",
                        TextFormat("%d", lst.total_logs), RAYWHITE);
                STATROW("distinct objects seen",
                        TextFormat("%d", lst.distinct), RAYWHITE);
                STATROW("     deep sky / lunar / doubles",
                        TextFormat("%d / %d / %d",
                                   lst.by_dso, lst.by_lun, lst.by_dbl), sgrey);
                STATROW("     solar system / sky events",
                        TextFormat("%d / %d", lst.by_sol, lst.by_evt), sgrey);
                sy3 += 8;
                STATROW("first log",
                        lst.first_date[0] ? lst.first_date : "-", RAYWHITE);
                STATROW("best single night",
                        lst.best_night_rp > 0
                            ? TextFormat("%+ld RP (%s)", lst.best_night_rp,
                                         lst.best_night_date)
                            : "-", RAYWHITE);
                if (lst.friend_nights >= 2)
                    STATROW("old friend",
                            TextFormat("%s - %d nights", lst.friend_id,
                                       lst.friend_nights), sgold);
                #undef STATROW
                if (lst.total_logs == 0)
                    DrawText("the logbook is empty - get outside", 24, sy3 + 8,
                             12, (Color){ 100, 106, 120, 255 });
            }
            int mdone = 0;
            for (int i = 0; i < nwall; i++)
                if (jtab == 2 ? CALD_GOT(i)
                              : journal_ever_logged(&journal, wall[i].id))
                    mdone++;
            if (jtab < 6) {
                DrawRectangle(24, 86, 400, 8, (Color){ 40, 44, 52, 255 });
                DrawRectangle(24, 86, (int)(400.0f * mdone / (nwall ? nwall : 1)),
                              8, (Color){ 110, 170, 110, 255 });
            }
            if (jtab == 0) { // legend for the mentor's ticks (14.B1)
                Color ink = { 172, 148, 108, 220 };
                DrawLine(434, 90, 436, 93, ink);
                DrawLine(436, 93, 440, 85, ink);
                DrawText(MENTOR_NAME "'s hand", 446, 85, 10,
                         (Color){ 150, 134, 104, 255 });
            }

            // the wall: click to inspect (Caldwell cells wear their C numbers)
            int cols = jtab < 3 ? 11 : 4;
            int cw2 = jtab < 3 ? 56 : 158;
            // the Herschel drop made the NGC wall taller than any screen:
            // the wall scrolls (wheel) when its rows run past the bottom
            static int wall_scroll = 0;
            static int wall_tab = -1;
            if (wall_tab != jtab) { wall_tab = jtab; wall_scroll = 0; }
            int wrows = cols ? (nwall + cols - 1) / cols : 0;
            int wvis = (GetScreenHeight() - 104 - 16) / 18;
            if (wvis < 1) wvis = 1;
            int wmax = wrows > wvis ? wrows - wvis : 0;
            if (wmax && GetMouseX() < 24 + cols * cw2 + 20)
                wall_scroll -= (int)GetMouseWheelMove() * 3;
            if (wall_scroll > wmax) wall_scroll = wmax;
            if (wall_scroll < 0) wall_scroll = 0;
            if (wmax) { // thin scrollbar so the overflow is visible
                int sx = 24 + cols * cw2 + 2;
                DrawRectangle(sx, 104, 3, wvis * 18, (Color){ 36, 40, 50, 255 });
                DrawRectangle(sx, 104 + wall_scroll * wvis * 18 / wrows, 3,
                              wvis * wvis * 18 / wrows + 1,
                              (Color){ 90, 96, 112, 255 });
            }
            for (int i = 0; i < nwall; i++) {
                int col = i % cols, row = i / cols;
                if (row < wall_scroll || row >= wall_scroll + wvis) continue;
                int tx2 = 24 + col * cw2, ty2 = 104 + (row - wall_scroll) * 18;
                bool got = jtab == 2 ? CALD_GOT(i)
                                     : journal_ever_logged(&journal, wall[i].id);
                Rectangle rr2 = { (float)tx2 - 3, (float)ty2 - 3, (float)cw2 - 4, 17 };
                bool hov = CheckCollisionPointRec(GetMousePosition(), rr2);
                if (i == journal_sel)
                    DrawRectangleRec(rr2, (Color){ 44, 40, 52, 255 });
                else if (hov)
                    DrawRectangleRec(rr2, (Color){ 32, 36, 48, 255 });
                if (hov && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) journal_sel = i;
                DrawText(jtab == 2 ? TextFormat("C%d", cald_no[i]) : wall[i].id,
                         tx2, ty2, 10,
                         got ? (Color){ 130, 190, 130, 255 } : (Color){ 90, 96, 112, 255 });
                // the mentor's tick (14.B1): their hand, not yours
                if (jtab == 0 && !got && mentor_note(wall[i].id)) {
                    int mx3 = tx2 + MeasureText(wall[i].id, 10) + 4;
                    Color ink = { 172, 148, 108, 220 };
                    DrawLine(mx3, ty2 + 6, mx3 + 2, ty2 + 9, ink);
                    DrawLine(mx3 + 2, ty2 + 9, mx3 + 6, ty2 + 1, ink);
                }
            }
            #undef CALD_GOT

            int nlearn = 0;
            for (int i = 0; i < cat->ncons && i < 128; i++) if (con_learned[i]) nlearn++;
            int jx = 700;
            DrawText(TextFormat("Constellations learned: %d / %d", nlearn, cat->ncons),
                     GetScreenWidth() - 264, 58, 12, RAYWHITE);

            // ---- selected object detail ----
            if (journal_sel >= 0 && journal_sel < nwall) {
                const Dso *d = &wall[journal_sel];
                bool skybound = strcmp(d->type, "LUN") && strcmp(d->type, "SOL");
                // the mentor's entry, if their logbook holds one (14.B1)
                const MentorEntry *mnote = jtab == 0 ? mentor_note(d->id) : NULL;
                DrawRectangleLines(jx - 8, 82, 520, mnote ? 212 : 168,
                                   (Color){ 60, 66, 80, 255 });
                int ci = skybound ? catalog_nearest_con(cat, d) : -1;
                Color hd = RAYWHITE, tx3 = { 170, 178, 195, 255 };
                DrawText(TextFormat("%s%s%s", d->id, d->common[0] ? " - " : "",
                                    d->common), jx + 4, 92, 16, hd);
                if (skybound)
                    DrawText(TextFormat("%s in %s%s", catalog_type_name(d->type),
                                        ci >= 0 ? cat->cons[ci].name : "?",
                                        ci >= 0 && ci < 128 && !con_learned[ci]
                                            ? " (not yet traced)" : ""),
                             jx + 4, 114, 12, tx3);
                else
                    DrawText(!strcmp(d->type, "LUN") ? "lunar surface feature"
                                                     : "solar system body",
                             jx + 4, 114, 12, tx3);
                double rah = d->ra / 15.0;
                int rh = (int)rah;
                double rm = (rah - rh) * 60.0;
                DrawText(TextFormat("RA %dh %04.1fm   Dec %+.0f deg %02.0f'   (%s)",
                                    rh, rm, floor(fabs((double)d->dec)) * (d->dec < 0 ? -1 : 1),
                                    (fabs((double)d->dec) - floor(fabs((double)d->dec))) * 60.0,
                                    d->desig[0] ? d->desig : "-"),
                         jx + 4, 134, 12, tx3);
                DrawText(TextFormat("mag %.1f   size %.0f' x %.0f'", d->mag, d->maj, d->min),
                         jx + 4, 154, 12, tx3);

                // logging history (rescanned when the selection changes)
                static int hist_for = -1;
                static int hist_count;
                static char hist_last[20];
                if (hist_for != journal_sel) {
                    hist_for = journal_sel;
                    hist_count = 0;
                    hist_last[0] = 0;
                    FILE *hf = fopen(obs_path, "r");
                    if (hf) {
                        char hb[200];
                        while (fgets(hb, sizeof hb, hf)) {
                            char hid[16], hdate[20];
                            if (sscanf(hb, "%19[^,],%15[^,]", hdate, hid) == 2 &&
                                !strcmp(hid, d->id)) {
                                hist_count++;
                                snprintf(hist_last, sizeof hist_last, "%.10s", hdate);
                            }
                        }
                        fclose(hf);
                    }
                }
                DrawText(hist_count
                             ? TextFormat("logged %d time%s, last %s", hist_count,
                                          hist_count == 1 ? "" : "s", hist_last)
                             : "never logged",
                         jx + 4, 174, 12,
                         hist_count ? (Color){ 130, 190, 130, 255 }
                                    : (Color){ 150, 120, 90, 255 });
                const BestView *bv = journal_best_view(&journal, d->id);
                if (bv)
                    DrawText(TextFormat("best view: %.0fmm, Bortle %.0f, seeing %.1f\"",
                                        bv->ap_mm, bv->bortle, bv->seeing),
                             jx + 4, 234, 12, (Color){ 235, 210, 140, 255 });
                if (mnote) { // their hand, under yours (14.B1)
                    DrawText(TextFormat("%s, %s:", MENTOR_NAME, mnote->date),
                             jx + 4, 256, 10, (Color){ 140, 122, 92, 255 });
                    DrawText(TextFormat("\"%s\"", mnote->note),
                             jx + 4, 270, 12, (Color){ 172, 148, 108, 255 });
                }

                // ---- sketch thumbnail (SPEC 14 A2): the journal as notebook ----
                // newest sketch file for this object, rescanned on selection
                static int sk_for = -1, sk_tab = -1;
                static Sketch sk_thumb;
                static bool sk_ok = false;
                static long sk_night = -1;
                if (sk_for != journal_sel || sk_tab != jtab) {
                    sk_for = journal_sel;
                    sk_tab = jtab;
                    char sk_file[128];
                    sk_night = sketch_find_latest(d->id, sk_file, sizeof sk_file);
                    sk_ok = sk_night >= 0 && sketch_load(&sk_thumb, sk_file);
                }
                bool sk_shown = sk_ok;
                int pane_y = mnote ? 302 : 258; // below the (grown) pane
                if (sk_shown) {
                    Rectangle fr = { (float)(jx + 366), (float)(pane_y + 4),
                                     146, 146 };
                    DrawRectangleRec(fr, (Color){ 10, 12, 16, 255 });
                    DrawRectangleLinesEx(fr, 1, (Color){ 96, 88, 66, 255 });
                    Vector2 cen = { fr.x + fr.width / 2, fr.y + fr.height / 2 };
                    DrawCircleLines((int)cen.x, (int)cen.y, 66,
                                    (Color){ 55, 58, 66, 255 });
                    sketch_draw(&sk_thumb, cen, 66,
                                (Color){ 205, 208, 215, 230 }, 1.0f);
                    DrawText(sk_thumb.date[0]
                                 ? TextFormat("sketched %s", sk_thumb.date)
                                 : "from the sketchbook",
                             jx + 366, pane_y + 156, 10, tx3);
                    static bool sk_exported = false; // test hook, once per run
                    if (ui_button((Rectangle){ (float)(jx + 366),
                                               (float)(pane_y + 172), 146, 24 },
                                  "Export PNG") ||
                        (!sk_exported && getenv("STARGAZER_EXPORT_SKETCH"))) {
                        sketch_export_png(&sk_thumb, d->id, sk_night);
                        sk_exported = true;
                    }
                }

                // is it observable this evening? (22:00 local on the current day)
                if (!skybound) goto detail_done;
                double eve = sv.today + 0.17 + 10.0 / 24.0;
                double alt2, az2;
                astro_altaz_from_j2000(eve, cfg->longitude, cfg->latitude,
                                       d->ra, d->dec, &alt2, &az2);
                const char *place = alt2 > 40 ? "high overhead" : alt2 > 20 ? "well placed"
                                  : alt2 > 5 ? "low" : "not up";
                DrawText(TextFormat("tonight at 10pm: %s (alt %.0f)", place, alt2),
                         jx + 4, 194, 12,
                         alt2 > 20 ? (Color){ 130, 190, 130, 255 }
                                   : (Color){ 150, 158, 175, 255 });
                double dlst = fmod(fmod(d->ra - astro_lst_deg(eve, cfg->longitude), 360.0)
                                   + 360.0, 360.0);
                double best_ra_month = dlst / 360.0 * 365.25;
                if (alt2 <= 20 && d->dec > cfg->latitude - 90 + 5)
                    DrawText(TextFormat("best in ~%.0f days", best_ra_month),
                             jx + 4, 214, 12, (Color){ 150, 158, 175, 255 });
                else if (d->dec <= cfg->latitude - 90 + 5)
                    DrawText("never rises from this site", jx + 4, 214, 12,
                             (Color){ 150, 120, 90, 255 });

                if (ui_button((Rectangle){ (float)(jx + 360), 92, 144, 30 },
                              save_has_target(&sv, d->id) ? "Remove from plan"
                                                          : "Add to plan")) {
                    save_toggle_target(&sv, d->id);
                    save_commit(&sv, save_path, mar.active);
                }

                // where it sits in the sky: mini finder chart (leaves the
                // right column to the sketch frame when one is displayed)
                draw_finder_map(cat, d, ci,
                                (Rectangle){ (float)(jx - 8), (float)pane_y,
                                             sk_shown ? 362.0f : 520.0f,
                                             (float)(GetScreenHeight() - pane_y
                                                     - 60) });
                detail_done:;
            }

            if (jtab < 6) { // the programs/stats tabs use this space
                // below whichever is lower: the fixed anchor or the wall's
                // last row (NGC/Moon walls run past 320 and were overdrawn)
                int wall_rows = (nwall + (jtab < 3 ? 10 : 3)) / (jtab < 3 ? 11 : 4);
                int ry2 = 104 + wall_rows * 18 + 36;
                if (ry2 < 320) ry2 = 320;
                DrawText("Recent observations:", 24, ry2 - 20, 12, (Color){ 150, 158, 175, 255 });
                // humanized rows (14 C5): date / id / RP / note, newest
                // first — never the raw CSV line
                static struct {
                    char date[12], id[16], note[64];
                    long rp;
                    bool mech; // bonus/recovery row: no object id to show
                } rrows[8];
                static int rshown = 0;
                static long rkey = -1;
                long key_now = journal.rp * 1000 + journal.nlogged + slot;
                if (key_now != rkey) { // re-read only when the logbook changed
                    rkey = key_now;
                    rshown = 0;
                    FILE *jf = fopen(obs_path, "r");
                    if (jf) {
                        char raw[8][200];
                        int nl = 0;
                        char buf[200];
                        if (fgets(buf, sizeof buf, jf)) {
                            while (fgets(buf, sizeof buf, jf)) {
                                snprintf(raw[nl % 8], 200, "%s", buf);
                                nl++;
                            }
                        }
                        fclose(jf);
                        int take = nl < 8 ? nl : 8;
                        for (int k = 0; k < take; k++) { // newest first
                            const char *src = raw[(nl - 1 - k) % 8];
                            char date[20], id[16], what[64];
                            long rp2 = 0;
                            what[0] = 0;
                            if (sscanf(src, "%19[^,],%15[^,],%ld,%63[^,\n]",
                                       date, id, &rp2, what) < 3)
                                continue;
                            date[10] = 0; // drop the clock time
                            snprintf(rrows[rshown].date, 12, "%s", date);
                            snprintf(rrows[rshown].id, 16, "%s", id);
                            rrows[rshown].rp = rp2;
                            rrows[rshown].mech = ledger_row_is_mech(id);
                            // the 4th column is a note only on award rows;
                            // on eyepiece logs it's the instrument
                            bool note2 = what[0] && strcmp(what, "-") &&
                                         !is_scope_name(what);
                            snprintf(rrows[rshown].note, 64, "%.55s",
                                     note2 ? what : "");
                            rshown++;
                        }
                    }
                }
                for (int k = 0; k < rshown; k++) {
                    Color rc2 = { 170, 178, 195, 255 };
                    Color dim2 = { 120, 128, 145, 255 };
                    DrawText(rrows[k].date, 24, ry2 + k * 16, 10, dim2);
                    if (!rrows[k].mech)
                        DrawText(rrows[k].id, 112, ry2 + k * 16, 10, rc2);
                    DrawText(TextFormat("%+ld RP", rrows[k].rp),
                             228, ry2 + k * 16, 10,
                             (Color){ 150, 180, 150, 255 });
                    if (rrows[k].note[0] || rrows[k].mech)
                        DrawText(rrows[k].note[0] ? rrows[k].note : rrows[k].id,
                                 300, ry2 + k * 16, 10, dim2);
                }
                if (!rshown)
                    DrawText("none yet - get outside", 24, ry2, 10,
                             (Color){ 100, 106, 120, 255 });
            }

            if (ui_button((Rectangle){ 24, (float)GetScreenHeight() - 48, 140, 36 },
                          journal_from == SCR_SESSION ? "Back to session"
                                                      : "Back"))
                back = true;
            if (journal_from == SCR_SESSION) {
                // mid-night visit (14 C5): show the running clock, and put
                // the volume knobs in reach without leaving for the menu
                int vy = GetScreenHeight() - 42;
                char tnow[8];
                fmt_time(jd, cfg, tnow, sizeof tnow);
                DrawText(paused ? TextFormat("%s - session paused", tnow)
                                : TextFormat("%s - the night rolls on while "
                                             "you read", tnow),
                         180, vy - 16, 10, (Color){ 150, 158, 175, 255 });
                bool vch = false;
                double *vols[3] = { &cfg->sound_volume, &cfg->ambience_volume,
                                    &cfg->music_volume };
                const char *vlab[3] = { "sound", "ambience", "music" };
                for (int v = 0; v < 3; v++) {
                    int vx = 180 + v * 160;
                    DrawText(vlab[v], vx, vy + 8, 10, (Color){ 130, 140, 160, 255 });
                    if (ui_button((Rectangle){ (float)(vx + 52), (float)vy, 22, 24 }, "-")) {
                        *vols[v] = *vols[v] > 0.15 ? *vols[v] - 0.1 : 0;
                        vch = true;
                    }
                    DrawText(TextFormat("%.0f%%", *vols[v] * 100),
                             vx + 80, vy + 6, 12, RAYWHITE);
                    if (ui_button((Rectangle){ (float)(vx + 116), (float)vy, 22, 24 }, "+")) {
                        if (*vols[v] < 1) *vols[v] += 0.1;
                        if (*vols[v] > 1) *vols[v] = 1;
                        vch = true;
                    }
                }
                if (vch) {
                    audio_set_volume((float)cfg->sound_volume);
                    audio_set_ambience_volume((float)cfg->ambience_volume);
                    audio_set_music_volume((float)cfg->music_volume);
                    Config tosave = *cfg; // keep the save's site out of the cfg
                    tosave.latitude = def_lat;
                    tosave.longitude = def_lon;
                    tosave.home_bortle = def_bortle;
                    config_save(&tosave, "settings.cfg");
                }
            }
#ifdef STARGAZER_DEMO
            { // right-aligned so it clears the in-session volume rows
                const char *dw = "DEMO WEEK - the walls fill in over years, not days";
                DrawText(dw, GetScreenWidth() - MeasureText(dw, 10) - 24,
                         GetScreenHeight() - 36, 10, (Color){ 235, 210, 140, 180 });
            }
#endif
            EndDrawing();
            if (back) {
                screen = journal_from;
                journal_from = SCR_CALENDAR;
            }
        }
    }

    if (!mar.active) // a marathon's borrowed sv must never reach the disk
        save_commit(&sv, save_path, mar.active);
    return 0;
}
