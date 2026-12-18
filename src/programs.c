#include "programs.h"
#include "astro.h"
#include "util.h"
#include "events.h"
#include "solarsys.h"
#include "optics.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

const ProgramDef PROGS_DEFS[PROGS_N] = {
    { "PROG_M25",     "Messier 25",           250,  25 },
    { "PROG_M50",     "Messier 50",           500,  50 },
    { "PROG_M110",    "Messier 110",         2000, 110 },
    { "PROG_LUNAR30", "Lunar 30",             750,  30 },
    { "PROG_DBL15",   "Double Star 15",       500,  15 },
    { "PROG_SOLSYS",  "Solar System Grand Slam", 500, 8 },
    { "PROG_CON44",   "Constellation 44",     750,  44 },
    { "PROG_CON89",   "Constellation 89",    1500,  89 },
    // SPEC 14 C3: the collection chains beyond Messier, open from night one.
    { "PROG_CALD20",   "Caldwell 20",          400,  20 },
    { "PROG_CALD35",   "Caldwell 35",         1200,  35 },
    { "PROG_HERSCH40", "Herschel sampler",    1000,  40 },
    { "PROG_HERSCH150", "Herschel 150",       2500, 150 },
    { "PROG_HERSCH400", "Herschel 400",       5000, 396 },
};

// The Caldwell catalogue references NGC/IC objects; these are the members
// present in dso.csv, with their real Caldwell numbers (northern-visible
// subset — everything south of dec ~-35 culminates below ~20 deg at 34.7N
// (only dec < -55 truly never rises) and is excluded as unusable; C69 at
// -37 scrapes 18 deg and is kept because the object was already in the
// catalog). Ordered by Caldwell number.
const CaldwellTag PROGS_CALDWELL[PROGS_NCALDTAGS] = {
    {  4, "NGC7023" },  // Iris Nebula
    {  6, "NGC6543" },  // Cat's Eye
    {  7, "NGC2403" },
    { 10, "NGC663"  },
    { 11, "NGC7635" },  // Bubble
    { 12, "NGC6946" },  // Fireworks
    { 13, "NGC457"  },  // ET Cluster
    { 14, "NGC869"  },  // Double Cluster (either half counts)
    { 14, "NGC884"  },
    { 15, "NGC6826" },  // Blinking Planetary
    { 16, "NGC7243" },
    { 19, "IC5146"  },  // Cocoon
    { 20, "NGC7000" },  // North America
    { 22, "NGC7662" },  // Blue Snowball
    { 23, "NGC891"  },
    { 25, "NGC2419" },  // Intergalactic Wanderer
    { 27, "NGC6888" },  // Crescent
    { 28, "NGC752"  },
    { 30, "NGC7331" },
    { 31, "IC405"   },  // Flaming Star
    { 32, "NGC4631" },  // Whale
    { 33, "NGC6992" },  // Veil (east)
    { 34, "NGC6960" },  // Veil (west)
    { 38, "NGC4565" },  // Needle
    { 39, "NGC2392" },  // Eskimo
    { 46, "NGC2261" },  // Hubble's Variable
    { 47, "NGC6934" },
    { 50, "NGC2244" },  // Rosette Cluster
    { 53, "NGC3115" },  // Spindle
    { 55, "NGC7009" },  // Saturn Nebula
    { 58, "NGC2360" },  // Caroline's Cluster
    { 59, "NGC3242" },  // Ghost of Jupiter
    { 63, "NGC7293" },  // Helix
    { 64, "NGC2362" },  // Tau CMa Cluster
    { 65, "NGC253"  },  // Sculptor Galaxy
    { 69, "NGC6302" },  // Bug Nebula
};

// Herschel sampler: 40 of the Herschel 400, every one an NGC object that
// already lives in dso.csv. No wall — a program progress bar only.
const char *const PROGS_HERSCHEL[PROGS_NHERSCHEL] = {
    "NGC129",  "NGC225",  "NGC457",  "NGC654",  "NGC663",  "NGC752",
    "NGC869",  "NGC884",  "NGC891",  "NGC1027", "NGC1342", "NGC1502",
    "NGC1528", "NGC1647", "NGC2169", "NGC2232", "NGC2244", "NGC2264",
    "NGC2281", "NGC2301", "NGC2353", "NGC2360", "NGC2362", "NGC2392",
    "NGC2403", "NGC2423", "NGC2539", "NGC3242", "NGC4565", "NGC6543",
    "NGC6633", "NGC6709", "NGC6819", "NGC6934", "NGC6940", "NGC6946",
    "NGC7243", "NGC7331", "NGC7662", "NGC7789",
};

