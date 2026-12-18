# First Light — Holistic Design Review (December 2026)

How this was produced: a fresh build + headless playtest of the current main (menu, calendar,
session at sunset, dawn summary, journal, programs, eyepiece views of M42/M45/Moon/Saturn),
a quantitative content/economy audit of the code and data, a fresh-eyes design critique, and
market research on comparable games. No opinion off the table, per the brief.

---

## 1. Verdict

The core loop is as solid as you think it is, and the accuracy contract is the moat — nothing
shipping does "the real sky, learnable, with a game around it." But the game currently has a
**hole in the middle** (the thing you do hundreds of times — the dwell — is a timer), an
**economy that doesn't deliver its own fantasy** (aperture barely gates the sky), **no second
act** (hours 15–40 are numbers going up), and **no warmth** (no people, no why, no sound).
None of these breaks the premise; all four are fixable with systems/text/audio work that fits
a solo C+raylib dev.

And one framing conclusion: **this is not a roguelike — and that's fine.** There are no runs,
builds, or permadeath; weather is dice, not a dungeon. What it actually is: a *persistent
knowledge-collection game with calendar scarcity* (kin to Outer Wilds "knowledge is the save
file", fishing-log games, museum games). The one honest roguelike hiding inside it is the
**Messier Marathon as a score-attack mode** — see §6. Market it as a sim ("the real night
sky, one night at a time"); keep "roguelike nights" as flavor, not the genre tag.

---

## 2. What's genuinely strong — protect these

- The accuracy contract: surface-brightness contrast, exit pupil, averted vision, the
  polar-align "the pole is NOT Polaris" reticle, field flips, drift. All load-bearing.
- Calendar planning loop: forward-only time, almanac, badges, arrival picker, moonrise
  countdown. Seasonal gating of Messier 110 (~a real year) is the best pacing device in the game.
- Best-view-yet PB economy and the ledger-derived programs/achievements (zero new save state).
- The journal detail pane ("not up tonight — best in ~186 days") is excellent info design.
- The ceremony copy ("Messier catalogued these to avoid them. You went looking.") — this is
  the voice the whole game should have.
- Knowledge-gated chart is already implemented (chart.c:284) — SPEC's open question is resolved.

---

## 3. The four structural holes (ranked)

### 3.1 The dwell is a timer — build the observing minigame (NOT deferrable)
The core verb funnels into "wait ~20s while a text line ticks `observing M42… x1.4`".
The playtest confirms it: the side panel is the gameplay. The detail quiz is a trivia check
answerable without looking at the screen, with a 7-string global decoy pool players will
memorize in an evening.

**Fix — detail spotting in the eyepiece, tied to dwell:** details emerge *over* dwell time
(real: dark adaption, teasing detail out over minutes). The dust lane flickers at the edge of
perception, firms up under averted vision, you click it, it becomes the log entry. This
converts the timer into active looking and replaces the quiz with a perception check — the
spec's own preferred candidate. Second limb: **sketching** — produces an artifact, makes the
journal a notebook instead of a CSV, and player sketches of M51 next to the real view are the
marketing channel.

### 3.2 Aperture doesn't gate the sky — the progression fantasy isn't delivered
Audit numbers (re-running the game's own visibility model over dso.csv, Bortle 4 home):

| Gear | DSOs loggable (of 220) | Messier |
|---|---|---|
| Naked eye | **161** | 71/110 |
| 7×50 binos (150 RP) | **208** | 104/110 |
| 150mm (2,800 RP) | 216 | 108 |
| Club 24" | 218 | 110 |

The first 150 RP opens 95% of the catalog; the 24,850 RP scope ladder above it adds ~10
objects. The club scopes have **no exclusive content** (lunar features cap at 120mm aperture
gating; the 24" adds 2 DSOs at home). Meanwhile income floods early (161 first-time logs
available on night one) and collapses late (250mm = 9,000 RP at ~50–150 RP/night ≈ 60–90
nights of grind for +1 object).

**Fix bundle:** gate *logging* (or full RP) on detail tier, not bare detection — a
naked-eye "glimpse" of M33 shouldn't pay like a telescopic observation; rebalance per-type
thresholds / `dso_vis_offset`; give club scopes exclusive content (resolved globular cores,
rilles/craterlets past 120mm — raise the lunar aperture cap, small planetaries for the 16");
add scope prerequisites or soft-gate the shop ladder; and re-tune prices against an actual
RP/night curve. Make purchases open *new target classes and playstyles* (filters → nebulae,
EQ → doubles, club → resolution), not just fainter smudges.

### 3.3 No second act, no endgame
Hours 15–40: GoTo removes finding, tracking removes keeping-centered, what remains is the
long tail of faint fuzzies. Moonlit fortnights go dead after ~2 lunar months (50 lunar
features + 21 doubles exhaust; then every bright week is re-log chaff — and the special
picker keeps featuring ×2.5 on a base-10 re-log ÷6 ≈ 4 RP). After Messier 110 + full shop
the game ends by evaporation: nothing left to buy, no system left to engage.

**Fixes:** renewable moonlit content (libration features, GRS transits / Galilean mutual
events, lunar sketching); comets as multi-week named *storylines*; an incident deck for
texture (dew creeping in, battery dying, headlights wrecking dark adaption — deterministic
per-night hash, 1-in-3 nights, no fail states, just anecdotes); chained collections after
Messier (Caldwell, Herschel 400 — content is a CSV away); and Marathon Mode as the endgame (§6).

### 3.4 No people, no why, no place
The club is a bitmask. Nobody sees your logs. Research on every comparable cozy sim points
the same way: a light human layer is the #1 retention device, and Strange Horticulture proves
a text-only version works.

**Cheapest spine per emotional dollar — the inherited logbook:** you start with a mentor's
60mm and their half-finished Messier list, some entries pre-inked with notes ("M13 — June
'89, averted vision only. Someday, a bigger mirror."). Finishing their list IS the Messier
110 ceremony, retroactively charged. ~50 strings of text.
**Populate the club:** 3–5 named members — corkboard notes, a face on the booking bump, a kid
you show Saturn at outreach night, a loaner Barlow. The social fiction already exists in the
mechanics; it has nobody in it.

---

## 4. Presentation floor (what reviews actually punish)

- **Audio: 4 procedural sounds total; the M110 ceremony is silent.** Night sound is a gift
  this game is leaving unopened: seasonal crickets vs winter silence, dark-site wind,
  focuser clicks, pencil-on-paper on log, differentiated stingers (FIRST vs BEST VIEW vs
  routine), a drone for the ceremony. Diegetic audio can even carry information (wind ↔
  seeing). Review mining says "boring > buggy" is what kills niche sims — audio/polish moves
  scores.
- **The Moon looks like a diagram.** Flat cream disk + gray circles — yet the terminator is
  supposedly the mechanic. Needs relief shading at the terminator (long shadows, bright crater
  rims — procedural is fine), or the moonlit-night pillar reads as placeholder.
- **Showpieces undersell.** M42 at 48× in a 150mm renders as a barely-there smear; in a real
  6" it's dramatic. Honest ≠ invisible — recalibrate the bright end (the wow objects) while
  keeping the faint end brutal.
- **The journal is a spreadsheet, not a museum.** Collection psychology needs *visible empty
  slots*: journal pages with empty sketch frames, curator-style flavor per object (real
  astronomy facts as the "donation" payoff), the lunar map pattern everywhere.
- **Screens are half-empty** (calendar bottom half, dawn summary ~90% black). The dawn
  summary should be the PowerWash "ding": best catch, sketch thumbnail, plan %, tomorrow hook
  ("Jupiter at opposition in 3 nights; M101 still unlogged and well-placed") — sell the next
  night before the player quits.
- **Twilight HUD contrast**: white/yellow HUD text is unreadable against the daylight-blue sky.
- **First session wow is left to luck.** If the first night has no moon/planets, night one is
  dots + a trace + a timer — refund territory. First Steps should route to a guaranteed wow
  (terminator or a planet) with a designed beat; first light with each new scope deserves a
  small ceremony (the achievement exists; the moment doesn't).

## 5. QoL / friction list (cheap, high perceived quality)

- **No pause in the game** (SPEC §2 promises it; only sandbox has it). Quiz doesn't pause
  drift — the target can slip away mid-quiz on a manual mount.
- Polar alignment gate **every night** for EQ owners (even with polar scope) — offer
  "keep last alignment" / quick-align.
- No purchase confirmation (one click spends 9,000 RP); End-night has no confirm while
  skip-ahead does.
- Journal/shop/settings unreachable mid-session; trace minigame unreachable on clouded
  nights (exactly when you'd study).
- GoTo search is DSO-only — can't slew to planets, Moon, doubles, comets (the targets
  beginners ask for).
- Raw CSV row (incl. the RECOVERY note) renders verbatim in "Recent observations".
- Daylight HUD shows nonsense (lim mag −60.2, sky −124.6).
- No stats screen (all derivable from the ledger), no fullscreen toggle, no text scaling,
  no colorblind mode, no rebinds.
- Dawn summary unrecoverable once dismissed; no session history.
- Missing SPEC-promised items: observing chair, dew heater, #21 orange filter, 15×70 mount;
  `drift_multiplier`/`seeing_strength`/`rp_multiplier` config keys; settings.cfg's generated
  header claims an F5 reload that only exists in the sandbox.

## 6. Bugs found (fix before anything else ships)

1. **Ledger overflow time bomb**: journal dedup caps at 512 ids (journal.h:32) but every
   streak-bonus night burns a unique `streak-N<jd>` id (game.c:2051). Static content ≈ 415
   ids → after ~95 streak nights, dedup breaks and `progs_poll` re-awards certificates every
   poll — runaway RP + CSV spam. A one-year save is on course to hit it.
2. **zig 0.17 broke the build** (`b.sysroot` removed) — fixed in the working tree
   (build.zig), needs commit. CI's snap/zig version should be pinned or tracked.
3. Known wart (earlier session): eyepiece culls whole DSOs at vis ≤ 0 (eyepiece.c:~501), so
   bright open clusters (M7) vanish under moonlight instead of resolving to member stars.
4. Test-hook gap: STARGAZER_AUTOSESSION can't get past SCR_ALIGN with an EQ save.

## 7. Market picture

- The niche is empty and warming: **Astronook** (Jan 2026, tiny but 97% positive) proves the
  cozy-astronomy audience; **Stargazer Simulator** (two astronomy researchers, coming 2027)
  is the direct authentic-telescope competitor but sim-first with no game loop. First Light's
  differentiator is the *game*; shipping before/around 2027 matters.
- Positioning: sell as a sim ("the real night sky, one night at a time") — Steam's sim
  audience hunts for this; "roguelike" attracts Balatro/StS players who bounce.
- Playbook: free demo (one fixed new-moon week with a shower, binos + 60mm cap, journal
  visible with locked pages) + Next Fest; $19.99 with launch discount; EA only with a
  monthly cadence promise.
- A cleaned-up "Just Observe" planetarium mode (the sandbox, dressed up) widens the audience
  nearly for free and is a demo hook.
- Review killers for this genre, in order: "no content after X hours", lack of polish/audio,
  confusing UI. §3.3 and §4 are the direct answers.

## 8. Marathon Mode — the honest roguelike (recommended flagship feature)

The real-world Messier Marathon as a one-night score-attack run: a March new-moon night, 110
objects, dusk-order route planning (M77 sets early, M30 rises at dawn), real sequencing
pressure, one attempt, leaderboard-able. It's a genuine roguelike run, it's real astronomy
culture, the marathon flag already exists in events.c, and it reuses ~100% of existing
systems. It answers replayability, the endgame, and the trailer in one feature.

## 9. Suggested order of work

**Tier A — the game (do first):**
A1 dwell minigame (detail emergence + click-to-log) · A2 sketching + journal-as-notebook ·
A3 visibility/economy rebalance (incl. club exclusives, price curve) · A4 ledger overflow fix ·
A5 pause + quiz drift fix.

**Tier B — the soul:**
B1 inherited logbook · B2 club NPCs (text only) · B3 audio pass (ambience by season/site,
stingers, ceremony music) · B4 first-night guaranteed wow + per-scope first-light moments ·
B5 Moon terminator relief render · B6 incident deck.

**Tier C — the long tail:**
C1 Marathon Mode · C2 renewable moonlit content + comet storylines · C3 Caldwell/Herschel
chains · C4 dawn-summary glow-up + tomorrow hook · C5 QoL list (§5) · C6 convert streak to
lifetime "nights under the stars" (daily-streak decay is mobile-game logic that fights the
game's own "some nights you just lose" fiction) · C7 "Just Observe" mode · C8 demo build.

One deliberate tension to settle: pressure belongs at the **calendar** layer (scarce good
nights), calm at the **eyepiece** layer (never rush the looking). Current design mostly gets
this right; the streak mechanic is the one violation.
