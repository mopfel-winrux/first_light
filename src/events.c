#include "events.h"
#include "astro.h"
#include "solarsys.h"
#include <math.h>
#include "util.h"
#include <stdio.h>
#include <string.h>

static unsigned g_seed = 1;

void events_init(unsigned world_seed) { g_seed = world_seed; }

static const Shower SHOWERS[] = {
    { "Quadrantids", 1, 3, 120, 230.0f, 49.0f },
    { "Lyrids", 4, 22, 18, 271.0f, 34.0f },
    { "Eta Aquariids", 5, 6, 50, 338.0f, -1.0f },
    { "Perseids", 8, 12, 100, 48.0f, 58.0f },
    { "Orionids", 10, 21, 20, 95.0f, 16.0f },
    { "Leonids", 11, 17, 15, 152.0f, 22.0f },
    { "Geminids", 12, 14, 150, 112.0f, 33.0f },
    { "Ursids", 12, 22, 10, 217.0f, 76.0f },
};
#define NSHOWERS ((int)(sizeof SHOWERS / sizeof *SHOWERS))

const Shower *events_active_shower(double jd) {
    int y, mo, d, h, mi, s;
    for (int off = -2; off <= 2; off++) {
        astro_jd_to_civil(jd - off, &y, &mo, &d, &h, &mi, &s);
        for (int i = 0; i < NSHOWERS; i++)
            if (SHOWERS[i].month == mo && SHOWERS[i].day == d)
                return &SHOWERS[i];
    }
    return NULL;
}

void events_weather_insurance(long night, Weather *w) {
    // The peak night itself is guaranteed usable (SPEC: frustration-proofing).
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(night + 0.5, &y, &mo, &d, &h, &mi, &s);
    bool peak = false;
    for (int i = 0; i < NSHOWERS; i++)
        if (SHOWERS[i].month == mo && SHOWERS[i].day == d) peak = true;
    // comets get their brightest week insured too
    const Dso *c = events_comet(night + 0.6);
    if (c && c->mag < 6.5f) peak = true;
    if (peak && w->cloud > 0.35f) w->cloud = 0.25f;
}

// ---- procedural comets ----
static Dso comet;
static double comet_cache_jd = -1e9;
static bool comet_on;

const Dso *events_comet(double jd) {
    if (fabs(jd - comet_cache_jd) > 0.25) {
        comet_cache_jd = jd;
        long cyc = (long)((jd - 2460000.0) / 120.0);
        unsigned h = fl_hash2((unsigned)cyc, g_seed);
        comet_on = false;
        if ((h & 0xFF) < 102) { // ~40% of cycles
            double day = jd - 2460000.0 - cyc * 120.0; // 0..120 in the cycle
            if (day >= 30 && day <= 62) {
                double prog = (day - 30.0) / 32.0; // 0..1 across apparition
                unsigned h2 = fl_hash2(h, 7);
                float ra0 = (h2 & 0xFFFF) / 65535.0f * 360.0f;
                float dec0 = ((h2 >> 16) / 65535.0f - 0.5f) * 50.0f;
                memset(&comet, 0, sizeof comet);
                char letter = 'a' + (char)(cyc % 26);
                int y, mo, d, hh, mi, s;
                astro_jd_to_civil(jd, &y, &mo, &d, &hh, &mi, &s);
                snprintf(comet.id, sizeof comet.id, "Comet %d%c", y % 100, letter);
                snprintf(comet.type, sizeof comet.type, "COM");
                comet.ra = (float)fmod(ra0 + prog * 28.0, 360.0);
                comet.dec = dec0 + (float)prog * 12.0f - 6.0f;
                comet.mag = 8.2f - 3.4f * sinf((float)prog * 3.14159f);
                comet.maj = 8.0f;
                comet.min = 8.0f;
                astro_radec_to_vec(comet.ra, comet.dec, comet.v);
                comet_on = true;
            }
        }
    }
    return comet_on ? &comet : NULL;
}

// Is this ledger id a shower name? Journal rows use the bare shower name
// as the award id; stats/awards classify through here, so a shower added
// to SHOWERS is picked up everywhere at once.
bool events_is_shower_name(const char *id) {
    for (unsigned i = 0; i < sizeof SHOWERS / sizeof *SHOWERS; i++)
        if (!strcmp(id, SHOWERS[i].name)) return true;
    return false;
}