// The Herschel 400 proper (see programs.h): every member in the game, as
// catalog ids. Generated from the published AL list joined against dso.csv.
const char *const PROGS_H400[PROGS_NH400] = {
    "NGC40", "NGC129", "NGC157", "NGC185", "M110", "NGC225",
    "NGC246", "NGC247", "NGC253", "NGC278", "NGC288", "NGC381",
    "NGC404", "NGC436", "NGC457", "NGC488", "NGC524", "NGC559",
    "NGC584", "NGC596", "M33", "NGC613", "NGC615", "NGC637",
    "NGC650", "NGC654", "NGC659", "NGC663", "NGC720", "NGC752",
    "NGC772", "NGC779", "NGC869", "NGC884", "NGC891", "NGC908",
    "NGC936", "NGC1022", "NGC1023", "NGC1027", "NGC1052", "NGC1055",
    "NGC1084", "NGC1245", "NGC1342", "NGC1407", "NGC1444", "NGC1501",
    "NGC1502", "NGC1513", "NGC1528", "NGC1535", "NGC1545", "NGC1647",
    "NGC1664", "NGC1788", "NGC1817", "NGC1857", "NGC1907", "NGC1931",
    "NGC1961", "NGC1964", "NGC1980", "NGC1999", "NGC2022", "NGC2129",
    "NGC2158", "NGC2169", "NGC2185", "NGC2186", "NGC2194", "NGC2204",
    "NGC2215", "NGC2232", "NGC2244", "NGC2251", "NGC2264", "NGC2266",
    "NGC2281", "NGC2286", "NGC2301", "NGC2304", "NGC2311", "NGC2324",
    "NGC2335", "NGC2343", "NGC2353", "NGC2354", "NGC2355", "NGC2360",
    "NGC2362", "NGC2371", "NGC2392", "NGC2395", "NGC2403", "NGC2419",
    "NGC2420", "NGC2421", "M47", "NGC2423", "NGC2438", "NGC2440",
    "NGC2479", "NGC2482", "NGC2489", "NGC2506", "NGC2509", "NGC2527",
    "NGC2539", "M48", "NGC2567", "NGC2571", "NGC2613", "NGC2627",
    "NGC2655", "NGC2681", "NGC2683", "NGC2742", "NGC2768", "NGC2775",
    "NGC2782", "NGC2787", "NGC2811", "NGC2841", "NGC2859", "NGC2903",
    "NGC2950", "NGC2964", "NGC2974", "NGC2976", "NGC2985", "M82",
    "NGC3077", "NGC3079", "NGC3115", "NGC3147", "NGC3166", "NGC3169",
    "NGC3184", "NGC3190", "NGC3193", "NGC3198", "NGC3226", "NGC3227",
    "NGC3242", "NGC3245", "NGC3277", "NGC3294", "NGC3310", "NGC3344",
    "NGC3377", "M105", "NGC3384", "NGC3395", "NGC3412", "NGC3414",
    "NGC3432", "NGC3486", "NGC3489", "NGC3504", "NGC3521", "M108",
    "NGC3593", "NGC3607", "NGC3608", "NGC3610", "NGC3613", "NGC3619",
    "NGC3621", "NGC3626", "NGC3628", "NGC3631", "NGC3640", "NGC3655",
    "NGC3665", "NGC3675", "NGC3686", "NGC3726", "NGC3729", "NGC3810",
    "NGC3813", "NGC3877", "NGC3893", "NGC3898", "NGC3900", "NGC3912",
    "NGC3938", "NGC3941", "NGC3945", "NGC3949", "NGC3953", "NGC3962",
    "NGC3982", "M109", "NGC3998", "NGC4026", "NGC4027", "NGC4030",
    "NGC4036", "NGC4038", "NGC4041", "NGC4051", "NGC4085", "NGC4088",
    "NGC4102", "NGC4111", "NGC4143", "NGC4147", "NGC4150", "NGC4151",
    "NGC4179", "NGC4203", "NGC4214", "NGC4216", "NGC4245", "NGC4251",
    "M106", "NGC4261", "NGC4273", "NGC4274", "NGC4278", "NGC4281",
    "NGC4293", "M61", "NGC4314", "NGC4346", "NGC4350", "NGC4361",
    "NGC4365", "NGC4371", "NGC4394", "NGC4414", "NGC4419", "NGC4429",
    "NGC4435", "NGC4438", "NGC4442", "NGC4448", "NGC4449", "NGC4450",
    "NGC4459", "NGC4473", "NGC4477", "NGC4478", "NGC4485", "NGC4490",
    "NGC4494", "NGC4526", "NGC4527", "NGC4535", "NGC4536", "NGC4546",
    "M91", "NGC4550", "NGC4559", "NGC4565", "NGC4570", "M104",
    "NGC4596", "NGC4618", "NGC4631", "NGC4636", "NGC4643", "NGC4654",
    "NGC4656", "NGC4660", "NGC4665", "NGC4666", "NGC4689", "NGC4697",
    "NGC4698", "NGC4699", "NGC4725", "NGC4753", "NGC4754", "NGC4762",
    "NGC4781", "NGC4800", "NGC4845", "NGC4856", "NGC4866", "NGC4900",
    "NGC4958", "NGC4995", "NGC5005", "NGC5033", "NGC5054", "NGC5195",
    "NGC5248", "NGC5273", "NGC5322", "NGC5363", "NGC5364", "NGC5466",
    "NGC5473", "NGC5474", "NGC5557", "NGC5566", "NGC5576", "NGC5631",
    "NGC5634", "NGC5676", "NGC5689", "NGC5694", "NGC5746", "NGC5846",
    "M102", "NGC5897", "NGC5907", "NGC5982", "NGC6118", "NGC6144",
    "M107", "NGC6207", "NGC6217", "NGC6229", "NGC6235", "NGC6284",
    "NGC6287", "NGC6293", "NGC6304", "NGC6316", "NGC6342", "NGC6355",
    "NGC6356", "NGC6369", "NGC6401", "NGC6426", "NGC6440", "NGC6445",
    "NGC6451", "M20", "NGC6517", "NGC6520", "NGC6522", "NGC6528",
    "NGC6540", "NGC6543", "NGC6544", "NGC6553", "NGC6568", "NGC6569",
    "NGC6583", "NGC6624", "NGC6629", "NGC6633", "NGC6638", "NGC6642",
    "NGC6645", "NGC6664", "NGC6712", "NGC6755", "NGC6756", "NGC6781",
    "NGC6802", "NGC6818", "NGC6823", "NGC6826", "NGC6830", "NGC6834",
    "NGC6866", "NGC6882", "NGC6885", "NGC6905", "NGC6910", "NGC6934",
    "NGC6939", "NGC6940", "NGC6946", "NGC7000", "NGC7006", "NGC7008",
    "NGC7009", "NGC7044", "NGC7062", "NGC7086", "NGC7128", "NGC7142",
    "NGC7160", "NGC7209", "NGC7217", "NGC7243", "NGC7296", "NGC7331",
    "NGC7380", "NGC7448", "NGC7479", "NGC7510", "NGC7606", "NGC7662",
    "NGC7686", "NGC7723", "NGC7727", "NGC7789", "NGC7790", "NGC7814",
};

