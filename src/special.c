#include "special.h"
#include "astro.h"
#include "solarsys.h"
#include "weather.h"
#include "util.h"
#include <math.h>
#include <string.h>

#define D2R 0.01745329252
#define MAX_CAND 64
#define NSAMP 5

static double sun_alt_at(double jd, const Config *cfg) {
    double ra, dec, alt, az;
    astro_sun_radec(jd, &ra, &dec);
    astro_altaz_from_j2000(jd, cfg->longitude, cfg->latitude, ra, dec, &alt, &az);
    return alt;
}

// Highest altitude a fixed RA/Dec reaches across the night's sample times.
static double max_alt(const double *samp, int ns, const Config *cfg,
                      double ra, double dec) {
    double best = -90;
    for (int i = 0; i < ns; i++) {
        double alt, az;
        astro_altaz_from_j2000(samp[i], cfg->longitude, cfg->latitude,
                               ra, dec, &alt, &az);
        if (alt > best) best = alt;
    }
    return best;
}

static void add_cand(const Dso **cand, int *nc, const Dso *d) {
    if (*nc < MAX_CAND) cand[(*nc)++] = d;
}

// Bright doubles and planets riding above 25 deg: the moonlight/poor-sky pool.
static void add_doubles_planets(const Dso **cand, int *nc, const Catalog *cat,
                                const Config *cfg, const double *samp, int ns) {
    for (int i = 0; i < cat->ndbls; i++) {
        const DoubleStar *db = &cat->dbls[i];
        if (db->mag1 > 5.5f || db->mag2 > 8.0f || db->sep_arcsec < 1.0f) continue;
        if (max_alt(samp, ns, cfg, db->ra, db->dec) > 25)
            add_cand(cand, nc, &cat->dbl_dsos[i]);
    }
    const Dso *sold = solarsys_dsos(samp[ns / 2]);
    for (int i = 1; i < SOLAR_NBODIES; i++) { // skip the Moon itself
        if (sold[i].mag > 6.5f) continue;     // Neptune is no showpiece
        double best = -90;
        for (int s = 0; s < ns; s++) {
            const SolarBody *sol = solarsys_get(samp[s]);
            double alt, az;
            astro_altaz_from_j2000(samp[s], cfg->longitude, cfg->latitude,
                                   sol[i].ra, sol[i].dec, &alt, &az);
            if (alt > best) best = alt;
        }
        if (best > 25) add_cand(cand, nc, &sold[i]);
    }
}

const Dso *special_for_night(long night, unsigned world_seed,
                             const Catalog *cat, const Config *cfg) {
    static long m_night = -1;
    static unsigned m_seed;
    static const Dso *m_dso;
    if (night == m_night && world_seed == m_seed) return m_dso;
    m_night = night;
    m_seed = world_seed;
    m_dso = NULL;

    // dark window: astronomical darkness, nautical as a summer fallback
    double noon = night + 0.17;
    double t0 = -1, t1 = -1;
    for (int pass = 0; pass < 2 && t0 < 0; pass++) {
        double lim = pass ? -12.0 : -18.0;
        for (double t = noon; t < noon + 1.0; t += 10.0 / 1440.0) {
            if (sun_alt_at(t, cfg) < lim) {
                if (t0 < 0) t0 = t;
                t1 = t;
            }
        }
    }
    if (t0 < 0 || t1 - t0 < 30.0 / 1440.0) return NULL; // no real night

    double samp[NSAMP];
    for (int i = 0; i < NSAMP; i++)
        samp[i] = t0 + (t1 - t0) * i / (NSAMP - 1);
    double mid = samp[NSAMP / 2];

    const SolarBody *sol = solarsys_get(mid);
    double moon_alt, moon_az;
    astro_altaz_from_j2000(mid, cfg->longitude, cfg->latitude,
                           sol[0].ra, sol[0].dec, &moon_alt, &moon_az);
    float illum = sol[0].illum;
    bool moon_up = moon_alt > 10;
    Weather w = weather_for_night(night, world_seed);

    const Dso *cand[MAX_CAND];
    int nc = 0;
    if (moon_up && illum >= 0.45f) {
        // bright moon: feature the Moon itself — relief on tonight's terminator
        double ss = solarsys_moon_subsolar_lon(mid);
        int nf;
        const LunarFeature *lf = solarsys_features(&nf);
        const Dso *fd = solarsys_feature_dsos();
        for (int i = 0; i < nf; i++) {
            if (lf[i].type == LF_MARE || lf[i].type == LF_RAY) continue;
            if (lf[i].min_ap_mm > 150) continue; // keep it reachable
            float la = lf[i].lat * (float)D2R, lo = lf[i].lon * (float)D2R;
            if (cosf(la) * cosf(lo) < 0.05f) continue;
            float ang = acosf(cosf(la) * cosf(lo - (float)(ss * D2R)));
            if (ang > 1.53f || fabsf(ang - 1.5708f) > 0.31f) continue;
            add_cand(cand, &nc, &fd[i]);
        }
        add_doubles_planets(cand, &nc, cat, cfg, samp, NSAMP);
    } else if (w.transparency < 0.6f || (moon_up && illum >= 0.15f)) {
        // hazy sky or moonlight: point sources punch through
        add_doubles_planets(cand, &nc, cat, cfg, samp, NSAMP);
    } else {
        // dark window: a faint fuzzy worth chasing
        for (int i = 0; i < cat->ndsos; i++) {
            const Dso *d = &cat->dsos[i];
            bool faint = !strcmp(d->type, "GAL") || !strcmp(d->type, "SNR") ||
                         d->mag >= 8.5f;
            if (!faint) continue;
            if (max_alt(samp, NSAMP, cfg, d->ra, d->dec) > 25)
                add_cand(cand, &nc, d);
        }
    }
    if (nc == 0) { // theme came up dry: anything well-placed
        add_doubles_planets(cand, &nc, cat, cfg, samp, NSAMP);
        for (int i = 0; i < cat->ndsos && nc < MAX_CAND; i++)
            if (max_alt(samp, NSAMP, cfg, cat->dsos[i].ra, cat->dsos[i].dec) > 25)
                add_cand(cand, &nc, &cat->dsos[i]);
    }
    if (nc == 0) return NULL;

    m_dso = cand[fl_hash2((unsigned)night, world_seed ^ 0x5EC1A1u) % (unsigned)nc];
    return m_dso;
}