const Shower *events_shower_on_night(long night, bool *is_peak) {
    // date convention matches events_weather_insurance (night + 0.5), so the
    // badged peak night is exactly the insured one
    static const int offs[3] = { 0, -1, 1 }; // prefer the peak itself
    int y, mo, d, h, mi, s;
    for (int k = 0; k < 3; k++) {
        astro_jd_to_civil(night + offs[k] + 0.5, &y, &mo, &d, &h, &mi, &s);
        for (int i = 0; i < NSHOWERS; i++)
            if (SHOWERS[i].month == mo && SHOWERS[i].day == d) {
                if (is_peak) *is_peak = offs[k] == 0;
                return &SHOWERS[i];
            }
    }
    if (is_peak) *is_peak = false;
    return NULL;
}

bool events_comet_on_night(long night, char *id, int idcap, float *mag) {
    const Dso *c = events_comet(night + 0.6);
    if (!c || c->mag > 9.0f) return false;
    if (id) snprintf(id, (size_t)idcap, "%s", c->id);
    if (mag) *mag = c->mag;
    return true;
}

bool events_iss_on_night(long night) {
    return events_iss_pass(night, NULL, NULL, NULL, NULL, NULL);
}

bool events_marathon_night(long night) {
    // Messier Marathon window: the March nights around new moon (all 110 are
    // theoretically catchable in one dusk-to-dawn run near the equinox).
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(night + 0.17, &y, &mo, &d, &h, &mi, &s);
    if (mo != 3) return false;
    double frac;
    bool wax;
    astro_moon_phase(night + 0.35, &frac, &wax);
    return frac < 0.06;
}

// ---- renewable moonlit content (SPEC 14 C2) ----

// Jupiter System II central meridian as seen from Earth, Project Pluto's
// empirical fit (projectpluto.com/grs_form.htm): CM2 = 181.62 +
// 870.1869147 * JD plus four periodic terms covering Earth-Jupiter
// geometry, light time, and the eccentricity of Jupiter's orbit. (The
// sun-referenced 870.1869 rate, not the sidereal 870.270 — a bare
// sidereal-rate line drifts ~30 deg/yr against the geocentric CM.)
// Cross-checked against an IAU System III sub-Earth computation anchored
// to BAA/JUPOS: transits land within ~10 min across 2026-2028.
// The Great Red Spot's adopted System II longitude: 80 deg at
// JD 2461041.5 (2026 Jan 1.0) — JUPOS measured L2 = 79 on 2025 Dec 1 —
// drifting +1.6 deg per 30.44 d, about the 2020-2025 mean (JUPOS; the
// year-to-year rate has wandered between ~+0.8 and ~+2 deg/month).
// Returns the wrapped CM-GRS offset in (-180, 180]; 0 = GRS on the meridian.
static double jup_grs_delta(double jd) {
    const double d2r = 0.017453292519943295;
    double jm = (jd - 2455636.938) * 360.0 / 4332.89709; // Jupiter mean anom.
    double eqn = 5.55 * sin(jm * d2r);                   // equation of center
    double ang = (jd - 2451870.628) * 360.0 / 398.884 - eqn; // synodic phase
    double cm2 = 181.62 + 870.1869147 * jd + 11.0 * sin(ang * d2r) +
                 5.0 * cos(ang * d2r) - 1.25 * cos(jm * d2r) - eqn;
    double grs = 80.0 + 1.6 * (jd - 2461041.5) / 30.44;
    double x = fmod(cm2 - grs, 360.0);
    if (x < 0) x += 360.0;
    if (x > 180.0) x -= 360.0;
    return x;
}

// Is this moment observable Jupiter time? (dark-ish sky, planet well up)
static bool jup_obs_ok(double t, double lon_deg, double lat_deg) {
    double sra, sdec, salt, saz;
    astro_sun_radec(t, &sra, &sdec);
    astro_altaz_from_j2000(t, lon_deg, lat_deg, sra, sdec, &salt, &saz);
    if (salt > -9.0) return false;
    double jra, jdec, r, delta, jalt, jaz;
    astro_planet_geo(t, 3 /* Jupiter */, &jra, &jdec, &r, &delta, NULL);
    astro_altaz_from_j2000(t, lon_deg, lat_deg, jra, jdec, &jalt, &jaz);
    return jalt > 12.0;
}

