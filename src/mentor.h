#ifndef MENTOR_H
#define MENTOR_H

// SPEC 14 B1/B2 — the human layer. Static, hand-authored content only:
// the mentor's half-finished logbook and the club roster. Nothing here
// reads or writes the save; "player logged" always comes from the ledger.

#define MENTOR_NAME "P. Steffes"

typedef struct {
    const char *id;    // catalog id ("M13")
    const char *date;  // as written in their hand ("Jun '89")
    const char *note;  // the entry, verbatim
} MentorEntry;

extern const MentorEntry MENTOR_LOG[];
extern const int MENTOR_N;

// The mentor's logbook entry for a catalog id, or NULL.
const MentorEntry *mentor_note(const char *id);

// The club roster (B2): names with one-line personalities. Lines that
// surface in toasts/corkboards are composed at the call site; pick a
// member deterministically with fl_hash2(night-or-scope, seed ^ CONST).
typedef struct {
    const char *name;
    const char *line;  // who they are, in one clause
} ClubMember;

#define CLUB_N 5
extern const ClubMember CLUB_ROSTER[CLUB_N];

#endif
