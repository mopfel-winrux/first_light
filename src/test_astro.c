// Headless checks for the astronomy math. Run: zig build test-astro
// Reference values from standard sources (Meeus worked examples) plus
// positions cross-checked against astropy (see tools/verify_astro.py).
#include "astro.h"
#include "skymodel.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

static int fails = 0;
static void check(const char *what, double got, double want, double tol) {
    double err = fabs(got - want);
    printf("%-38s got %12.6f  want %12.6f  err %.2e %s\n",
           what, got, want, err, err <= tol ? "ok" : "FAIL");
    if (err > tol) fails++;
}

int main(void) {
    // JD of J2000.0 epoch
    check("JD 2000-01-01 12:00 UTC",
          astro_jd_from_civil(2000, 1, 1, 12, 0, 0), 2451545.0, 1e-9);

    // Meeus example 12.b: GMST at 1987-04-10 19:21:00 UT = 8h34m57.0896s
    double jd_m = astro_jd_from_civil(1987, 4, 10, 19, 21, 0);
    check("GMST 1987-04-10 19:21 UT (deg)",
          astro_gmst_deg(jd_m), 128.7378734, 0.001);

    // Round trip civil <-> JD
    int y, mo, d, h, mi, s;
    astro_jd_to_civil(2460975.25, &y, &mo, &d, &h, &mi, &s);
    printf("civil roundtrip: %04d-%02d-%02d %02d:%02d:%02d\n", y, mo, d, h, mi, s);
    check("civil->jd roundtrip",
          astro_jd_from_civil(y, mo, d, h, mi, s), 2460975.25, 1e-5);

    // Sun RA/Dec near an equinox: 2026-03-20 ~ RA 0, Dec 0
    double sra, sdec;
    astro_sun_radec(astro_jd_from_civil(2026, 3, 20, 15, 0, 0), &sra, &sdec);
    printf("sun @ 2026 equinox: RA %.3f Dec %.3f\n", sra, sdec);
    if (fabs(sdec) > 0.5) { printf("FAIL sun dec\n"); fails++; }

    // Alt/Az with precession, checked against astropy (pressure=0, same J2000
    // inputs): VEGA alt 79.4372 az 63.5494; SIRIUS alt -67.9717 az 320.9882.
    // Residual vs astropy is nutation+aberration, ~0.01 deg — under our 1' target.
    double jd = astro_jd_from_civil(2026, 7, 25, 3, 0, 0);
    double alt, az;
    astro_altaz_from_j2000(jd, -80.537, 34.696, 279.23473, 38.78369, &alt, &az);
    printf("VEGA   2026-07-25 03:00Z  alt %.4f az %.4f\n", alt, az);
    check("Vega alt vs astropy", alt, 79.4372, 0.02);
    check("Vega az vs astropy", az, 63.5494, 0.10); // az error inflated near zenith
    astro_altaz_from_j2000(jd, -80.537, 34.696, 101.28716, -16.71612, &alt, &az);
    printf("SIRIUS 2026-07-25 03:00Z  alt %.4f az %.4f\n", alt, az);
    check("Sirius alt vs astropy", alt, -67.9717, 0.02);
    check("Sirius az vs astropy", az, 320.9882, 0.05);

    // EQ axis math: alt/az <-> HA/dec roundtrip
    double ha, dec2, alt2, az2;
    astro_altaz_to_hadec(40.0, 100.0, 34.696, &ha, &dec2);
    astro_hadec_to_altaz(ha, dec2, 34.696, &alt2, &az2);
    check("altaz->hadec->altaz alt", alt2, 40.0, 1e-9);
    check("altaz->hadec->altaz az", az2, 100.0, 1e-9);

    // Moon: July 2026 full moon falls on the 29th; phase should be ~1 there
    // and small a fortnight later.
    double frac;
    bool waxing;
    astro_moon_phase(astro_jd_from_civil(2026, 7, 29, 12, 0, 0), &frac, &waxing);
    printf("moon 2026-07-29: %.2f %s\n", frac, waxing ? "waxing" : "waning");
    if (frac < 0.92) { printf("FAIL full moon\n"); fails++; }
    astro_moon_phase(astro_jd_from_civil(2026, 8, 12, 12, 0, 0), &frac, &waxing);
    printf("moon 2026-08-12: %.2f %s\n", frac, waxing ? "waxing" : "waning");
    if (frac > 0.12) { printf("FAIL new moon\n"); fails++; }

    // Solar system vs astropy (2026-07-25 03:00 UTC, geocentric):
    double pra, pdec;
    astro_planet_geo(jd, 3, &pra, &pdec, NULL, NULL, NULL);
    check("Jupiter RA vs astropy", pra, 127.532, 0.06);
    check("Jupiter dec vs astropy", pdec, 19.452, 0.03);
    astro_planet_geo(jd, 1, &pra, &pdec, NULL, NULL, NULL);
    check("Venus RA vs astropy", pra, 167.735, 0.02);
    check("Venus dec vs astropy", pdec, 5.836, 0.02);
    astro_moon_radec(jd, &pra, &pdec);
    check("Moon RA vs astropy", pra, 250.236, 0.1);
    check("Moon dec vs astropy", pdec, -27.323, 0.06);

    // Refraction: ~28.7 arcmin at 0 deg true altitude (Saemundsson)
    check("refraction at horizon (arcmin)",
          (astro_apparent_alt(0.0) - 0.0) * 60.0, 28.75, 1.5);

    // ---- Moonlight showpiece floor (SPEC 14 A3 family; synthesis P1 #1) ----
    // A gibbous moon must degrade M42 at 150mm to a lower view tier, never
    // cull it (vis_pot = vis + 0.6*0.85 must clear the 0.25 eyepiece cull);
    // a faint low-SB galaxy gets no relief and stays gone. Bortle 4 home sky.
    {
        SkyState dark = { .sun_alt_deg = -30, .bortle = 4, .seeing_arcsec = 2.5f,
                          .transparency = 1.0f, .moon_alt_deg = -10, .moon_illum = 0 };
        SkyState gibb = dark;
        gibb.moon_alt_deg = 45;
        gibb.moon_illum = 0.85f;
        Loadout l = { &OPTICS_SCOPES[3], &OPTICS_EYEPIECES[1], FILT_NONE };
        Optics o = optics_derive(&l, false);
        Dso m42 = { .id = "M42", .type = "EN", .mag = 4.0f, .maj = 65, .min = 60 };
        Dso ngc = { .id = "NGC1055", .type = "GAL", .mag = 10.6f, .maj = 7.6f, .min = 2.6f };
        float vd = sky_dso_visibility(&dark, &l, &o, &m42);
        float vg = sky_dso_visibility(&gibb, &l, &o, &m42);
        float fg = sky_dso_visibility(&gibb, &l, &o, &ngc);
        printf("moonlight floor: M42 dark %.2f gibbous %.2f | NGC1055 gibbous %.2f\n",
               vd, vg, fg);
        if (!(vg + 0.51f > 0.25f)) { printf("FAIL M42 culled under gibbous moon\n"); fails++; }
        if (!(vg < vd - 0.3f)) { printf("FAIL moonlight costs M42 nothing\n"); fails++; }
        if (!(fg + 0.51f <= 0.25f)) { printf("FAIL faint galaxy survives gibbous moon\n"); fails++; }
    }

    printf(fails ? "\n%d FAILURES\n" : "\nall astro checks passed\n", fails);
    return fails ? 1 : 0;
}
