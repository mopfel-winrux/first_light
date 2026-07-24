#ifndef CATALOG_H
#define CATALOG_H

#include <stdbool.h>

typedef struct {
    float ra, dec, mag, bv;
    float v[3];        // unit vector, equatorial J2000
    int hr;
    char name[20];     // proper name or ""
} Star;

typedef struct {
    float v1[3], v2[3];
    char con[4];
    int con_idx;       // into Catalog.cons (-1 if unmatched)
} ConSeg;

typedef struct {
    char con[4];
    char name[24];
    float v[3];
} ConName;

typedef struct {
    char id[16], desig[20], common[32], type[6];
    float mag, ra, dec, maj, min;  // sizes arcmin
    float v[3];
} Dso;

// A double star: two components at a separation/position angle. Splitting it
// is the game (Dawes limit vs aperture and seeing).
typedef struct {
    char name[16];
    float ra, dec, mag1, mag2, sep_arcsec, pa_deg, bv1, bv2;
    float v[3];
} DoubleStar;

typedef struct {
    Star *stars;   int nstars;
    ConSeg *segs;  int nsegs;
    ConName *cons; int ncons;
    Dso *dsos;     int ndsos;
    DoubleStar *dbls; int ndbls;
    Dso *dbl_dsos;    // logging records for the doubles (type DBL)
} Catalog;

bool catalog_load(Catalog *cat, const char *datadir);
void catalog_free(Catalog *cat);

#endif
