#include "astro.h"
#include <math.h>
#include <string.h>

#define DEG2RAD_ (M_PI / 180.0)
#define RAD2DEG_ (180.0 / M_PI)

static double wrap360(double x) {
    x = fmod(x, 360.0);
    return x < 0 ? x + 360.0 : x;
}

double astro_jd_from_unix(double unix_seconds) {
    return unix_seconds / 86400.0 + 2440587.5;
}

double astro_gmst_deg(double jd) {
    // Meeus 12.4
    double t = (jd - 2451545.0) / 36525.0;
    double gmst = 280.46061837 + 360.98564736629 * (jd - 2451545.0)
                + 0.000387933 * t * t - t * t * t / 38710000.0;
    return wrap360(gmst);
}

double astro_lst_deg(double jd, double lon_deg_east) {
    return wrap360(astro_gmst_deg(jd) + lon_deg_east);
}

double astro_apparent_alt(double true_alt_deg) {
    if (true_alt_deg < -2.0 || true_alt_deg > 89.9) return true_alt_deg;
    double h = true_alt_deg;
    double r_arcmin = 1.02 / tan((h + 10.3 / (h + 5.11)) * DEG2RAD_);
    return h + r_arcmin / 60.0;
}

void astro_sun_radec(double jd, double *ra_deg, double *dec_deg) {
    // Low-precision solar coordinates (Astronomical Almanac / Meeus 25).
    double n = jd - 2451545.0;
    double L = wrap360(280.460 + 0.9856474 * n);
    double g = wrap360(357.528 + 0.9856003 * n) * DEG2RAD_;
    // of-date -> J2000: the engine precesses catalog coordinates itself
    double lam = (L + 1.915 * sin(g) + 0.020 * sin(2.0 * g)
                  - 0.013972 * n / 365.25) * DEG2RAD_;
    double eps = 23.43928 * DEG2RAD_;
    *ra_deg = wrap360(atan2(cos(eps) * sin(lam), cos(lam)) * RAD2DEG_);
    *dec_deg = asin(sin(eps) * sin(lam)) * RAD2DEG_;
}

// Truncated lunar theory (Meeus ch. 47 leading terms). Ecliptic of date.
static void moon_ecliptic(double jd, double *lon_deg, double *lat_deg) {
    double d = jd - 2451545.0;
    double Lp = 218.316 + 13.176396 * d;   // mean longitude
    double M  = 357.529 + 0.9856003 * d;   // sun mean anomaly
    double Mp = 134.963 + 13.064993 * d;   // moon mean anomaly
    double D  = 297.850 + 12.190749 * d;   // mean elongation
    double F  = 93.272 + 13.229350 * d;    // argument of latitude
    double Mr = M * DEG2RAD_, Mpr = Mp * DEG2RAD_, Dr = D * DEG2RAD_, Fr = F * DEG2RAD_;
    *lon_deg = Lp + 6.289 * sin(Mpr) + 1.274 * sin(2 * Dr - Mpr)
             + 0.658 * sin(2 * Dr) + 0.214 * sin(2 * Mpr)
             - 0.186 * sin(Mr) - 0.114 * sin(2 * Fr)
             + 0.059 * sin(2 * Dr - 2 * Mpr) + 0.057 * sin(2 * Dr - Mr - Mpr)
             + 0.053 * sin(2 * Dr + Mpr) + 0.046 * sin(2 * Dr - Mr)
             - 0.041 * sin(Mr - Mpr) - 0.035 * sin(Dr)
             - 0.031 * sin(Mr + Mpr);
    *lon_deg -= 0.013972 * d / 365.25; // of-date -> J2000 (engine precesses)
    *lat_deg = 5.128 * sin(Fr) + 0.281 * sin(Mpr + Fr) + 0.278 * sin(Mpr - Fr)
             - 0.173 * sin(Fr - 2 * Dr) - 0.055 * sin(Mpr - Fr - 2 * Dr)
             - 0.046 * sin(Mpr + Fr - 2 * Dr) + 0.033 * sin(Fr + 2 * Dr)
             + 0.017 * sin(2 * Mpr + Fr);
}

