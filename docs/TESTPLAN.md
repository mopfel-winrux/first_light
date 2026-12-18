# Pre-M4 Test Plan

Setup: copy `zig-out/first-light/` to the test machine. Fresh start = delete
`save.txt` and `observations.csv` next to the exe. `first-light.exe` is the game,
`first-light-sandbox.exe` the free planetarium. All tuning knobs: `settings.cfg`
(F5 reloads in-game).

## 1. Sky accuracy (sandbox)
- [ ] Open Stellarium (or sky app) set to Taxahaw SC, compare tonight ~10pm:
      same constellations in same places, Scorpius/Sagittarius low south in
      July, Big Dipper NW. Bright star names match.
- [ ] Calendar moon glyphs match the real moon phase this week.
- [ ] Advance a night (`n`) — sky shifts ~4 min of rotation per day.
- [ ] EXPECTED GAP: no Moon or planets in the sky yet (M4).

## 2. Chart view
- [ ] Drag pans, wheel zooms, ground/horizon occludes below-horizon sky.
- [ ] Cardinal letters sit on the horizon at N/NE/E/...
- [ ] [lines]/[labels]/[DSOs] buttons toggle; nothing else flickers them
      (hold WASD while watching — the old D-key flicker must be gone).
- [ ] Sunset in fast-forward: sky blue -> dusk -> black; stars fade IN
      gradually, brightest first.

## 3. Aiming & star hopping
- [ ] Right-click near a target: red FOV circles land ~1-2 deg off (red-dot
      scatter), not dead-on, not miles away.
- [ ] WASD pushes the tube coarsely in chart, finely in eyepiece; nudge-pad
      buttons do the same by mouse.
- [ ] Eyepiece <-> chart round trip keeps the aim.

## 4. Eyepiece realism
- [ ] Field drifts at 1x; drift arrow direction matches the motion; higher
      magnification = faster apparent drift.
