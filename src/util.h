#ifndef UTIL_H
#define UTIL_H

// Tiny shared primitives. Header-only on purpose: these are one-liners that
// were drifting apart as per-file copies.

// Avalanche finisher: consecutive seeds land far apart.
static inline unsigned fl_avalanche(unsigned h) {
    h ^= h >> 16; h *= 0x7feb352du;
    h ^= h >> 15; h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

// Two-value hash (deterministic world rolls: weather, events, club nights).
static inline unsigned fl_hash2(unsigned a, unsigned b) {
    return fl_avalanche(a * 2654435761u ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2)));
}

// The observing-night a JD belongs to — ONE convention everywhere (ledger
// buckets, bonuses, sketches, detail seeding). JD is always ~2.46e6, so
// plain truncation is floor here; 0.11 puts the boundary mid-morning EST.
static inline long fl_night_of(double jd) { return (long)(jd - 0.11); }

// JD in whole seconds, folded into u32 range. NEVER cast jd*86400 to
// unsigned directly: it's ~2.1e11, the out-of-range double->u32 cast is
// UB, and clang -O2 saturates it to a CONSTANT (meteors stopped spawning).
static inline unsigned fl_jd_ticks(double jd) {
    double s = jd * 86400.0;
    return (unsigned)(s - 4294967296.0 * (double)(long long)(s / 4294967296.0));
}

// LCG stream in [0,1).
static inline float fl_frand(unsigned *st) {
    *st = *st * 1664525u + 1013904223u;
    return (*st >> 8 & 0xFFFFFF) / 16777216.0f;
}

#endif
