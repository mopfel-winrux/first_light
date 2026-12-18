# First Light — Full-Concept Review Synthesis (December 2026, post-batch)

Ten parallel reviews of the SPEC §14 build: a 365-night economy simulation, an
astronomy-accuracy audit, a fresh-eyes design re-critique, a demo first-hour
playtest, a 61-screenshot UI heuristic review, a voice pass, and a four-angle
code-quality review. This file records what was FIXED during the review cycle,
what the reviews agreed on, and the ranked open list.

## Verdict (fresh-eyes re-critique)

"Nearly-full game — no longer a vertical slice by any honest definition." The
December holes scored: dwell-is-a-timer CLOSED (honest perception game, two
timer genes left), aperture-gating PARTIAL (tiers work, middle rungs dead),
second act PARTIAL (appointments exist, hands do the same thing at each),
people/why PARTIAL (mentor side effectively closed; club gated behind 2500 RP).
The single change that moves it furthest: "make the eyepiece's honesty visible"
— fix the moonlight blackout and teach the spotting layer once, in the mentor's
voice.

## Fixed during this review cycle (all committed, all suites green)

- **Dead Perseids (P0).** `(unsigned)(jd*86400)` saturates under clang -O2
  (UB on out-of-range double→u32) — the meteor spawn hash was CONSTANT, so no
  streak ever spawned, in any build, ever. Same cast made red-dot aim error
  one-directional and GoTo landing angles constant. All three now fold through
  `fl_jd_ticks()`; a Perseids ledger row verified on the 2026 peak night.
- **Save-corruption door (P0).** A marathon's borrowed save could reach disk
  through the unguarded wow-moment `save_write`. `save_commit()` is now the
  only write path.
- **GRS transits were ~5 hours off.** Wrong epoch longitude (28°→80°, per
  BAA/JUPOS Dec 2025) AND a sidereal-vs-geocentric rate error; replaced with
  the Project Pluto geocentric fit — transits now within ~10 min through 2028.
- **The glimpse tier was cancelling itself.** The hardness bonus (×~2.6 at low
  vis) applied before the tier cut, so a glimpsed galaxy paid ~90% of a held
  view. Bonus is now tier-clamped; fractions read literally (0.35/0.70).
- **Best-view churn halved** (best_view_frac 0.5→0.25) — PB re-logs were 66%
  of a year's income.
- Comet designations now real IAU form (C/2026 Q2); "Cobra Head at 300mm"
  corrected to the Schröteri inner rille; Caldwell rows/mapping, marathon
  new-moon dates, demo-week moon/Perseids, and all 20 mentor entries verified.
- Voice pass merged: one register, zero exclamation points, incident toasts in
  ambient lowercase, plaque-cased program names.
- /simplify applied: one ESC ladder, GoTo typing guard can't go stale, G no
  longer types itself, per-frame file reads hoisted, Jupiter calendar scan
  pre-gated, one night-convention (`fl_night_of` — the eyepiece's divergent
  0.17 was real), `weather_summer01` / `events_is_shower_name` shared, journal
  NGC/Moon wall overdraw fixed, dead streak branch removed, s_wow unloaded,
  "demo 0.9" → "v0.9".

## The economy, measured (zig build sim-year — greedy bot, real code paths)

- Baseline before fixes: **full 40,750 RP shop by night 16–23**; 174k RP/year,
  66% of it PB re-log churn. After the tier/PB fixes: year ≈ 118k, shop night
  25. Moonlit fortnights are FIXED: bright nights earn ~93–100% of dark nights.
- **Open decision — the pacing package** (sim-verified, not applied): raise
  tier thresholds (rp_glimpse_vis 0.45→0.9, rp_seen_vis 0.8→1.6), halve
  rp_multiplier (→0.5), reprice first rungs (7×50 150→400, 15×70 400→700,
  60mm 600→1,500). Result: binos n1, 60mm n2→n2, EQ n12, club n25, GoTo n51,
  250mm n183, year 52.6k vs shop 40.75k — matches the SPEC's 15–25 good
  nights per tier from the 150mm up. Caveat: redefines the probe-vis targets.
- **The real second act gap:** the whole 438-id catalog is swept by ~November;
  Jan–Feb runs 30–52 RP/night with 17-night dead stretches. Recommended: a
  real Herschel-400 content CSV (~160 NGCs, +20k RP pool) and a "seasonal
  return" rule (first log per ~90-day apparition pays ~0.5× first-time,
  replacing 1–4 RP chaff).
- Small finds: ACH_BUSYSKY unreachable (ISS pays once ever), ACH_GRANDTOUR
  may be impossible in 2026–27, one duplicate constellation code.

## Ranked open list (synthesis of all reviews)

### P1 — before the user playtest means anything
1. **Moonlight blackout of showpieces.** M42 (mag 4) is culled entirely under
   a gibbous moon (vis ≤ 0.25 cull) — real M42 shrugs off moonlight in a 6".
   Floor visibility by surface-brightness class. Same family as the December
   M7 wart. Half of all nights currently lose their anchor objects.
2. **Demo night one is rigged against everyone.** Fixed seed makes 8/8 100%
   cloud at arrival for every player identically; wow-router samples after
   Venus sets. Fix: weather-insure night one + sample civil twilight so step 0
   is "Point at Venus." First log inside 5 minutes.
3. **Teach the spotting layer once.** The A1 shimmer is near-invisible; players
   will experience the minigame as the old timer. One designed first-emergence
   beat + a Steffes note surfaced by First Steps.

### P2 — design decisions (user call)
4. The pacing package above (thresholds + rp_multiplier + first-rung prices).
5. Second-act content: Herschel-400 CSV + seasonal-return re-logs.
6. Wire the two mentor callbacks (M13-with-aperture → "someday, a bigger
   mirror"; M66 → M65's "next moon-dark night"), one pre-membership club
   human; cut or merge the dead scope rungs (80mm ED, 114mm); compress traces
   to main asterisms (~8 segments) and thin the "?" badges to the best-placed
   few.
7. Marathon dusk-order card in the briefing; journal wall → museum (sketch
   thumbnails as wall cells; ~90% of pieces exist).

### P3 — UI system pass (from the 61-shot review; full detail in its report)
8. Type floor 12px (kill ~90 10px call sites); color-semantics table (gold =
   payouts only); one `panel()` helper (PAD 12, GUTTER 24) for every chip/card.
9. The three mockup screens: calendar (reclaim the dead lower half, word-chip
   badges), shop (list + docked buy card), dawn summary (one centered column).
10. Small fixes queue: demo end-card still renders a live "tonight" panel;
    First Steps "log a mare" deadlocks in a new-moon week; naked-eye dew toast
    ("optics are fogging" with no optics); phantom save1.txt written from the
    menu; slot-date off-by-one; specials untuned for demo gear; marathon HUD
    shows an RP chip in an off-economy run; achievements done/undone look the
    same; in-session journal needs the session header; trace guides too faint.

### Deferred code-quality (noted, safe to batch later)
One shared ledger-row parser (~9 sscanf sites), scan_ledger/ledger_stats merge,
marathon_leave()/setup_gear extraction, config_save_global(), demo predicate
de-ifdefs, shared palette constants, horizon-crossing helper.