// Every one of these is checkable from ledger rows alone
// (date_utc,id,rp,scope,...) plus the catalogs and the ephemeris.
const AchDef PROGS_ACH[PROGS_NACH] = {
    { "ACH_GRANDTOUR", "Grand Tour",       "all seven planets in one night" },
    { "ACH_SPLITTER",  "Hairsplitter",     "log a double under 2.5 arcsec" },
    { "ACH_COMET",     "Tail Chaser",      "log a comet" },
    { "ACH_BUSYSKY",   "Busy Sky",         "ISS pass + meteor shower, one night" },
    { "ACH_TERMLINE",  "Terminator Line",  "five terminator features in a night" },
    { "ACH_5SCOPES",   "Aperture Fever",   "log with five different instruments" },
    { "ACH_DARKMOON",  "Dark of the Moon", "ten objects on a new-moon night" },
    { "ACH_UNAIDED",   "The Unaided Eye",  "a five-log night, no optics at all" },
    { "ACH_DAWN",      "Dawn Patrol",      "still logging at 4 AM" },
    { "ACH_OLDFRIEND", "Old Friend",       "one object on ten different nights" },
};

void progs_reset(Programs *p) { memset(p, 0, sizeof *p); }


static double wrap180(double a) {
    a = fmod(a + 180.0, 360.0);
    if (a < 0) a += 360.0;
    return a - 180.0;
}