void astro_moon_radec(double jd, double *ra_deg, double *dec_deg) {
    double lon, lat;
    moon_ecliptic(jd, &lon, &lat);
    double eps = 23.43928 * DEG2RAD_;
    double lr = lon * DEG2RAD_, br = lat * DEG2RAD_;
    double sl = sin(lr), cl = cos(lr), sb = sin(br), cb = cos(br);
    *ra_deg = wrap360(atan2(sl * cb * cos(eps) - sb * sin(eps), cl * cb) * RAD2DEG_);
    *dec_deg = asin(sb * cos(eps) + cb * sin(eps) * sl) * RAD2DEG_;
}

void astro_moon_phase(double jd, double *illum_frac, bool *waxing) {
    double mlon, mlat, sra, sdec;
    moon_ecliptic(jd, &mlon, &mlat);
    astro_sun_radec(jd, &sra, &sdec);
    // sun ecliptic longitude (lat ~ 0): recompute directly
    double n = jd - 2451545.0;
    double L = wrap360(280.460 + 0.9856474 * n);
    double g = wrap360(357.528 + 0.9856003 * n) * DEG2RAD_;
    double slon = L + 1.915 * sin(g) + 0.020 * sin(2.0 * g);
    double psi = (mlon - slon) * DEG2RAD_;
    *illum_frac = (1.0 - cos(psi)) * 0.5;
    if (waxing) *waxing = sin(psi) > 0;
}

void astro_altaz_to_hadec(double alt_deg, double az_deg, double lat_deg,
                          double *ha_deg, double *dec_deg) {
    double alt = alt_deg * DEG2RAD_, az = az_deg * DEG2RAD_, lat = lat_deg * DEG2RAD_;
    double sd = sin(alt) * sin(lat) + cos(alt) * cos(lat) * cos(az);
    if (sd > 1) sd = 1;
    if (sd < -1) sd = -1;
    *dec_deg = asin(sd) * RAD2DEG_;
    double ha = atan2(-sin(az) * cos(alt),
                      sin(alt) * cos(lat) - cos(alt) * sin(lat) * cos(az));
    *ha_deg = ha * RAD2DEG_;
}

void astro_hadec_to_altaz(double ha_deg, double dec_deg, double lat_deg,
                          double *alt_deg, double *az_deg) {
    double ha = ha_deg * DEG2RAD_, dec = dec_deg * DEG2RAD_, lat = lat_deg * DEG2RAD_;
    double sa = sin(dec) * sin(lat) + cos(dec) * cos(lat) * cos(ha);
    if (sa > 1) sa = 1;
    if (sa < -1) sa = -1;
    *alt_deg = asin(sa) * RAD2DEG_;
    double az = atan2(sin(ha), cos(ha) * sin(lat) - tan(dec) * cos(lat)) * RAD2DEG_;
    *az_deg = wrap360(az + 180.0);
}

double astro_moon_dist_km(double jd) {
    double d = jd - 2451545.0;
    double Mp = (134.963 + 13.064993 * d) * DEG2RAD_;
    double D = (297.850 + 12.190749 * d) * DEG2RAD_;
    return 385000.56 - 20905.355 * cos(Mp) - 3699.111 * cos(2 * D - Mp)
         - 2955.968 * cos(2 * D);
}

double astro_moon_limb_angle(double jd) {
    double mra, mdec, sra, sdec;
    astro_moon_radec(jd, &mra, &mdec);
    astro_sun_radec(jd, &sra, &sdec);
    double dra = (sra - mra) * DEG2RAD_;
    double sd = sdec * DEG2RAD_, md = mdec * DEG2RAD_;
    double chi = atan2(cos(sd) * sin(dra),
                       sin(sd) * cos(md) - cos(sd) * sin(md) * cos(dra));
    return chi * RAD2DEG_;
}

