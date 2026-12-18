// The inherited logbook (SPEC 14 B1) and the club roster (B2).
//
// R. Alvarez taught the player the sky and left them the 60mm with the
// logbook still in the case: twenty Messier objects inked across fifteen
// years, the list half finished. These entries never change and are never
// saved — the ledger knows what the PLAYER has logged; this file only
// remembers what Alvarez did.
#include "mentor.h"
#include <string.h>

const MentorEntry MENTOR_LOG[] = {
    { "M3",   "Apr '89", "between jobs. the sky doesn't care. that helps." },
    { "M5",   "May '92", "granular edge at 120x. the 60 has no business doing that." },
    { "M8",   "Jul '85", "the lagoon from the gravel pullout. mosquitoes won." },
    { "M11",  "Aug '87", "a crowd of stars with one in charge." },
    { "M13",  "Jun '89", "averted vision only. someday, a bigger mirror." },
    { "M17",  "Aug '91", "the swan, floating. drew it badly. kept the drawing." },
    { "M20",  "Jul '92", "trifid by name only tonight. haze." },
    { "M22",  "Aug '86", "better than M13 and nobody will say it." },
    { "M27",  "Aug '90", "the dumbbell, brighter than the books allow." },
    { "M31",  "Oct '86", "bigger than the field. bigger than most things." },
    { "M35",  "Dec '90", "boots, two pairs of socks. worth each sock." },
    { "M42",  "Jan '91", "the kids saw the wings tonight. worth the cold." },
    { "M44",  "Feb '85", "the beehive through frost on the dew cap." },
    { "M45",  "Nov '84", "no telescope needed. never was." },
    { "M51",  "Apr '93", "two cores for certain. the bridge, maybe. honest maybe." },
    { "M57",  "Jul '88", "a smoke ring at 76x. Elena laughed out loud." },
    { "M65",  "Apr '94", "one of a pair. M66 next moon-dark night." },
    { "M81",  "Mar '87", "off Dubhe on the third try. keep the charts dry." },
    { "M92",  "Jun '94", "everyone forgets it for M13. don't." },
    { "M104", "May '88", "edge-on. the dust lane is a rumor in this glass." },
};
const int MENTOR_N = (int)(sizeof MENTOR_LOG / sizeof *MENTOR_LOG);

const MentorEntry *mentor_note(const char *id) {
    for (int i = 0; i < MENTOR_N; i++)
        if (!strcmp(MENTOR_LOG[i].id, id)) return &MENTOR_LOG[i];
    return NULL;
}

// The club (B2). Five regulars; everything they say is composed where the
// mechanics already are — corkboard, booking bump, dark-site toast, club
// scope checkout. Texture, not dialogue trees.
const ClubMember CLUB_ROSTER[CLUB_N] = {
    { "R. Chen",    "club president; keeps the booking sheet and the dome key" },
    { "D. Okafor",  "outreach lead; shows school groups Saturn on the 24\"" },
    { "M. Veltri",  "dark-site regular; drives the van, brings the coffee" },
    { "P. Suzuki",  "double-star obsessive; splits whatever the seeing allows" },
    { "E. Walsh",   "lunar sketcher; draws the terminator every first quarter" },
};