// Which observing night a ledger timestamp belongs to. Sessions run from
// sunset (>= night+0.17, the game's "local noon") to dawn (< night+1.1),
// so shifting back a bit and flooring recovers the night key exactly.
#define night_of fl_night_of // one convention, lives in util.h

// Scan the ledger and derive the achievement qualifications q[] plus the
// distinct-night count. Award rows (certificates, achievements, traces,
// showers, ISS) are recognized by id and kept out of the per-night stats.
static void scan_ledger(Programs *p, const Journal *j, const Catalog *cat,
                        const Dso *sold, double lon_deg, bool q[PROGS_NACH],
                        int *nights_out) {
    int nlun = 0;
    const LunarFeature *lf = solarsys_features(&nlun);
    const Dso *lund = solarsys_feature_dsos();

    // per-night accumulators (rows are chronological: one pass suffices)
    long cur_night = LONG_MIN;
    unsigned planets = 0;
    int nlogs = 0, neye = 0, nother = 0, nterm = 0;
    bool iss = false, shower = false;
    static char nids[128][16]; // distinct ids this night
    int nnids = 0;
    // lifetime accumulators
    static char seen_scope[16][64];
    int nscope = 0;
    static char oid[560][16]; // per-object distinct-night counting
    static long olast[560];
    static int ocnt[560];
    int noid = 0;
    int nights = 0;

    #define FINISH_NIGHT() do { \
        if (nlogs > 0) { \
            nights++; \
            if (planets == 0x7Fu) q[0] = true; \
            if (nterm >= 5) q[4] = true; \
            double il; bool wax; \
            astro_moon_phase(cur_night + 0.35, &il, &wax); \
            if (nlogs >= 10 && il < 0.15) q[6] = true; \
            if (neye >= 5 && nother == 0) q[7] = true; \
        } \
        if (iss && shower) q[3] = true; \
        planets = 0; nlogs = neye = nother = nterm = 0; \
        iss = shower = false; nnids = 0; \
    } while (0)

    FILE *f = fopen(j->path, "r");
    if (!f) { *nights_out = 0; return; }
    char line[256];
    if (!fgets(line, sizeof line, f)) { fclose(f); *nights_out = 0; return; }
    while (fgets(line, sizeof line, f)) {
        int y, mo, d, hh, mi;
        char id[16], scope[64];
        long rp;
        if (sscanf(line, "%d-%d-%dT%d:%d,%15[^,],%ld,%63[^,\n]",
                   &y, &mo, &d, &hh, &mi, id, &rp, scope) != 8)
            continue;
        double jr = astro_jd_from_civil(y, mo, d, hh, mi, 0);
        long night = night_of(jr);
        if (night != cur_night) {
            if (cur_night != LONG_MIN) FINISH_NIGHT();
            cur_night = night;
        }
        // ---- award rows (never count as observations) ----
        if (!strncmp(id, "PROG_", 5)) {
            for (int k = 0; k < PROGS_N; k++)
                if (!strcmp(id, PROGS_DEFS[k].id))
                    snprintf(p->done_date[k], sizeof p->done_date[k],
                             "%04d-%02d-%02d", y, mo, d);
            continue;
        }
        if (!strncmp(id, "ACH_", 4)) continue;
        if (!strcmp(id, "ISS")) { iss = true; continue; }
        bool skip = false;
        if (events_is_shower_name(id)) { shower = true; skip = true; }
        for (int k = 0; k < cat->ncons && !skip; k++)
            if (!strcmp(id, cat->cons[k].con)) skip = true; // trace award
        if (skip) continue;

        // ---- a real observation ----
        if (!strncmp(id, "Comet ", 6)) q[2] = true;
        for (int k = 0; k < cat->ndbls; k++)
            if (!strcmp(id, cat->dbl_dsos[k].id)) {
                if (cat->dbls[k].sep_arcsec <= 2.5f) q[1] = true;
                break;
            }
        { // dawn patrol: 04:00-05:59 local
            double off = astro_local_offset_hours(jr, lon_deg, NULL);
            int ly, lmo, ld, lh, lmi, ls;
            astro_jd_to_civil(jr + off / 24.0, &ly, &lmo, &ld, &lh, &lmi, &ls);
            if (lh >= 4 && lh < 6) q[8] = true;
        }
        bool is_eye = false, known_scope = false;
        for (int k = 0; k < OPTICS_NSCOPES; k++)
            if (!strcmp(scope, OPTICS_SCOPES[k].name)) {
                known_scope = true;
                is_eye = k == SCOPE_IDX_NAKED_EYE;
                break;
            }
        if (known_scope) {
            bool have = false;
            for (int k = 0; k < nscope; k++)
                if (!strcmp(seen_scope[k], scope)) have = true;
            if (!have && nscope < 16)
                snprintf(seen_scope[nscope++], 64, "%s", scope);
        }
        bool dup = false; // re-log of tonight's earlier target
        for (int k = 0; k < nnids && !dup; k++)
            if (!strcmp(nids[k], id)) dup = true;
        if (dup) continue;
        if (nnids < 128) snprintf(nids[nnids++], 16, "%s", id);
        nlogs++;
        if (is_eye) neye++; else nother++;
        for (int k = 1; k < SOLAR_NBODIES; k++)
            if (!strcmp(id, sold[k].id)) { planets |= 1u << (k - 1); break; }
        for (int k = 0; k < nlun; k++)
            if (!strcmp(id, lund[k].id)) {
                double ss = solarsys_moon_subsolar_lon(jr);
                if (fabs(wrap180(lf[k].lon - (ss + 90))) < 15 ||
                    fabs(wrap180(lf[k].lon - (ss - 90))) < 15)
                    nterm++;
                break;
            }
        { // Old Friend: same object across distinct nights
            int slot = -1;
            for (int k = 0; k < noid; k++)
                if (!strcmp(oid[k], id)) { slot = k; break; }
            if (slot < 0 && noid < 560) {
                slot = noid++;
                snprintf(oid[slot], 16, "%s", id);
                olast[slot] = night;
                ocnt[slot] = 0;
            }
            if (slot >= 0 && (ocnt[slot] == 0 || olast[slot] != night)) {
                ocnt[slot]++;
                olast[slot] = night;
                if (ocnt[slot] >= 10) q[9] = true;
            }
        }
    }
    if (cur_night != LONG_MIN) FINISH_NIGHT();
    fclose(f);
    #undef FINISH_NIGHT
    if (nscope >= 5) q[5] = true;
    *nights_out = nights;
}

