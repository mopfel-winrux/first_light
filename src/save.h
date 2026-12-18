#ifndef SAVE_H
#define SAVE_H

#include <stdbool.h>

// Accessory bits in Save.owned_acc — persisted in save files: append-only!
typedef enum {
    ACC_POLAR_SCOPE = 0,
    ACC_MEMBERSHIP,
    ACC_POCKET_ATLAS,
    ACC_FULL_ATLAS,
    ACC_TELRAD,
    ACC_FINDER_9X50,
    ACC_CHAIR,       // observing chair: +0.2 limiting mag (steadiness, real!)
    ACC_DEW_HEATER,  // owned flag only; the incident deck (14 B6) consumes it
} AccItem;
#define ACC_HAS(acc_bits, a) (((acc_bits) >> (a)) & 1u)

// The one save file (save.txt, key=value). RP earned lives in
// observations.csv (the journal is the ledger); the save records what's been
// spent and owned, plus where the calendar stands and what's been learned.
typedef struct {
    long today;             // floor(JD) of the current calendar day
    long rp_spent;
    unsigned owned_scopes;  // bitmask into OPTICS_SCOPES
    unsigned owned_eps;     // bitmask into OPTICS_EYEPIECES
    unsigned owned_filters; // bitmask into FilterId (bit 0 = none, always set)
    unsigned owned_acc;     // bitmask of AccItem
    int mount_level;        // 0 alt-az, 1 +EQ, 2 +motor, 3 +GoTo
    unsigned world_seed;    // drives weather
    char learned[512];      // comma list of learned constellation codes
    char targets[256];      // comma list of planned target ids
    char site[28];          // observer site name
    double lat, lon;        // observer location (site defaults if 0/0)
    int bortle;             // home sky (0 = use settings.cfg)
    // club scope bookings (SPEC 13.5) — old saves default to none
    long club_booked_night; // confirmed booking's night (0 = none)
    int club_voucher;       // rain-check: next booking waives the 2-night lead
    long club_book1, club_book2; // last two booking nights (30-night quota)
    int streak;             // consecutive calendar nights observed (SPEC 13.7)
    long last_night;        // floor(JD) of the last night observed (0 = never)
    // first-wow one-shots (SPEC 14.B4) — old saves default to 0 (not seen)
    int wow_moon;           // the Moon centered in the eyepiece once
    int wow_planet;         // a bright planet centered in the eyepiece once
    int taught_spotting;    // Steffes's detail-spotting note shown (SPEC 14 A1)
} Save;

void save_defaults(Save *s, double now_jd);
bool save_load(Save *s, const char *path);
void save_write(const Save *s, const char *path);

bool save_is_learned(const Save *s, const char *con);
void save_learn(Save *s, const char *con);

bool save_has_target(const Save *s, const char *id);
void save_toggle_target(Save *s, const char *id);

#endif