// Standish (JPL) Keplerian mean elements, J2000 values + per-century rates.
// a e I L varpi Omega — valid 1800-2050, arcmin-class accuracy.
static const double PLANET_EL[8][12] = {
    { 0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593,
      0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081 },
    { 0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255,
      0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418 },
    { 1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0,
      0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0 },
    { 1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891,
      0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343 },
    { 5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909,
      -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106 },
    { 9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448,
      -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794 },
    { 19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503,
      -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589 },
    { 30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574,
      0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664 },
};

// heliocentric ecliptic J2000 position; idx into PLANET_EL (2 = Earth-Moon bary)
static void helio_ecl(double T, int idx, double out[3]) {
    const double *el = PLANET_EL[idx];
    double a = el[0] + el[6] * T;
    double e = el[1] + el[7] * T;
    double I = (el[2] + el[8] * T) * DEG2RAD_;
    double L = el[3] + el[9] * T;
    double vp = el[4] + el[10] * T;
    double Om = (el[5] + el[11] * T) * DEG2RAD_;
    double w = (vp - (el[5] + el[11] * T)) * DEG2RAD_; // arg of perihelion
    double M = wrap360(L - vp) * DEG2RAD_;
    double E = M;
    for (int k = 0; k < 8; k++)
        E = E - (E - e * sin(E) - M) / (1.0 - e * cos(E));
    double xp = a * (cos(E) - e);
    double yp = a * sqrt(1.0 - e * e) * sin(E);
    double cw = cos(w), sw = sin(w), cO = cos(Om), sO = sin(Om), ci = cos(I), si = sin(I);
    out[0] = (cw * cO - sw * sO * ci) * xp + (-sw * cO - cw * sO * ci) * yp;
    out[1] = (cw * sO + sw * cO * ci) * xp + (-sw * sO + cw * cO * ci) * yp;
    out[2] = (sw * si) * xp + (cw * si) * yp;
}

void astro_planet_geo(double jd, int p, double *ra_deg, double *dec_deg,
                      double *r_au, double *delta_au, double *illum) {
    double T = (jd - 2451545.0) / 36525.0;
    int idx = p < 2 ? p : p + 1; // skip Earth's slot
    double pl[3], ea[3];
    helio_ecl(T, idx, pl);
    helio_ecl(T, 2, ea);
    double g[3] = { pl[0] - ea[0], pl[1] - ea[1], pl[2] - ea[2] };
    double delta = sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    double r = sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
    double eps = 23.43928 * DEG2RAD_;
    double xe = g[0];
    double ye = g[1] * cos(eps) - g[2] * sin(eps);
    double ze = g[1] * sin(eps) + g[2] * cos(eps);
    if (ra_deg) *ra_deg = wrap360(atan2(ye, xe) * RAD2DEG_);
    if (dec_deg) *dec_deg = asin(ze / delta) * RAD2DEG_;
    if (r_au) *r_au = r;
    if (delta_au) *delta_au = delta;
    if (illum) {
        double re = sqrt(ea[0] * ea[0] + ea[1] * ea[1] + ea[2] * ea[2]);
        double cospa = (r * r + delta * delta - re * re) / (2.0 * r * delta);
        if (cospa > 1) cospa = 1;
        if (cospa < -1) cospa = -1;
        *illum = (1.0 + cospa) * 0.5;
    }
}

