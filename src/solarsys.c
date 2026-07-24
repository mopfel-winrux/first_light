#include "solarsys.h"
#include "astro.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

#define D2R (3.14159265358979323846 / 180.0)

static const char *NAMES[SOLAR_NBODIES] = {
    "Moon", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune",
};
// apparent equatorial diameter (arcsec) at 1 AU
static const float DIAM_1AU[7] = { 6.74f, 16.92f, 9.36f, 196.9f, 166.5f, 70.5f, 67.0f };
// absolute visual magnitudes (at 1 AU from both sun and earth)
static const float ABSMAG[7] = { -0.42f, -4.40f, -1.52f, -9.40f, -8.88f, -7.19f, -6.87f };

static double cache_jd = -1;
static SolarBody bodies[SOLAR_NBODIES];
static Dso sol_dsos[SOLAR_NBODIES];

static void recompute(double jd) {
    // Moon
    SolarBody *m = &bodies[0];
    m->name = NAMES[0];
    astro_moon_radec(jd, &m->ra, &m->dec);
    double dist = astro_moon_dist_km(jd);
    m->angsize_arcsec = (float)(2.0 * asin(1737.4 / dist) / D2R * 3600.0);
    double f;
    bool wax;
    astro_moon_phase(jd, &f, &wax);
    m->illum = (float)f;
    m->limb_pa_deg = (float)astro_moon_limb_angle(jd);
    // rough visual magnitude by phase
    m->mag = -12.7f + (1.0f - m->illum) * 9.0f;
    m->is_moon = true;
    astro_radec_to_vec(m->ra, m->dec, m->v);

    for (int p = 0; p < 7; p++) {
        SolarBody *b = &bodies[p + 1];
        b->name = NAMES[p + 1];
        double r, delta, il;
        astro_planet_geo(jd, p, &b->ra, &b->dec, &r, &delta, &il);
        b->illum = (float)il;
        b->angsize_arcsec = DIAM_1AU[p] / (float)delta;
        b->mag = ABSMAG[p] + 5.0f * (float)log10(r * delta)
               + (1.0f - (float)il) * 2.2f; // crude phase dimming
        b->is_moon = false;
        b->limb_pa_deg = 0;
        astro_radec_to_vec(b->ra, b->dec, b->v);
    }

    for (int i = 0; i < SOLAR_NBODIES; i++) {
        Dso *d = &sol_dsos[i];
        snprintf(d->id, sizeof d->id, "%s", bodies[i].name);
        snprintf(d->desig, sizeof d->desig, "%s", bodies[i].name);
        d->common[0] = 0;
        snprintf(d->type, sizeof d->type, "SOL");
        d->mag = bodies[i].mag;
        d->ra = (float)bodies[i].ra;
        d->dec = (float)bodies[i].dec;
        d->maj = bodies[i].angsize_arcsec / 60.0f;
        d->min = d->maj;
        memcpy(d->v, bodies[i].v, sizeof d->v);
    }
    cache_jd = jd;
}

const SolarBody *solarsys_get(double jd) {
    if (fabs(jd - cache_jd) > 1e-7) recompute(jd);
    return bodies;
}

const Dso *solarsys_dsos(double jd) {
    solarsys_get(jd);
    return sol_dsos;
}