int progs_poll(Programs *p, Journal *j, const Catalog *cat, const Save *sv,
               double jd, double lon_deg, char *out, int out_cap) {
    long sig = (long)j->nlogged * 1000003L + j->rp;
    if (p->primed && sig == p->sig) return 0;

    // ---- program progress, from the replayed journal state ----
    int nm = 0;
    for (int i = 0; i < cat->nmessier; i++)
        if (journal_ever_logged(j, cat->dsos[i].id)) nm++;
    int nlun = 0, lun_have = 0;
    const Dso *lund = solarsys_feature_dsos();
    solarsys_features(&nlun);
    for (int i = 0; i < nlun; i++)
        if (journal_ever_logged(j, lund[i].id)) lun_have++;
    int dbl_have = 0;
    for (int i = 0; i < cat->ndbls; i++)
        if (journal_ever_logged(j, cat->dbl_dsos[i].id)) dbl_have++;
    const Dso *sold = solarsys_dsos(jd);
    int sol_have = 0;
    for (int i = 0; i < SOLAR_NBODIES; i++)
        if (journal_ever_logged(j, sold[i].id)) sol_have++;
    int con_have = 0;
    for (int i = 0; i < cat->ncons; i++)
        if (save_is_learned(sv, cat->cons[i].con)) con_have++;
    int cald_have = 0;
    for (int i = 0; i < PROGS_NCALDTAGS; i++) {
        if (i > 0 && PROGS_CALDWELL[i].num == PROGS_CALDWELL[i - 1].num)
            continue; // multi-member number already counted (C14)
        for (int k = i; k < PROGS_NCALDTAGS &&
                        PROGS_CALDWELL[k].num == PROGS_CALDWELL[i].num; k++)
            if (journal_ever_logged(j, PROGS_CALDWELL[k].id)) {
                cald_have++;
                break;
            }
    }
    int her_have = 0;
    for (int i = 0; i < PROGS_NHERSCHEL; i++)
        if (journal_ever_logged(j, PROGS_HERSCHEL[i])) her_have++;
    int h400_have = 0;
    for (int i = 0; i < PROGS_NH400; i++)
        if (journal_ever_logged(j, PROGS_H400[i])) h400_have++;
    p->count[0] = p->count[1] = p->count[2] = nm;
    p->count[3] = lun_have;
    p->count[4] = dbl_have;
    p->count[5] = sol_have;
    p->count[6] = p->count[7] = con_have;
    p->count[8] = p->count[9] = cald_have;
    p->count[10] = her_have;
    p->count[11] = p->count[12] = h400_have;

    // ---- achievement qualification, from the ledger itself ----
    bool q[PROGS_NACH] = { false };
    scan_ledger(p, j, cat, sold, lon_deg, q, &p->nights);

    // ---- award anything newly complete (journal_award dedupes by id) ----
    int flags = 0;
    bool quiet = !p->primed; // load-time upgrade of old ledgers: no fanfare
    for (int i = 0; i < PROGS_N; i++) {
        p->done[i] = journal_ever_logged(j, PROGS_DEFS[i].id);
        if (p->done[i] || p->count[i] < PROGS_DEFS[i].target) continue;
        journal_award(j, jd, PROGS_DEFS[i].id, PROGS_DEFS[i].reward,
                      "certificate");
        p->done[i] = true;
        int y, mo, d, hh, mi, s;
        astro_jd_to_civil(jd, &y, &mo, &d, &hh, &mi, &s);
        snprintf(p->done_date[i], sizeof p->done_date[i],
                 "%04d-%02d-%02d", y, mo, d);
        if (!quiet) {
            flags |= 1;
            snprintf(out, (size_t)out_cap,
                     "%s complete - certificate earned  +%ld RP",
                     PROGS_DEFS[i].name, PROGS_DEFS[i].reward);
            if (!strcmp(PROGS_DEFS[i].id, "PROG_M110")) flags |= 2;
        }
    }
    for (int i = 0; i < PROGS_NACH; i++) {
        p->ach[i] = journal_ever_logged(j, PROGS_ACH[i].id);
        if (p->ach[i] || !q[i]) continue;
        journal_award(j, jd, PROGS_ACH[i].id, PROGS_ACH_RP, "achievement");
        p->ach[i] = true;
        if (!quiet) {
            flags |= 1;
            snprintf(out, (size_t)out_cap, "Achievement: %s - %s  +%d RP",
                     PROGS_ACH[i].name, PROGS_ACH[i].desc, PROGS_ACH_RP);
        }
    }

    p->sig = (long)j->nlogged * 1000003L + j->rp; // post-award
    p->primed = true;
    return flags;
}

int progs_lifetime_nights(const Programs *p) { return p->nights; }

int progs_cert_count(const char *obs_path) {
    FILE *f = fopen(obs_path, "r");
    if (!f) return 0;
    int n = 0;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char id[16];
        if (sscanf(line, "%*[^,],%15[^,]", id) != 1) continue;
        for (int k = 0; k < PROGS_N; k++)
            if (!strcmp(id, PROGS_DEFS[k].id)) { n++; break; }
    }
    fclose(f);
    return n;
}
