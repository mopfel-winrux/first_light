# First Light — Design Spec (v1)

(Formerly "Stargazer" — renamed 2026-07-24.)

A backyard-observatory game about learning the real night sky. Written in C11 with raylib.
The sky is astronomically accurate: real star catalogs, real coordinate math, real seasons.
Progression follows the real hobby — from star hopping with a manual mount to hunting faint
galaxies with a GoTo rig.

## 1. Core loop

1. **Calendar** — time moves **forward only**. The calendar shows moon phase for the month
   ahead, but weather forecasts exist only for the next 2–3 days (and they're imperfect).
   You pick a night to observe or skip ahead — but a skipped night is gone. Miss the
   new-moon window and it's a month before the next one; seasons rotate the sky.
2. **Session setup** — choose the gear to bring out. EQ mounts require polar alignment
   (mini-game) unless you own a polar scope.
3. **Observe** — switch between the **chart view** (whole sky, pannable) and the **eyepiece
   view** (circular, telescope FOV). Find targets, keep them centered against drift, and log
   observations.
4. **Progress** — logged observations earn **Research Points (RP)**. Spend RP in the shop on
   scopes, mounts, eyepieces, filters, and club membership (dark-site trips). Your journal
   and chart annotations fill in as you learn the sky.

## 2. Sky simulation (the accuracy contract)

- **Time**: real calendar, forward-only. Julian Date → Greenwich Mean Sidereal Time → Local
  Sidereal Time. Time scale is context-dependent and **fully tunable in config**:
  - Eyepiece view: **1× (real time)** by default, so manual tracking is a fair fight —
    drift rates match reality.
  - Chart view / idle: accelerated (default ~30×) with pause and fast-forward.
  - All scales live in `settings.cfg` (`time_scale_eyepiece`, `time_scale_chart`, …) so we
    can tune the feel during testing without recompiling.
- **Observer**: home site is the **Gayle H. Riggsbee Observatory** (Charlotte Amateur
  Astronomers Club, near Taxahaw, SC): latitude 34.70°N, longitude 80.54°W. Default
  **Bortle 4**, but light pollution is a live-adjustable config/debug value
  (`home_bortle` in `settings.cfg`, plus debug keys to bump it in-game) for playtesting.
  Dark-site trips temporarily relocate to a Bortle 2 site.
- **Coordinates**: equatorial (RA/Dec, J2000) → horizontal (alt/az) each frame. Simple
  atmospheric refraction near the horizon.
- **Stars**: Yale Bright Star Catalog (~9,100 stars, mag ≤ ~6.5): position, magnitude, B−V
  color (rendered tint), proper names for the bright ones.
- **Deep sky**: all 110 Messier objects + a curated ~100 bright NGC/IC list. Each has type
  (galaxy, globular, open cluster, planetary/diffuse nebula, double star), magnitude,
  **surface brightness**, and angular size.
- **Constellations**: 88 constellations with stick-figure lines and names. Labels appear on
  the chart only after you've "learned" a constellation (see §7).
- **Moon**: position and phase from truncated Meeus series. Phase drives sky brightness.
  Rendered with phase-correct terminator in the eyepiece.

### Lunar exploration (the moonlit-night game)

When the Moon is up, DSOs wash out — so the Moon becomes the target. A catalog of ~60
named lunar features (maria, craters, mountain ranges, rilles) with selenographic
coordinates, each loggable like a DSO:

- **The terminator is the mechanic**: features show dramatic shadow relief only within
  ~15° of the terminator, whose selenographic longitude moves nightly with phase. Each
  night computes "tonight's terminator features" — a rotating menu across the lunar
  month. Crater walls, central peaks, and mountain ranges are worth more logged at the
  terminator; away from it they flatten out.
- **Full moon is its own niche**: relief vanishes, but ray systems (Tycho, Copernicus,
  Kepler) peak — a couple of features are *only* loggable near full.
- Feature classes gate on aperture/magnification (maria naked-eye; large craters in the
  60mm; rilles and small craterlets need aperture + steady seeing — a natural use for
  the club's 8" Clark refractor).
- Moon filter (ND) reduces glare dazzle penalty at high magnification.
- Journal gets a lunar map that labels features as you log them — same
  knowledge-fills-in loop as the constellations. (Libration nudging edge features into
  view is v2 parking-lot material.)
- **Planets**: Mercury–Saturn (+ Uranus/Neptune as faint targets) from truncated
  VSOP87/Meeus series. In the eyepiece: phases of Venus, Jupiter's cloud bands **and the four
  Galilean moons in their real positions**, Saturn's rings with correct tilt, Mars' disk.
- **Events**: Perseids/Geminids/etc. on real dates (bonus RP for observing meteors), ISS
  passes (bright dot on a scripted track), and occasional procedurally generated comets that
  brighten and move over weeks. Rare nova events in late game.
  - **Event weather insurance**: special events must never be fully clouded out — the
    weather generator guarantees at least one usable night inside each event's window
    (a meteor shower peak ±1 night, a comet's best week, etc.). Frustration-proofing,
    not realism — real astronomers just get mad.

## 3. Visibility & brightness model (the difficulty engine)

Everything visible is computed, not scripted:

- **Sky background brightness** from: sun altitude (twilight model), moon altitude × phase,
  site light pollution (Bortle), and nightly transparency.
- **Limiting magnitude** for the current view from aperture, exit pupil, and sky background.
  Naked eye ≈ 6.0 at home (Bortle 4 default), ≈ 7.0 at the dark site; telescopes reach
  11–14+. (Scales automatically with the configurable Bortle value.)
- **Point sources** render with size/brightness from magnitude vs. the limit; stars near the
  limit shimmer at the edge of perception.
- **Extended objects use surface brightness contrast**, not total magnitude. Magnification
  spreads light: high power kills low-surface-brightness galaxies (M33 behaves realistically);
  low power concentrates them. Players learn real magnification strategy.
- **Averted vision**: objects near the limit gain ~0.7 mag when the player's gaze cursor is
  offset from them inside the eyepiece — look *next to* the galaxy to see it.
- **Filters**: UHC/OIII suppress sky background but pass nebula emission lines — nebulae gain
  contrast, galaxies and clusters don't.
- **Seeing**: nightly seeing value causes wobble/blur scaling with magnification — planets
  and doubles need steady nights; DSOs need transparent ones.

## 4. Mounts & motion (the skill curve)

| Tier | Mount | Behavior |
|------|-------|----------|
| 1 | Manual alt-az | Nudge in alt/az. Field drifts at real sidereal rate; drift direction depends on where you point. High power = fast drift. |
| 2 | Manual EQ | Nudge in RA/Dec — drift is one-axis and easy to correct, **if** polar aligned. Alignment mini-game at session start; error → residual drift. Polar scope upgrade makes alignment trivial. |
| 3 | Motor drive (EQ) | Tracks automatically; near-zero drift. Long, patient looks at faint objects become practical. |
| 4 | GoTo | Search any catalog object, mount slews to it (small pointing error until you sync on a star). Star hopping becomes optional; the challenge shifts to *seeing* (faint-object hunting). |

Eyepiece view orientation is realistic: Newtonians rotate the field 180°, refractors/SCTs
with a diagonal mirror it left-right. (Options toggle for the faint of heart.)

## 5. Optics

- Magnification = scope focal length / eyepiece focal length. True FOV = eyepiece AFOV / mag.
  Exit pupil = aperture / mag (feeds the brightness model).
- **Focus knob** per configuration: out-of-focus = blurred stars; must refocus when swapping
  eyepieces.

### Personal gear catalog (bought with RP)

- **Binoculars**: 7×50 handheld → 15×70 on a mount.
- **Telescopes**: 60mm f/12 achromat (starter) → 80mm f/7.5 ED refractor → 114mm f/8
  Newtonian → 150mm f/8 Dobsonian → 200mm f/6 Dobsonian → 250mm f/4.7 Newtonian (GoTo era).
  Specialist branch: 127mm f/12 Maksutov (planets/doubles).
- **Mounts**: manual alt-az → manual EQ → motor-drive add-on → GoTo.
- **Eyepieces**: 32/25/10/6mm Plössls (50° AFOV); premium 24/13/8mm wides (82° AFOV);
  2× Barlow.
- **Finders**: red-dot (start) → Telrad (chart overlay circles) → 9×50 RACI finder
  (adds a mini wide-field finder view — the star-hopping workhorse).
- **Filters**: Moon (neutral density), UHC, OIII, #21 orange (planetary contrast).
- **Accessories**: polar scope (trivializes alignment), observing chair (small steadiness
  bonus to limiting mag — real!), dew heater (prevents dew-out ending humid-night sessions),
  star atlas tiers (upgrades chart detail/labels).

### Club membership (the big unlock)

Membership costs RP and grants:
- **Tentative access to the club's instruments**, housed at GHRO — bookable ahead,
  subject to availability rolls and weather (that's the "tentative"):
  - **24" f/5 Newtonian** — the light bucket; faint-NGC endgame and resolved globulars.
  - **8" f/15 Alvan Clark refractor** — classic long achromat; planets, doubles, lunar.
  - **16" f/10 Cassegrain** — long focal length; planetary detail, small planetaries,
    galaxy cores.
- **Dark-site trips** (Bortle 2 nights).
Club scopes are never owned: a booked night can be clouded out or bumped (star party),
which keeps personal gear relevant.

## 6. Economy — observation logging

- A target that is in the eyepiece, identified, and watched for a few (accelerated) minutes
  can be **logged**. Logging pays RP scaled by: object faintness relative to tonight's limit
  (harder = more), object class rarity, conditions quality, and a large first-time bonus.
- Re-observing pays a little (better conditions/detail pays more), so quiet nights still
  progress.
- No money, one currency: RP. Prices tuned so each gear tier arrives after a satisfying
  stretch of the current tier's target list.

## 7. Knowledge & journal

- **Journal**: automatic log entries (object, date, gear, conditions) + catalog completion
  trackers (Messier 42/110, NGC list, lunar features, planets, events).
- **Learning the sky**: constellations start unlabeled on the chart. Unlearned
  constellations show a "?" marker; clicking it opens the **trace mini-game**: the
  figure appears as dotted segments over the real star field (with distractor stars),
  and you draw it by clicking from star to star along the figure. Completing the trace
  learns the constellation — its name appears on the chart permanently — and pays a
  small one-time RP award. The chart is a knowledge map that fills in over a year of
  play.

## 8. Weather

Nightly rolls with seasonal bias: cloud cover (may end a session early), transparency,
seeing. Forecast covers only the next 2–3 days, with realistic inaccuracy — beyond that
you plan by moon phase alone. Some nights you just lose — that's astronomy.

Within a night, conditions move: cloud fronts can cross middling nights for an hour or
three, and **seeing swings intra-night** — ground-heat boil in the early evening decays
over the first hours, the air often settles noticeably after local midnight (the
planetary observer's reward — pairs with the 01:00/04:00 arrival options), and a slow
wander rides on top. Smooth and deterministic per night (`weather_seeing_at`).

## 9. UI screens

Main menu → Calendar (plan) → Session (chart ⇄ eyepiece, HUD with time controls, gear
switcher, log button) → Journal/catalogs → Shop → Options. Single save file (JSON).
Wireframes for all screens live in `docs/wireframes` (published as an artifact during
design; see repo docs).

## 9a. Config & tuning (`settings.cfg`)

Plain-text key=value file read at startup (and reloadable in-game with a debug key):
`home_bortle`, `darksite_bortle`, `time_scale_eyepiece`, `time_scale_chart`,
`drift_multiplier`, `seeing_strength`, `rp_multiplier`, plus debug flags (show all labels,
free GoTo, etc.). Everything we expect to balance-test goes here, not in code.

## 10. Technical plan

- **Language/deps**: game code is C11, raylib 5.x only. Targets **Linux, Windows, macOS**.
- **Build system**: **zig** (`build.zig`). Zig's bundled clang + libc headers make
  cross-compilation first-class — primary dev flow is building the Windows .exe from any
  machine:
  - `zig build` — native build for the host.
  - `zig build -Dtarget=x86_64-windows-gnu` — Windows .exe from Linux/mac (primary test
    target). No MinGW/MSVC needed; zig ships the Windows headers/libs.
  - `zig build -Dtarget=x86_64-linux-gnu` / `aarch64-macos` — other targets (macOS
    cross-builds need the Apple SDK; native mac builds just work).
  - **raylib is vendored as source** and compiled by zig into the game — no library to
    install on any platform; zig is the only dependency.
  - `zig build run` for build-and-run during development.
- **Modules**:
  - `astro.c/h` — time, sidereal, coordinate transforms, refraction, Moon/planet ephemeris
  - `catalog.c/h` — load stars, DSOs, constellation lines from `data/`
  - `skymodel.c/h` — sky background, limiting magnitude, contrast/visibility model
  - `mount.c/h` — mount state machines (alt-az, EQ, tracking, GoTo, alignment error)
  - `optics.c/h` — gear definitions, magnification/FOV/exit-pupil math
  - `render_chart.c` / `render_eyepiece.c` — the two views
  - `weather.c/h`, `events.c/h` — nightly conditions, meteors/ISS/comets
  - `game.c/h` — session flow, RP, progression, journal
  - `ui.c/h`, `save.c/h`, `main.c`
- **Data** (in `data/`, plain text, loaded at startup):
  - `bsc5.csv` — Yale Bright Star Catalog subset (fetched once by `tools/fetch_data.sh` from
    a public mirror; a small embedded fallback of ~300 brightest stars ships in-repo)
  - `dso.csv` — Messier + curated NGC (shipped in-repo)
  - `constellations.csv` — stick figures (shipped in-repo, from public Stellarium data)
- **Rendering**: procedural — stars as glow sprites sized by magnitude. No art assets for v1.

### DSO rendering — not just smudges

Each DSO type gets its own procedural renderer, with **detail tiers** driven by aperture,
magnification, exit pupil, sky background, and seeing. `dso.csv` carries per-object shape
parameters (seed, inclination, concentration class, special features):

- **Open clusters**: rendered as actual member stars (deterministic per-object star field
  from richness/size; real bright members where cataloged). Resolve fully in modest scopes.
- **Globulars**: tiered by aperture vs. concentration class — smooth glow → granular
  "mottled" texture → outer halo resolves into stars → resolved across the core (24" club
  Newt territory).
- **Planetary nebulae**: true shapes (M57 ring, M27 dumbbell, M97 owl holes), central star
  appears past an aperture threshold, strong OIII/UHC response.
- **Diffuse nebulae**: per-object procedural shape masks matching real morphology (M42 bat
  wings + Trapezium, M17 swan bar, M8 lane); structure layers unlock as contrast improves.
- **Galaxies**: inclined ellipse, core + disk brightness profile; tiers: core only → full
  halo extent → dust lane (M31, M104, M64 have the feature flag) → spiral mottling (large
  aperture + dark site only).
- **Double stars**: split governed by Dawes limit vs. separation and seeing; rendered with
  real color contrast (Albireo gold/blue). Unsplittable pairs show as elongated.

## 11. Milestones

- **M1 — Planetarium core**: astro math, catalogs, chart view with real sky for real dates,
  time controls. *(Checkpoint: tonight's sky matches Stellarium.)*
- **M2 — The eyepiece**: eyepiece view, optics + brightness/contrast model, manual alt-az
  with drift, focus/seeing, logging + RP.
- **M3 — The game**: calendar/weather, shop/progression, EQ + alignment mini-game, tracking,
  GoTo, journal/knowledge system, save/load.
- **M4 — The sky comes alive**: Moon + planets in the eyepiece, events (meteors/ISS/comets),
  dark-site trips, filters, polish, balance pass.

## 12. Home site reference

Gayle H. Riggsbee Observatory — Charlotte Amateur Astronomers Club, near Taxahaw,
Lancaster County, SC. Game coordinates: **34.696°N, 80.537°W**, elevation ~170 m,
timezone America/New_York. Default sky `home_bortle = 4` (adjustable, see §9a).

## 13. Gamification update (agreed 2026-07-31)

Nine improvements, all agreed. Tunables go in `settings.cfg` with the defaults noted;
all nightly randomness is deterministic via `fl_hash2(night, world_seed ^ CONST)`.
Old saves must load cleanly (new save keys default; derive from the observations CSV
ledger wherever possible instead of adding save state).

### 13.1 Tonight's Special (daily observing)
Each night one featured target pays `special_mult` (default **2.5×**) RP. Picked
deterministically from objects genuinely well-placed that night (above ~25° during
dark hours), themed by conditions: moon up → lunar feature/double/planet; new-moon
window → galaxy/faint fuzzy; poor transparency → double/planet. Shown on the calendar
night panel ("Tonight's special: M27 ×2.5") and highlighted in the session plan panel.

### 13.2 Arrival-time picker
"Observe tonight" offers arrival choices: **sunset / 22:00 / 01:00 / 04:00** (local).
Session still ends at sun −5°. Late arrivals are how you get pre-dawn planets, shower
radiants after midnight, and a preview of next season's sky.

### 13.3 Chart-time pressure
Chart time never runs slower than `time_scale_chart_min` (default **8×**); eyepiece
stays at `time_scale_eyepiece` (1×). Make the clock legible: a "DARK REMAINING h:mm"
readout (sun below −18°), and a "moon rises in h:mm" countdown when the moon will rise
before dawn. The night is a budget you can see draining.

### 13.4 Best-view-yet economy (replaces flat ÷4 re-logs)
Track a per-object personal best **view score** (aperture, sky darkness, seeing,
quiz result — derived by replaying the observations CSV at load, no new save state).
Re-log that beats your PB pays `best_view_frac` (default **0.5×**) of the first-time
RP with a "BEST VIEW YET" stinger; non-PB re-logs pay base/6 (min 1). Good nights and
new scopes make the whole logged catalog valuable again.

### 13.5 Scarcity for club perks
- Dark-site trip costs `darksite_cost_rp` (default **75 RP**) per night (fuel money).
- Club scope nights must be **booked ≥2 nights ahead** (before the forecast is
  trustworthy — that's the gamble) and are limited to **2 per 30 nights**. Booking is
  stored in the save. If the booked night ends ≥0.6 cloud, you get a **rain-check
  voucher**: the next booking is immediate-eligible (lead-time waived).
- Availability roll (70%) happens at booking time, not on the night.

### 13.6 Events on the calendar
Badges on the 28-day grid: meteor-shower peak (±1 day), comet apparition (while
brighter than mag ~9), predicted ISS pass. Plus a "THIS MONTH" almanac strip on the
calendar: next shower peak, active comet status, next new moon. Converts the events
system from ambient into plannable.

### 13.7 Dawn summary + streaks
Ending a night opens a summary card before returning to the calendar: objects logged,
RP earned, best catch, dark-hours used vs available, constellations traced, streak
status. Streak = consecutive calendar nights observed with ≥1 log; each night adds
`streak_bonus_pct` (default **2%**, cap **20%**) to RP earned. Skipping nights resets
it (clouded-out nights where you showed up and logged nothing keep the streak).

### 13.8 Observing programs (the second act)
Journal gains a **Programs** tab modeled on Astronomical League observing programs,
all derived from the log ledger: Messier 25/50/**110** (250/500/2000 RP), Lunar 30
(750), Double stars 15 (500), Solar system all 8 (500), Constellations 44/89
(750/1500). Completions award a **certificate** displayed on a menu-screen shelf.
**Messier 110 is the game's ceremony**: a full-screen completion moment (the "first
light" payoff). Stretch: March new-moon night flagged as **Messier Marathon** on the
calendar, 2× on Messier logs that night.

### 13.9 Achievements + texture
~10 derived achievements (50 RP toast each): Grand Tour (all 7 planets in one night),
first split under 1.5", comet logged, ISS + meteor same night, full lunar-phase set of
terminator logs, first light with each scope, etc. All derivable from the CSV ledger.
(Also fixed: stale shop copy claiming membership "arrives with the next update".)

## 14. Full-game update (agreed 2026-12-18)

Source: `docs/DESIGN_REVIEW-2026-12.md` (playtest + economy audit + design critique +
market research). All tiers approved for implementation. Identity ruling: First Light is a
**knowledge-collection sim with calendar scarcity**, marketed as a sim; "roguelike" survives
only as Marathon Mode (14.C1). Standing rules unchanged: deterministic nightly randomness via
`fl_hash2(night, world_seed ^ CONST)`, old saves load cleanly (new keys default; derive from
the CSV ledger wherever possible), accuracy contract is non-negotiable.

### Tier A — the game

- **A1 Observing minigame (replaces the detail quiz).** Details emerge *in the eyepiece over
  dwell time* (staggered deterministically; averted vision helps near threshold, matching
  dark-adaption reality). Player clicks a detail they can actually see to note it; each real
  detail noted raises the log's quality multiplier, a click on empty sky adds a bogus note and
  a penalty. Same multiplier range as the old quiz (0.6–2.0) so the economy and the CSV
  `quality` column are unchanged. Logging stays legal once the dwell fills; spotting is the
  optional skill layer. The multiple-choice quiz is removed.
- **A2 Sketching + journal-as-notebook.** Optional sketch overlay during dwell (freehand
  strokes inside the eyepiece circle, mouse-drawn, stored as stroke files next to the save;
  PNG export). Sketch on a log = ×1.15 quality (caps with A1 at 2.0). Journal detail pane
  shows the sketch; journal walls show empty frames for unlogged objects (museum style).
- **A3 Visibility & economy rebalance.** Detection ≠ a full log: RP scales with view quality
  tier (glimpsed / seen / held steady), so naked-eye "detections" of 161/220 DSOs stop paying
  telescope rates. Target loggable-at-full-value curve (Bortle 4 home): naked eye ≈ 40,
  binos ≈ 90, 60mm ≈ 130, 150mm ≈ 180, 250mm ≈ 205, club 24″ = everything + exclusives.
  Club exclusives: lunar catalog extended past the 120 mm cap (rilles/craterlets to 300 mm:
  Plato craterlets, Clavius chain, Rima Hadley, Vallis Alpes rille...), resolved-globular-core
  detail bonus at 300 mm+, small planetaries for the 16″. Shop: prices retuned so each tier
  lands after ~15–25 good nights of that stage's income (verified by a probe that replays the
  model over dso.csv); missing SPEC items added (observing chair +0.2 lim mag, dew heater
  flag, #21 orange filter as a real filter entry); `drift_multiplier`, `seeing_strength`,
  `rp_multiplier` config keys wired; settings.cfg header no longer promises F5 in the game.
  Pacing package (ruled 2026-12-18, year-sim verified): tier thresholds 0.9/1.6,
  `rp_multiplier` default 0.5, first rungs repriced 400/700/1500 — lands EQ ~n12,
  club ~n25, GoTo ~n51, 250mm ~n183, year ≈52.6k RP vs 40.75k shop.
- **A4 Ledger overflow fix.** Streak/bonus awards stop consuming dedup ids; ledger capacity
  raised and `logged_add` failure made loud + safe (no re-award loops). Regression test in
  test_journal.
- **A5 Pause.** SPACE pauses time in session (chart and eyepiece; dwell pauses too; HUD shows
  PAUSED). The night budget still only drains while running.

### Tier B — the soul

- **B1 Inherited logbook.** New saves start with a mentor's logbook: their 60 mm, their
  half-finished Messier list (~20 entries pre-inked with dated notes), and finishing their
  list is woven into the Messier 110 ceremony. Pure text, ~50 strings.
- **B2 Club people.** 3–5 named members with one-line personalities: corkboard notes on the
  calendar, a name on the booking bump, outreach night, a loaner favor. No portraits.
- **B3 Audio pass.** Seasonal/site ambience (summer crickets, winter quiet, dark-site wind —
  wind intensity tracks seeing), focuser clicks, pencil scratch on log, differentiated
  stingers (first-time / best-view / routine / trace / purchase / certificate / first light),
  generated ambient music for menu and the M110 ceremony. `music_volume` config key.
- **B4 Guaranteed first wow + first-light moments.** First Steps routes night one to the Moon
  terminator or a bright planet when available, with a designed beat (settle animation,
  ambience duck, one line). First log with each newly bought scope gets a FIRST LIGHT banner
  + stinger.
- **B5 Moon relief render.** Terminator drama: directional crater shading (sun-side rims,
  elongated shadows scaled by terminator proximity), maria texture, rays near full. The Moon
  stops looking like a diagram.
- **B6 Incident deck.** Deterministic per-night texture events (~1 in 3 nights, hash-rolled):
  dew creeping in (countered by dew heater), battery sag on motorized mounts, car headlights
  (temporary limiting-mag hit; teaches red-light discipline), satellite crossing the field,
  wildlife noise. No fail states — anecdotes with small mechanical teeth.

### Tier C — the long tail

- **C1 Marathon Mode.** The real Messier Marathon as a selectable score-attack run from the
  menu: a March new-moon night, all 110 objects, dusk-order sequencing pressure, one attempt,
  final score card. Reuses the session engine wholesale.
- **C2 Renewable moonlit + comet storylines.** Libration-ish feature rotation, GRS transits &
  Galilean events as calendar badges, named comets with multi-week apparition arcs.
- **C3 Collection chains.** Caldwell and Herschel 400-lite walls + programs, open from
  night one alongside Messier (ruled 2026-12-18: no gating on finishing the Messier list).
  Second-act drop (2026-12-18): the full AL Herschel 400 ships as real dso.csv rows —
  396 of 400 in the game (three lack a trustworthy magnitude, NGC 650+651 count once as
  M76) — with Herschel 150 (2500 RP) and Herschel 400 (5000 RP) program rungs. Seasonal
  return rule: the first log of an object in a new ~90-day apparition pays 0.5× its
  first-light value (view tiers still apply; Moon/planets excluded, PB stinger yields).
- **C4 Dawn summary glow-up.** Best catch, sketch thumbnail, plan %, lifetime nights, and a
  tomorrow hook ("Jupiter at opposition in 3 nights; M101 well-placed and unlogged").
- **C5 QoL sweep.** Purchase + end-night confirmations, journal/settings reachable
  mid-session, trace from the calendar on clouded nights, GoTo slews to planets/Moon/
  doubles/comets, stats screen from the ledger, fullscreen toggle, HUD readable in twilight,
  daylight HUD values clamped, raw CSV no longer rendered in the journal.
- **C6 Streak → nights under the stars.** The consecutive-night decay bonus is removed;
  lifetime nights (already the ceremony's best line) is the surfaced counter.
- **C7 "Just Observe" mode.** The sandbox dressed as a menu option: free planetarium, no
  economy. Demo hook.
- **C8 Demo build.** Build flag: one fixed new-moon week with a shower, gear capped at
  binos + 60 mm, journal visible with locked pages.

## Open design questions (to discuss)

- **Early progression shape**: current plan starts with a simple kit (60mm + two
  Plössls + red-dot). Alternative under consideration: a naked-eye → binoculars →
  first-scope arc as the tutorial/early game, teaching constellations before optics.
  Decide before M3 balance pass; the simple kit stands until then.
- **Development testing affordance (must change for release)**: the chart currently
  shows ALL constellation lines and ALL DSO markers regardless of knowledge — kept
  deliberately while testing. Final game: lines/markers gate on knowledge and/or the
  star-atlas gear tier (unlearned constellations = bare stars; undiscovered DSOs
  unmarked). Revisit at the release polish pass.
- **Early progression shape — deferred** until more of the engine exists.
- **Observing mini-game**: some interactive activity *during* the dwell that helps
  log the object — shape TBD. Candidate directions: sketching (trace the object's
  outline/star pattern; accuracy scores bonus RP), detail spotting (subtle features
  fade in at the eyepiece and you click what you can pick out — dust lane, core,
  resolved edge — which becomes the log entry's detail level), or a
  micro-star-count (estimate cluster richness). Should reward attention without
  turning into a chore on every log; maybe optional with an RP multiplier.
  **Deferred** until more of the engine exists.

## Build artifacts

`zig build` produces TWO executables in `zig-out/stargazer/`:
- `stargazer` — the game (calendar/session structure, progression, save).
- `stargazer-sandbox` — free-running planetarium with all debug keys (scope cycling,
  time jumps, instant Bortle changes, env-var smoke hooks). Kept permanently as the
  feature-testing playground; new sky/optics features land here first.

## v2 parking lot

Astrophotography tier (camera, exposure vs. tracking quality, stacking across nights),
variable-star missions, occultations, binoviewers, selectable latitude, discovery
prestige system (comet hunting).
