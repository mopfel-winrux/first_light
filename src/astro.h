#ifndef ASTRO_H
#define ASTRO_H

#include <stdbool.h>

// Astronomical time and coordinate math. Angles in degrees at the API surface,
// J2000 equatorial coordinates throughout. Accuracy target: < 1 arcmin for stars,
// < 0.02 deg for the Sun — far beyond anything visible at game scale.

double astro_jd_from_unix(double unix_seconds);

// Greenwich / local mean sidereal time, degrees [0, 360).
double astro_gmst_deg(double jd);
double astro_lst_deg(double jd, double lon_deg_east);

// Saemundsson refraction: true altitude -> apparent altitude (deg).
double astro_apparent_alt(double true_alt_deg);

// Low-precision solar position (Meeus), J2000-of-date treated as J2000.
void astro_sun_radec(double jd, double *ra_deg, double *dec_deg);

// Low-precision lunar position (truncated Meeus + J2000 correction, ~3 arcmin).
void astro_moon_radec(double jd, double *ra_deg, double *dec_deg);

// Illuminated fraction [0,1] and whether the Moon is waxing.
void astro_moon_phase(double jd, double *illum_frac, bool *waxing);

// Moon distance (km) — pairs with astro_moon_radec for angular size.
double astro_moon_dist_km(double jd);

// Position angle of the Moon's bright limb, degrees E of N.
double astro_moon_limb_angle(double jd);

// Geocentric planet position from Standish mean elements (1800-2050).
// p: 0=Mercury 1=Venus 2=Mars 3=Jupiter 4=Saturn 5=Uranus 6=Neptune.
// Outputs may be NULL. illum: phase fraction; r/delta: sun/earth distance AU.
void astro_planet_geo(double jd, int p, double *ra_deg, double *dec_deg,
                      double *r_au, double *delta_au, double *illum);

// Of-date alt/az <-> hour angle/dec (for EQ mount axis math; round-trip safe).
void astro_altaz_to_hadec(double alt_deg, double az_deg, double lat_deg,
                          double *ha_deg, double *dec_deg);
void astro_hadec_to_altaz(double ha_deg, double dec_deg, double lat_deg,
                          double *alt_deg, double *az_deg);

// JD (UTC) -> civil UTC date/time.
void astro_jd_to_civil(double jd, int *y, int *mo, int *d,
                       int *h, int *mi, int *s);
double astro_jd_from_civil(int y, int mo, int d, int h, int mi, double s);

// US Eastern time offset (hours, negative west) for a given JD, with DST rule.
double astro_eastern_offset_hours(double jd);

// Display offset for any site: US-Eastern DST rules near that band, otherwise
// a plain longitude-derived zone. label gets "EDT"/"EST"/"LT".
double astro_local_offset_hours(double jd, double lon_deg, const char **label);

// Horizontal-frame basis vectors expressed in equatorial J2000 coordinates
// (precession from J2000 to date is folded in, so catalog vectors dot straight in).
// n = north horizon, e = east horizon, z = zenith. Transform a star's unit
// equatorial vector s to horizontal components: N=dot(s,n), E=dot(s,e), U=dot(s,z).
void astro_sky_frame(double jd, double lon_deg_east, double lat_deg,
                     double n[3], double e[3], double z[3]);

// Alt/az of a J2000 position at jd, precession included (no refraction).
void astro_altaz_from_j2000(double jd, double lon_deg_east, double lat_deg,
                            double ra_deg, double dec_deg,
                            double *alt_deg, double *az_deg);

// Unit vector from RA/Dec.
void astro_radec_to_vec(double ra_deg, double dec_deg, float v[3]);

// Horizontal-frame unit vector (components north, east, up) from az/alt.
void astro_horiz_vec(double az_deg, double alt_deg, double out[3]);

// az/alt at jd -> J2000 unit vector (inverse of astro_altaz_from_j2000).
void astro_horiz_to_j2000(double jd, double lon_deg_east, double lat_deg,
                          double az_deg, double alt_deg, float out[3]);

#endif
