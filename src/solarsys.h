#ifndef SOLARSYS_H
#define SOLARSYS_H

#include "catalog.h"
#include <stdbool.h>

// The solar system, computed once per frame and cached by JD. Index 0 is the
// Moon, 1..7 are Mercury..Neptune.

#define SOLAR_NBODIES 8

typedef struct {
    const char *name;
    double ra, dec;         // J2000-consistent (engine precesses like catalog)
    float v[3];             // unit vector
    float mag;
    float angsize_arcsec;   // apparent diameter
    float illum;            // phase fraction
    float limb_pa_deg;      // bright-limb position angle (Moon/inner planets)
    bool is_moon;
} SolarBody;

// Recomputes if jd moved; returns pointer to the cached array.
const SolarBody *solarsys_get(double jd);

// Loggable pseudo-catalog entries mirroring the bodies (stable pointers;
// type "SOL", sizes in arcmin). Refreshed with the same jd cache.
const Dso *solarsys_dsos(double jd);

// Galilean moon offsets in Jupiter equatorial radii (Meeus low-accuracy):
// xy[i][0] east-west (+west), xy[i][1] north-south. Io, Europa, Ganymede,
// Callisto.
void solarsys_galilean(double jd, float xy[4][2]);

// Saturn ring opening angle (deg; ~0 = edge-on).
float solarsys_saturn_ring_tilt(double jd);

// ---- lunar surface features (SPEC: the moonlit-night game) ----
typedef enum { LF_MARE, LF_CRATER, LF_MTN, LF_RILLE, LF_RAY } LunarFeatType;

typedef struct {
    char name[24];
    LunarFeatType type;
    float lat, lon;      // selenographic degrees (+lon = lunar east/Crisium)
    float size_km;
    float min_ap_mm;
} LunarFeature;

bool solarsys_load_features(const char *datadir);
const LunarFeature *solarsys_features(int *count);
const Dso *solarsys_feature_dsos(void);   // stable logging records, type LUN

// Selenographic longitude of the subsolar point: features within 90 deg are
// lit; ~90 deg away is the terminator (dramatic shadow relief).
double solarsys_moon_subsolar_lon(double jd);

#endif