bool events_jupiter_on_night(long night, double lon_deg, double lat_deg,
                             char *what, int cap, double *t_mid,
                             double *t0, double *t1) {
    static const char *GAL[4] = { "Io", "Europa", "Ganymede", "Callisto" };
    const double STEP = 5.0 / 1440.0;
    const double N0 = night + 0.45, N1 = night + 1.08;

    // coarse gate first: if Jupiter never clears the horizon-ish band at
    // four sample hours, skip ~360 fine ephemeris steps (the calendar
    // calls this for 29 nights in one frame)
    {
        bool any = false;
        for (double t = N0; t <= N1 && !any; t += 45.0 / 1440.0)
            any = jup_obs_ok(t, lon_deg, lat_deg);
        if (!any) return false;
    }

    // first pass: a GRS meridian transit during observable hours
    double prev = 0;
    bool prev_ok = false;
    for (double t = N0; t <= N1; t += STEP) {
        if (!jup_obs_ok(t, lon_deg, lat_deg)) { prev_ok = false; continue; }
        double dl = jup_grs_delta(t);
        if (prev_ok && prev < 0 && dl >= 0 && dl - prev < 180.0) {
            double mid = t - STEP + STEP * (prev / (prev - dl));
            if (what) snprintf(what, (size_t)cap, "GRS transits");
            if (t_mid) *t_mid = mid;
            if (t0) *t0 = mid - 40.0 / 1440.0; // the spot shows ~40 min
            if (t1) *t1 = mid + 40.0 / 1440.0; // either side of center
            return true;
        }
        prev = dl;
        prev_ok = true;
    }

    // second pass: a Galilean moon reaching Jupiter's disk (transit or
    // occultation ingress — both start at the limb, which is the event)
    int inside[4] = { 0, 0, 0, 0 };
    bool have_prev = false;
    for (double t = N0; t <= N1; t += STEP) {
        if (!jup_obs_ok(t, lon_deg, lat_deg)) { have_prev = false; continue; }
        float xy[4][2];
        solarsys_galilean(t, xy);
        for (int i = 0; i < 4; i++) {
            int in = xy[i][0] * xy[i][0] + xy[i][1] * xy[i][1] < 1.0f;
            if (in && !inside[i] && have_prev) { // ingress at the limb
                if (what)
                    snprintf(what, (size_t)cap, "%s at Jupiter's limb", GAL[i]);
                if (t_mid) *t_mid = t;
                if (t0) *t0 = t - 5.0 / 1440.0;
                if (t1) *t1 = t + 60.0 / 1440.0; // the crossing takes a while
                return true;
            }
            inside[i] = in;
        }
        have_prev = true;
    }
    return false;
}

int events_libration_features(long night, char ids[][16], int max) {
    // Pseudo-libration (believable, not Meeus): the Moon's limb nods on a
    // ~27.2-day cycle; each cycle hashes 2-3 limb/near-limb features "well
    // presented" during a 6-night favorable window. Deterministic in
    // (night, world_seed); pays first-time-style x2 via journal.libration_ids.
    double phase = fmod((double)night - 2451545.0, 27.2);
    long cyc = (long)(((double)night - 2451545.0) / 27.2);
    unsigned h = fl_hash2((unsigned)cyc, g_seed ^ 0x11B8u);
    double w0 = (h & 0xFF) / 255.0 * 21.0; // window start inside the cycle
    if (phase < w0 || phase > w0 + 6.0) return 0;

    int nf;
    const LunarFeature *lf = solarsys_features(&nf);
    int limb[40], nl = 0;
    for (int i = 0; i < nf && nl < 40; i++)
        if (fabsf(lf[i].lon) > 45.0f || fabsf(lf[i].lat) > 48.0f)
            limb[nl++] = i;
    if (nl == 0) return 0;

    int want = 2 + (int)(h >> 9 & 1);
    if (want > max) want = max;
    if (want > nl) want = nl;
    int got = 0;
    for (int k = 0; k < want; k++) {
        int pick = (int)(fl_hash2(h, (unsigned)(13 + k)) % (unsigned)nl);
        while (limb[pick] < 0) pick = (pick + 1) % nl; // dedupe
        snprintf(ids[got], 16, "%s", lf[limb[pick]].name);
        limb[pick] = -1;
        got++;
    }
    return got;
}