void astro_jd_to_civil(double jd, int *y, int *mo, int *d,
                       int *h, int *mi, int *s) {
    // Meeus 7 (Gregorian only for our era).
    double jd05 = jd + 0.5;
    double Z = floor(jd05);
    double F = jd05 - Z;
    double alpha = floor((Z - 1867216.25) / 36524.25);
    double A = Z + 1 + alpha - floor(alpha / 4.0);
    double B = A + 1524;
    double C = floor((B - 122.1) / 365.25);
    double D = floor(365.25 * C);
    double E = floor((B - D) / 30.6001);
    double day = B - D - floor(30.6001 * E) + F;
    *d = (int)floor(day);
    *mo = (E < 14) ? (int)E - 1 : (int)E - 13;
    *y = (*mo > 2) ? (int)C - 4716 : (int)C - 4715;
    double frac = day - floor(day);
    int secs = (int)floor(frac * 86400.0 + 0.5);
    if (secs >= 86400) secs = 86399;
    *h = secs / 3600;
    *mi = (secs % 3600) / 60;
    *s = secs % 60;
}

double astro_jd_from_civil(int y, int mo, int d, int h, int mi, double s) {
    // Meeus 7, Gregorian.
    int yy = y, mm = mo;
    if (mm <= 2) { yy -= 1; mm += 12; }
    int A = yy / 100;
    int B = 2 - A + A / 4;
    double jd = floor(365.25 * (yy + 4716)) + floor(30.6001 * (mm + 1))
              + d + B - 1524.5;
    return jd + (h + mi / 60.0 + s / 3600.0) / 24.0;
}

static int day_of_week(double jd) {  // 0 = Sunday
    return ((int)floor(jd + 1.5)) % 7;
}

double astro_eastern_offset_hours(double jd) {
    // US DST: second Sunday of March 02:00 local -> first Sunday of November.
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(jd, &y, &mo, &d, &h, &mi, &s);
    // Find the transition JDs for this year (in UTC: 07:00 for spring, 06:00 fall).
    double mar1 = astro_jd_from_civil(y, 3, 1, 0, 0, 0);
    int mar1_dow = day_of_week(mar1);
    int second_sun_mar = 1 + ((7 - mar1_dow) % 7) + 7;
    double dst_start = astro_jd_from_civil(y, 3, second_sun_mar, 7, 0, 0);
    double nov1 = astro_jd_from_civil(y, 11, 1, 0, 0, 0);
    int nov1_dow = day_of_week(nov1);
    int first_sun_nov = 1 + ((7 - nov1_dow) % 7);
    double dst_end = astro_jd_from_civil(y, 11, first_sun_nov, 6, 0, 0);
    return (jd >= dst_start && jd < dst_end) ? -4.0 : -5.0;
}

// IAU 1976 precession matrix, J2000 -> mean equator/equinox of date (Meeus 21).
static void precess_matrix(double jd, double P[3][3]) {
    static double memo_day = -1e18;
    static double memo[3][3];
    double day = floor(jd);
    if (day == memo_day) {
        memcpy(P, memo, sizeof memo);
        return;
    }
    double T = (jd - 2451545.0) / 36525.0;
    double as = DEG2RAD_ / 3600.0; // arcsec -> rad
    double zeta = (2306.2181 * T + 0.30188 * T * T + 0.017998 * T * T * T) * as;
    double zz   = (2306.2181 * T + 1.09468 * T * T + 0.018203 * T * T * T) * as;
    double theta = (2004.3109 * T - 0.42665 * T * T - 0.041833 * T * T * T) * as;
    double cz = cos(zeta), sz = sin(zeta);
    double cZ = cos(zz), sZ = sin(zz);
    double ct = cos(theta), st = sin(theta);
    P[0][0] =  cZ * ct * cz - sZ * sz;
    P[0][1] = -cZ * ct * sz - sZ * cz;
    P[0][2] = -cZ * st;
    P[1][0] =  sZ * ct * cz + cZ * sz;
    P[1][1] = -sZ * ct * sz + cZ * cz;
    P[1][2] = -sZ * st;
    P[2][0] =  st * cz;
    P[2][1] = -st * sz;
    P[2][2] =  ct;
    memo_day = day;
    memcpy(memo, P, sizeof memo);
}