- [ ] Newtonian scopes (114/150/200/250, club 24") rotate the field 180 vs
      chart; refractors/Maks mirror it. `realistic_orientation = 0` disables.
- [ ] Focus slider: blur hits stars AND fuzzies; swap eyepiece -> must refocus.
- [ ] High power on a poor-seeing night: stars wobble/boil.
- [ ] Averted vision: park gaze cursor ~1/3 field away from a faint object —
      it brightens slightly; directly on it, it dims.
- [ ] Filters (sandbox, all owned): UHC/OIII boost M57/M8/M27 contrast,
      *hurt* galaxies and clusters; Moon ND just dims.
- [ ] M13 in 60mm = fuzzball with grainy edge; in 200mm = resolving; club 24"
      (sandbox `t`) = star blizzard.
- [ ] Bortle 4, 60mm: M101/M74 invisible, M51/M33 averted-only, M57 easy
      (tune `dso_vis_offset` if the line feels wrong).
- [ ] Zoomed field is full of faint stars (procedural below mag 10; real
      above). Same field always shows the same pattern.

## 5. Logging & RP
- [ ] Centering an identified DSO starts the dwell ring; wandering off resets;
      defocusing PAUSES it and shows "out of focus".
- [ ] Log button appears when ring fills; logging pays RP (first time much
      more than repeats); fainter targets pay more.
- [ ] `observations.csv` gains a row per log; RP survives quit/relaunch.

## 6. Calendar & time
- [ ] Time is forward-only: no way back; skipping asks for confirmation and
      burns the nights.
- [ ] Weather on tonight+2 only, day-2 marked "?"; further days show `wx: --`.
- [ ] Forecast vs reality: tonight's forecast ~matches the session; the +2-day
      one is sometimes wrong.
- [ ] Sunset/dark times plausible for the date (~20:30/22:10 in late July).
- [ ] Sessions start ~15 min before sunset and auto-end at dawn; the End night
      button ends early; either way the calendar advances one day. No keyboard
      shortcut ends the night (q must do nothing).
- [ ] A cloudy night (cloud > 50%): gray wash overlay + fainter limiting mag.

## 7. Shop & progression
- [ ] Buy flow: row click -> Buy button; button explains blockers ("Not enough
      RP", "Needs the previous mount first", "Already owned").
- [ ] Purchases persist; new gear appears in the eyepiece rail lists and the
      session scope/mount buttons; unowned gear never appears in-session.
- [ ] RP shown = earned - spent, consistent across screens.

## 8. Mounts
- [ ] Alt-az: drift direction varies around the sky (diagonal near east/west).
- [ ] EQ (manual): nudge axes become RA/Dec — ONE axis (ra) counters all
      drift; nudge-pad labels flip to +ra/-ra/+dec/-dec.
- [ ] EQ + motor: target stays put indefinitely; drift arrow vanishes.
- [ ] Mount button only cycles owned levels.
- [ ] Polar alignment: EQ sessions open with the alignment screen. Accepting a
      sloppy alignment -> tracked targets drift ~3'/min per degree of error;
      a careful alignment -> rock solid. Polar scope (shop) adds the target
      ring + numeric readout; without it, centering Polaris leaves ~0.7 deg.
- [ ] GoTo (mount tier 4): GoTo button in session -> type M13 -> slews over a
      few seconds, lands ~0.7 deg off. "Sync GoTo on this field" in the
      eyepiece -> next slews land tight (~0.1 deg). Below-horizon and unknown
      ids refuse with a message.
- [ ] Knowledge layer: constellation names hidden at first; unlearned ones show
      a "?" on the session chart. Clicking it opens the TRACE mini-game: click
      star-to-star along the dotted figure (wrong pairs flash a message; real
      background stars act as distractors). Completing it learns the
      constellation (+25 RP once, name on chart forever, journal counts it).
- [ ] Journal screen (calendar button): Messier wall lights up logged objects,
      progress bar, constellations-learned count, recent observations list.
- [ ] New scope purchase auto-equips; session starts default to your best
      owned scope and lowest-power eyepiece.

## 9. Persistence & platform
- [ ] Quit mid-progression, relaunch: date, RP, gear, mount mode all restored.
- [ ] Windows exe runs from any folder location (assets found next to exe).
- [ ] Steady ~60 fps in both views; window resize doesn't break layouts.
- [ ] Sandbox env hooks still work (STARGAZER_AIM=M13 etc.).

## 10. Solar system (M4 core — new)
- [ ] Moon on the chart and in the eyepiece: phase matches the calendar glyph,
      terminator angle looks right, size correct (~0.5 deg). Verified vs
      astropy to ~3 arcmin.
- [ ] Moonlit nights: sky background brightens (up to ~3.4 mag at full moon
      overhead), faint DSOs wash out. New moon nights unchanged.
- [ ] Planets on the chart (colored dots, labels) where Stellarium puts them.
- [ ] Jupiter at high power: cloud bands + 4 Galilean moons whose positions
      change night to night. Saturn: rings nearly edge-on (correct for 2026).
      Venus/Mercury show phases. Mars: salmon disk + polar cap at high power.
- [ ] Planets/Moon are loggable targets (dwell + RP) like DSOs.

## 11. Lunar features, doubles, binoculars (M4 wave 2 — new)
- [ ] Moon at medium power: maria as gray patches (clipped to the disk),
      craters near the TERMINATOR show shadowed floors and bright rims;
      away from it they fade to faint outlines and aren't loggable.
- [ ] "Tonight's menu" rotates: different craters observable each night as
      the terminator sweeps; near full moon only maria + ray systems
      (Tycho/Copernicus rays) are loggable.
- [ ] Feature gates: maria loggable in binoculars; Tycho/Copernicus need
      ~50mm+ and enough magnification; rilles need 100-120mm at high power.
- [ ] Binoculars (shop: 150/400 RP): fixed magnification (no eyepiece list,
      "FIXED OPTICS"), erect image — lit limb on the OPPOSITE side vs a
      Newtonian view of the same moon. Huge fields (7 deg / 4.3 deg).
- [ ] Double stars: Albireo splits gold+blue at medium power. Tight pairs
      (Porrima 3", Zeta Aqr 2.2") need aperture (Dawes 116/D) AND steady
      seeing AND enough magnification (~2' apparent). Unsplit pairs are not
      loggable; splitting tight pairs pays more RP.
- [ ] Journal recent-list shows lunar/double names (long ids intact).

## 12. Events, club, morphology (M4 wave 3 — new)
- [ ] Target info card: while observing, the rail below RP shows the object's
      name, type, constellation, mag/size (sep for doubles, km for lunar),
      and a NEW badge on first-time targets.
- [ ] Meteor showers: on peak nights (Perseids, Aug 12) streaks radiate from
      the radiant in chart view after dark; ~8 seen pays +60 RP once per
      shower. Peak nights are never fully clouded out (weather insurance).
- [ ] ISS: some evenings a bright dot crosses the chart for ~5 min around
      21-23h; first sighting pays +40 RP.
- [ ] Comets: every few months one appears for ~a month (teal glow + tail on
      chart, coma+tail in eyepiece, loggable, 25 RP base, bright week has
      weather insurance).
- [ ] Club membership (2500 RP): calendar gains "Dark-site trip" (Bortle 2
      night, faint stuff transforms) and "Club scope night" (~70% you get the
      24"/8" Clark/16" Cass in the scope cycler; ~30% bumped with a toast).
- [ ] Morphology: M57 ring hole, M27 two lobes, M42 wings + Trapezium,
      M31/M104/M64 dust lane (150mm+), M51 companion (+spiral arcs 200mm+ at
      dark site), M33/M101 mottling (200mm+ dark site).

## 13. Front door & per-save observers (new)
- [ ] Main menu: tonight's sky fills the frame behind the title (no HUD, no
      label clutter); THREE save slots each show site + date when occupied,
      "begin a new observer" when empty; reset button per occupied slot; a
      legacy save.txt is migrated to slot 1; slots have separate logbooks.
- [ ] New game: presets fill the form; custom site name/lat/lon/Bortle stick
      (check the chart HUD shows your Bortle + sensible local time; non-US
      sites show "LT"). Beginner start = eyes only; Hobbyist = 60mm + 7x50s +
      pocket atlas. Starting over warns before erasing, and wipes the logbook.
- [ ] Settings screen edits apply immediately and persist in settings.cfg
      (comments/unknown keys preserved).
- [ ] Naked-eye opening: trace constellations for RP; Pleiades/M31/maria/
      showers loggable by eye; no focus slider; buy binos then the 60mm.
- [ ] Detail spotting (SPEC 14 A1): details emerge in the eyepiece over the
      dwell (averted vision first, then firm); a faint shimmer marks un-noted
      details under averted gaze; clicking one adds a "noted:" line (+0.3
      quality), clicking empty field adds a doubtful note (-0.25); logging
      works with nothing noted; multiplier (0.6-2.0) reflected in RP + CSV.
- [ ] Sketching (SPEC 14 A2): Sketch button during a dwell; strokes draw in
      the field; right-click/Undo removes a stroke; Done saves
      sketches/<id>_<night>.txt; log gains x1.15; journal detail pane shows
      the framed sketch with date + Export PNG writes next to the saves.
- [ ] Atlas gating: without atlases the chart only marks logged objects.
- [ ] Tonight's Plan: add/remove in journal, live altitudes in session,
      click centers chart + pulsing ring.
- [ ] Incident deck (SPEC 14 B6): ~1 night in 3 draws one card — dew (humid
      nights; limit slides down over ~an hour, milky bloom in the eyepiece;
      a dew heater turns it into a one-line anecdote), battery sag (cold +
      motor/GoTo: tracking drift doubles after ~3h), headlights (home only:
      flash + ~10 min of ruined dark adaption), a satellite streak across
      the eyepiece, wildlife. Toast at onset; a one-liner on the dawn card.
- [ ] Moonlit content (SPEC 14 C2): calendar shows "j" on evening Jupiter
      events with a "GRS transits HH:MM tonight" almanac line; logging
      Jupiter inside the window pays a +50% "jev-" bonus row (not stacking
      with a Jupiter special). Limb features rotate "well presented" per
      lunation (x2 on those lunar logs); the comet almanac line is a named
      storyline (discovered / brightening / best week / fading).

## 14. Messier Marathon (SPEC 14 C1 — new)
- [ ] Main menu MESSIER MARATHON button opens the briefing: three fixed
      March new-moon nights (2026-03-19 / 2027-03-08 / 2028-03-26, all
      shown ~0-1% moon), kit choice (classic 200mm Dob rig, or any occupied
      save slot's gear), Begin at dusk.
- [ ] The run: dusk-to-dawn session on the chosen night, always clear,
      seeing from the normal model, half the usual dwell per log. Top strip:
      "M n/110", time to dawn, and the three unlogged Messiers setting
      within 90 min (M74/M77 show up right at dusk — the evening rush).
- [ ] Esc in the session opens the abandon confirm; abandoning or finishing
      returns to the menu with the real save reloaded.
- [ ] Dawn (or End night) shows the score card: big N/110, dusk-to-end
      times, the ones that got away, best-run line. Best run persists in
      marathon_best.txt (N + date) next to the saves.
- [ ] A marathon run NEVER touches save*.txt / observations*.csv (the run
      journal is in-memory only; checksum the save dir before/after).
- [ ] Env hooks: STARGAZER_MARATHON=1 jumps to the briefing;
      STARGAZER_MARATHON_RUN=1 autostarts night 1 with the classic rig;
      STARGAZER_MARATHON_SKIP_MIN=N starts N sim-minutes past dusk
      (combine with STARGAZER_SHOT / STARGAZER_AUTOEND as usual).

## 15. QoL sweep (SPEC 14 C5 — new)
- [ ] GoTo slews to everything: M13 still works; "jupiter", "moon", "albireo"
      (any case, name prefix — "jup", "alb") slew too; the active comet
      answers by name while one is in the sky. Below-horizon targets refuse
      with the resolved name; unknown text says "nothing by that name".
- [ ] Shop purchase confirm: first click on Buy arms the button ("Really buy
      for N RP?"), a second click within ~3 s buys (purchase sting plays
      then); the arm lapses quietly, and moving the selection disarms.
- [ ] Journal gains a Stats tab: lifetime/spent/in-hand RP, nights under the
      stars, logs + distinct objects, per-type counts, first log, best
      single night, "old friend". All numbers re-derive from the CSV alone
      (delete nothing, restart, same numbers).
- [ ] Recent observations are humanized: date / id / +RP / note columns,
      newest first, ~8 rows; a RECOVERY or award row shows date + note + RP,
      never the raw CSV line.
- [ ] Journal button in the session bar (chart view, not in a marathon):
      opens the journal mid-night, Back to session returns; the clock keeps
      running in there (pause first with SPACE to stop it). Sound/ambience/
      music volume rows sit at the bottom of the in-session journal.
- [ ] Calendar: when tonight is >=60% cloud and an unlearned constellation
      is up at ~22:00, the night panel offers "Study the charts" -> the
      trace mini-game, returning to the calendar; the trace award lands in
      the ledger (dated tonight) without a session.
- [ ] Calendar: after dismissing the dawn summary, the tonight panel shows
      "last night: N logs, +N RP" (ledger-derived).
- [ ] F11 toggles fullscreen anywhere; the Settings row does the same;
      `fullscreen` persists in settings.cfg and applies at startup; leaving
      fullscreen restores the configured window size.
- [ ] Env hooks: STARGAZER_JOURNAL=stats|session, STARGAZER_SHOP=1 (+
      STARGAZER_BUYARM=1 arms the first buyable row), STARGAZER_GOTO=<text>
      (opens the dialog at frame 5, slews at frame 10; also skips the
      alignment screen).

## 16. Demo build (SPEC 14 C8 — new)
Build with `zig build -Ddemo=true` (exes become first-light-demo /
first-light-sandbox-demo; the normal build is byte-for-byte unaffected).
- [ ] Menu: gold DEMO tag next to the version string; MESSIER MARATHON
      button gone; JUST OBSERVE still there.
- [ ] Calendar is the fixed week 2026-08-08 .. 08-14 (Perseids on the Aug 12
      new moon). New saves start on 8/8 whatever the real date; cells past
      8/14 are dim "full game" and unclickable; skip-ahead can't pass 8/14;
      "DEMO WEEK" footer line.
- [ ] After the last night's dawn the calendar shows the permanent end card
      ("the sky goes on..."), Observe is gone, Shop/Journal/menu still work,
      and resetting a slot from the menu replays the week.
- [ ] Shop: only the 7x50s, the 60mm and the 32mm Plossl are buyable; every
      other row stays visible, greyed "full game"; Buy button reads "In the
      full game". Club venues (dark site / bookings) show the same tag even
      on an imported full-game save (saves stay compatible both ways).
- [ ] Journal: all walls render with a "DEMO WEEK" watermark line.
- [ ] Just Observe / sandbox: capped at 30 real minutes per launch, then a
      gentle card; click returns to the menu (standalone: closes).
- [ ] Demo-only env hooks: STARGAZER_SHOP=1 opens the shop for shots;
      STARGAZER_DEMO_CAP_S=N shortens the Just Observe cap.

## Known gaps — do not file as bugs (M4 remainder)
- Lunar surface features & terminator gameplay not yet in (Moon is a smooth
  phase disk); events (meteors/ISS/comets), dark-site trips, club scopes and
  the DSO morphology pass are still coming.
- Clouds are constant per night (no rolling banks).
- Faint stars below mag 10 are procedural texture, not catalog stars.

## 17. Controls streamline (new)
- [ ] H toggles a context-aware controls card (chart vs eyepiece); the help
      lines in both views mention it. STARGAZER_HELP=1 opens it for shots.
- [ ] Eyepiece: mouse wheel racks focus, shift+wheel cycles eyepieces,
      arrow keys nudge like WASD.
- [ ] Shift reverses all gear cycles (E/T/F), G opens GoTo (mount 3, chart).
- [ ] With the GoTo dialog open, typing target names never fires gear or
      speed hotkeys (e.g. "mars" must not switch the mount).