void solarsys_galilean(double jd, float xy[4][2]) {
    // Meeus ch. 44, low-accuracy method.
    double d = jd - 2451545.0;
    double V = (172.74 + 0.00111588 * d) * D2R;
    double M = (357.529 + 0.9856003 * d) * D2R;
    double N = (20.020 + 0.0830853 * d + 0.329 * sin(V)) * D2R;
    double J = (66.115 + 0.9025179 * d - 0.329 * sin(V)) * D2R;
    double A = 1.915 * sin(M) + 0.020 * sin(2 * M);
    double B = 5.555 * sin(N) + 0.168 * sin(2 * N);
    double K = J + (A - B) * D2R;
    double R = 1.00014 - 0.01671 * cos(M) - 0.00014 * cos(2 * M);
    double r = 5.20872 - 0.25208 * cos(N) - 0.00611 * cos(2 * N);
    double delta = sqrt(r * r + R * R - 2 * r * R * cos(K));
    double psi = asin(R / delta * sin(K)); // rad
    double lam = (34.35 + 0.083091 * d + 0.329 * sin(V)) * D2R + B * D2R;
    double DS = 3.12 * sin(lam + 42.8 * D2R);
    double DE = DS - 2.22 * sin(psi) * cos(lam + 22 * D2R)
              - 1.30 * (r - delta) / delta * sin(lam - 100.5 * D2R);
    double dd = d - delta / 173.0;
    double psid = psi / D2R - B;
    double u[4] = {
        163.8069 + 203.4058646 * dd + psid,
        358.4140 + 101.2916335 * dd + psid,
        5.7176 + 50.2345180 * dd + psid,
        224.8092 + 21.4879800 * dd + psid,
    };
    double G = (331.18 + 50.310482 * dd) * D2R;
    double H = (87.45 + 21.569231 * dd) * D2R;
    u[0] += 0.473 * sin(2 * (u[0] - u[1]) * D2R);
    u[1] += 1.065 * sin(2 * (u[1] - u[2]) * D2R);
    u[2] += 0.165 * sin(G);
    u[3] += 0.843 * sin(H);
    double rr[4] = {
        5.9057 - 0.0244 * cos(2 * (u[0] - u[1]) * D2R),
        9.3966 - 0.0882 * cos(2 * (u[1] - u[2]) * D2R),
        14.9883 - 0.0216 * cos(G),
        26.3627 - 0.1939 * cos(H),
    };
    double sde = sin(DE * D2R);
    for (int i = 0; i < 4; i++) {
        xy[i][0] = (float)(rr[i] * sin(u[i] * D2R));
        xy[i][1] = (float)(-rr[i] * cos(u[i] * D2R) * sde);
    }
}

float solarsys_saturn_ring_tilt(double jd) {
    // Ring plane node at helio longitude ~169.5 deg; opening follows Saturn's
    // travel from it (28.06 deg max). Good to a degree or two — fine visually.
    double ra, dec, r, delta;
    astro_planet_geo(jd, 4, &ra, &dec, &r, &delta, NULL);
    double T = (jd - 2451545.0) / 36525.0;
    double Ls = 49.95424423 + 1222.49362201 * T; // Saturn mean longitude
    return 28.06f * (float)sin((Ls - 169.5) * D2R);
}

#include <stdlib.h>

static LunarFeature feats[80];
static Dso feat_dsos[80];
static int nfeats = 0;

bool solarsys_load_features(const char *datadir) {
    char path[512];
    snprintf(path, sizeof path, "%s/moon_features.csv", datadir);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[256];
    if (!fgets(line, sizeof line, f)) { fclose(f); return false; }
    while (fgets(line, sizeof line, f) && nfeats < 80) {
        LunarFeature *lf = &feats[nfeats];
        char tbuf[12];
        if (sscanf(line, "%23[^,],%11[^,],%f,%f,%f,%f", lf->name, tbuf,
                   &lf->lat, &lf->lon, &lf->size_km, &lf->min_ap_mm) != 6)
            continue;
        lf->type = !strcmp(tbuf, "MARE") ? LF_MARE
                 : !strcmp(tbuf, "CRATER") ? LF_CRATER
                 : !strcmp(tbuf, "MTN") ? LF_MTN
                 : !strcmp(tbuf, "RILLE") ? LF_RILLE : LF_RAY;
        Dso *d = &feat_dsos[nfeats];
        memset(d, 0, sizeof *d);
        snprintf(d->id, sizeof d->id, "%s", lf->name);
        snprintf(d->type, sizeof d->type, "LUN");
        d->mag = 4;
        d->maj = lf->size_km / 3474.0f * 31.0f; // rough arcmin at mean distance
        d->min = d->maj;
        nfeats++;
    }
    fclose(f);
    return nfeats > 0;
}

const LunarFeature *solarsys_features(int *count) {
    if (count) *count = nfeats;
    return feats;
}

const Dso *solarsys_feature_dsos(void) { return feat_dsos; }

double solarsys_moon_subsolar_lon(double jd) {
    double f;
    bool wax;
    astro_moon_phase(jd, &f, &wax);
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    double psi = acos(1.0 - 2.0 * f) / D2R; // elongation 0..180
    return (wax ? 1.0 : -1.0) * (180.0 - psi);
}