// out = P^T * v  (mean-of-date -> J2000)
static void unprecess(const double P[3][3], double v[3]) {
    double r[3];
    for (int i = 0; i < 3; i++)
        r[i] = P[0][i] * v[0] + P[1][i] * v[1] + P[2][i] * v[2];
    v[0] = r[0]; v[1] = r[1]; v[2] = r[2];
}

double astro_local_offset_hours(double jd, double lon_deg, const char **label) {
    if (lon_deg > -90.0 && lon_deg < -60.0) {
        double off = astro_eastern_offset_hours(jd);
        if (label) *label = off == -4.0 ? "EDT" : "EST";
        return off;
    }
    double off = floor(lon_deg / 15.0 + 0.5);
    if (label) *label = "LT";
    return off;
}

void astro_sky_frame(double jd, double lon_deg_east, double lat_deg,
                     double n[3], double e[3], double z[3]) {
    double lst = astro_lst_deg(jd, lon_deg_east) * DEG2RAD_;
    double lat = lat_deg * DEG2RAD_;
    double cl = cos(lat), sl = sin(lat);
    z[0] = cl * cos(lst); z[1] = cl * sin(lst); z[2] = sl;
    // north horizon = normalize(pole - (pole.z)*z)
    n[0] = -sl * z[0]; n[1] = -sl * z[1]; n[2] = 1.0 - sl * z[2];
    double nl = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    n[0] /= nl; n[1] /= nl; n[2] /= nl;
    // east = n x z (gives az measured north -> east; sky seen from inside)
    e[0] = n[1] * z[2] - n[2] * z[1];
    e[1] = n[2] * z[0] - n[0] * z[2];
    e[2] = n[0] * z[1] - n[1] * z[0];
    // The frame above lives on the equator/equinox of date (LST is of-date).
    // Rotate it back to J2000 so catalog vectors transform with plain dots.
    double P[3][3];
    precess_matrix(jd, P);
    unprecess(P, n); unprecess(P, e); unprecess(P, z);
}

void astro_altaz_from_j2000(double jd, double lon_deg_east, double lat_deg,
                            double ra_deg, double dec_deg,
                            double *alt_deg, double *az_deg) {
    double n[3], e[3], z[3];
    astro_sky_frame(jd, lon_deg_east, lat_deg, n, e, z);
    float v[3];
    astro_radec_to_vec(ra_deg, dec_deg, v);
    double N = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
    double E = v[0] * e[0] + v[1] * e[1] + v[2] * e[2];
    double U = v[0] * z[0] + v[1] * z[1] + v[2] * z[2];
    if (U > 1.0) U = 1.0;
    if (U < -1.0) U = -1.0;
    *alt_deg = asin(U) * RAD2DEG_;
    double az = atan2(E, N) * RAD2DEG_;
    *az_deg = wrap360(az);
}

void astro_horiz_vec(double az_deg, double alt_deg, double out[3]) {
    double az = az_deg * DEG2RAD_, alt = alt_deg * DEG2RAD_;
    out[0] = cos(alt) * cos(az);
    out[1] = cos(alt) * sin(az);
    out[2] = sin(alt);
}

void astro_horiz_to_j2000(double jd, double lon_deg_east, double lat_deg,
                          double az_deg, double alt_deg, float out[3]) {
    double n[3], e[3], z[3], h[3];
    astro_sky_frame(jd, lon_deg_east, lat_deg, n, e, z);
    astro_horiz_vec(az_deg, alt_deg, h);
    for (int i = 0; i < 3; i++)
        out[i] = (float)(h[0] * n[i] + h[1] * e[i] + h[2] * z[i]);
}

void astro_radec_to_vec(double ra_deg, double dec_deg, float v[3]) {
    double ra = ra_deg * DEG2RAD_, dec = dec_deg * DEG2RAD_;
    v[0] = (float)(cos(dec) * cos(ra));
    v[1] = (float)(cos(dec) * sin(ra));
    v[2] = (float)(sin(dec));
}