bool events_comet_story(long night, char *line, int cap) {
    // The apparition arc, named. Same cycle math as events_comet; the name
    // is presentation only — ledger ids stay the stable "Comet NNx" form.
    // No overlap with the club roster or the mentor: comet discoverers
    // are strangers from far away, as they should be.
    static const char *SURNAMES[12] = {
        "Tanaka", "Ferreira", "Kowalski", "Diaz",  "Novak",  "Mbeki",
        "Silva",  "Moreau",   "Petrov",   "Hale",  "Bakshi", "Lindqvist",
    };
    double jd = night + 0.6;
    long cyc = (long)((jd - 2460000.0) / 120.0);
    unsigned h = fl_hash2((unsigned)cyc, g_seed);
    if ((h & 0xFF) >= 102) return false;
    double day = jd - 2460000.0 - cyc * 120.0;
    if (day < 30 || day > 62) return false;

    unsigned hn = fl_hash2(h, 0xC03E7u);
    const char *nm = SURNAMES[hn % 12];
    int y, mo, d, hh, mi, s;
    astro_jd_to_civil(2460000.0 + cyc * 120.0 + 30.0, &y, &mo, &d, &hh, &mi, &s);
    // IAU designation, "C/2026 Q2" style: C/ for a long-period comet, the
    // half-month letter of the discovery date (A = Jan 1-15, B = Jan 16-31,
    // ... I skipped, per the IAU scheme), then the count within that
    // half-month.
    static const char HM[] = "ABCDEFGHJKLMNOPQRSTUVWXY";
    char desig[16];
    snprintf(desig, sizeof desig, "C/%d %c%d", y,
             HM[(mo - 1) * 2 + (d > 15 ? 1 : 0)], 1 + (int)(hn >> 12 & 7));

    double prog = (day - 30.0) / 32.0; // 0..1; mag peaks at 0.5
    float mag = 8.2f - 3.4f * sinf((float)prog * 3.14159f);
    if (prog < 0.12)
        snprintf(line, (size_t)cap, "Comet %s (%s) discovered", desig, nm);
    else if (prog < 0.4) {
        int by2, bm2, bd2;
        astro_jd_to_civil(2460000.0 + cyc * 120.0 + 30.0 + 0.4 * 32.0,
                          &by2, &bm2, &bd2, &hh, &mi, &s);
        snprintf(line, (size_t)cap, "Comet %s brightening - best week %d/%d",
                 nm, bm2, bd2);
    } else if (prog <= 0.62)
        snprintf(line, (size_t)cap, "Comet %s at its best (mag %.1f)", nm, mag);
    else
        snprintf(line, (size_t)cap, "Comet %s fading (mag %.1f)", nm, mag);
    return true;
}

bool events_iss_pass(long night, double *start_jd, double *dur_days,
                     float *az0, float *sweep, float *peak_alt) {
    unsigned h = fl_hash2((unsigned)night, g_seed ^ 0x155u);
    if ((h & 0xFF) > 80) return false; // ~30% of nights get a good pass
    // evening pass between ~21:00 and 23:00 local (JD night+0.17 is local noon)
    double t0 = night + 0.17 + (9.0 + (h >> 8 & 0x7F) / 127.0 * 2.0) / 24.0;
    if (start_jd) *start_jd = t0;
    if (dur_days) *dur_days = 5.0 / 1440.0; // ~5 minutes
    if (az0) *az0 = (h >> 15 & 0xFF) / 255.0f * 180.0f + 90.0f; // start S-ish
    if (sweep) *sweep = 150.0f;
    if (peak_alt) *peak_alt = 35.0f + (h >> 23 & 0x1F);
    return true;
}
