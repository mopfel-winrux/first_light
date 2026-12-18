#include "raylib.h"
#include "astro.h"
#include "config.h"
#include "catalog.h"
#include "chart.h"
#include "optics.h"
#include "skymodel.h"
#include "mount.h"
#include "journal.h"
#include "eyepiece.h"
#include "ui.h"
#include "audio.h"
#include "solarsys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef enum { VIEW_CHART, VIEW_EYEPIECE } View;

// The sandbox: free-running planetarium with every debug affordance. This is
// the permanent feature-testing playground — the game proper lives in game.c.
// embedded=true is "Just Observe" (SPEC 14 C7): entered from the game's menu,
// tonight's real sky (the one legitimate system-clock read — a planetarium is
// not gameplay), notes to a scratch file instead of a slot's ledger, and ESC
// on the chart hands the window back to the menu instead of quitting.
int sandbox_run_mode(Config *cfgp, Catalog *catp, bool embedded) {
    Config cfg = *cfgp;
    Catalog cat = *catp;

    double jd = !embedded && cfg.start_jd > 0
                    ? cfg.start_jd
                    : astro_jd_from_unix((double)time(NULL));
    double chart_speed = cfg.time_scale_chart;
    bool paused = false;
    View view = VIEW_CHART;

    ChartView chart;
    chart_init(&chart);
    Mount mnt;
    mount_init(&mnt);
    mnt.drift_mult = cfg.drift_multiplier;
    Journal journal;
    journal_init(&journal, embedded ? "just-observe.csv" : "observations.csv");
    journal.dwell_need_s = cfg.log_dwell_seconds;

    // M2 loadout: full tables are in optics.c; shop gating arrives in M3.
    int scope_i = 0, ep_i = 1; // 60mm achromat + 25mm Plossl
    Loadout gear = { &OPTICS_SCOPES[0], &OPTICS_EYEPIECES[1], FILT_NONE };
    EyepieceState eps;
    eyepiece_init(&eps);

    // Smoke-test hooks: STARGAZER_SHOT=file.png renders 30 frames, saves, exits
    // (STARGAZER_FRAMES=N overrides the frame count — long enough for a dwell).
    // STARGAZER_AIM=M13 starts in the eyepiece pointed dead-on at that object.
    // STARGAZER_MOUSE=x,y pins the cursor (averted-vision checks, headless).
    const char *shot = getenv("STARGAZER_SHOT");
    const char *env_frames = getenv("STARGAZER_FRAMES");
    int shot_frame = env_frames ? atoi(env_frames) : 30;
    int env_mx = -1, env_my = -1;
    const char *env_mouse = getenv("STARGAZER_MOUSE");
    if (env_mouse) sscanf(env_mouse, "%d,%d", &env_mx, &env_my);
    const char *aim = getenv("STARGAZER_AIM");
    const char *env_scope = getenv("STARGAZER_SCOPE");
    const char *env_ep = getenv("STARGAZER_EP");
    const char *env_focus = getenv("STARGAZER_FOCUS");
    if (env_focus) eps.focus_pos = (float)atof(env_focus);
    const char *env_zoom = getenv("STARGAZER_ZOOM");
    if (env_zoom) chart.scale = atof(env_zoom);
    if (env_scope) {
        scope_i = atoi(env_scope) % OPTICS_NSCOPES;
        gear.scope = &OPTICS_SCOPES[scope_i];
    }
    if (env_ep) {
        ep_i = atoi(env_ep) % OPTICS_NEYEPIECES;
        gear.ep = &OPTICS_EYEPIECES[ep_i];
    }
    if (aim) {
        const Dso *sd = solarsys_dsos(jd);
        for (int i = 0; i < SOLAR_NBODIES; i++)
            if (!strcmp(sd[i].id, aim)) {
                double alt, az;
                astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude,
                                       sd[i].ra, sd[i].dec, &alt, &az);
                mnt.aim_az = az;
                mnt.aim_alt = alt;
                view = getenv("STARGAZER_VIEW_CHART") ? VIEW_CHART : VIEW_EYEPIECE;
            }
        for (int i = 0; i < cat.ndbls; i++)
            if (!strcmp(cat.dbls[i].name, aim)) {
                double alt, az;
                astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude,
                                       cat.dbls[i].ra, cat.dbls[i].dec, &alt, &az);
                mnt.aim_az = az;
                mnt.aim_alt = alt;
                view = VIEW_EYEPIECE;
            }
        for (int i = 0; i < cat.ndsos; i++)
            if (!strcmp(cat.dsos[i].id, aim)) {
                double alt, az;
                astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude,
                                       cat.dsos[i].ra, cat.dsos[i].dec, &alt, &az);
                mnt.aim_az = az;
                mnt.aim_alt = alt;
                view = getenv("STARGAZER_VIEW_CHART") ? VIEW_CHART : VIEW_EYEPIECE;
                break;
            }
    }
    int frame = 0;
#ifdef STARGAZER_DEMO
    // The demo's free look at the sky: half an hour of real time per launch
    // (cumulative across visits), then a gentle card and back to the menu.
    // STARGAZER_DEMO_CAP_S shortens the cap for testing.
    static double demo_used_s = 0;
    double demo_cap_s = 30.0 * 60.0;
    if (getenv("STARGAZER_DEMO_CAP_S"))
        demo_cap_s = atof(getenv("STARGAZER_DEMO_CAP_S"));
    double demo_t0 = GetTime();
#endif

    while (!WindowShouldClose()) {
        audio_update(true, mnt.slewing);
#ifdef STARGAZER_DEMO
        if (demo_used_s + GetTime() - demo_t0 >= demo_cap_s) {
            if (shot && ++frame >= shot_frame) {
                TakeScreenshot(shot);
                break;
            }
            BeginDrawing();
            ClearBackground((Color){ 6, 8, 14, 255 });
            int dmx = GetScreenWidth() / 2, dmy = GetScreenHeight() / 2;
            const char *d1 = "that's the demo's half hour under the stars";
            const char *d2 = "the sky goes on. the full game follows it.";
            const char *d3 = embedded ? "wishlist First Light - click for the menu"
                                      : "wishlist First Light - click to close";
            DrawText(d1, dmx - MeasureText(d1, 12) / 2, dmy - 44, 12,
                     (Color){ 150, 158, 175, 255 });
            DrawText(d2, dmx - MeasureText(d2, 16) / 2, dmy - 12, 16, RAYWHITE);
            DrawText(d3, dmx - MeasureText(d3, 12) / 2, dmy + 26, 12,
                     (Color){ 235, 210, 140, 255 });
            EndDrawing();
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) ||
                IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_ESCAPE))
                break;
            continue;
        }
#endif
        if (shot && ++frame == shot_frame) {
            TakeScreenshot(shot);
            break;
        }
        if (env_mx >= 0) SetMousePosition(env_mx, env_my);

        // ---- shared controls ----
        if (IsKeyPressed(KEY_TAB)) view = view == VIEW_CHART ? VIEW_EYEPIECE : VIEW_CHART;
        if (IsKeyPressed(KEY_ESCAPE) && view == VIEW_EYEPIECE) view = VIEW_CHART;
        else if (embedded && IsKeyPressed(KEY_ESCAPE)) break; // back to the menu
        if (IsKeyPressed(KEY_E)) {
            ep_i = (ep_i + (IsKeyDown(KEY_LEFT_SHIFT) ? OPTICS_NEYEPIECES - 1 : 1))
                   % OPTICS_NEYEPIECES;
            gear.ep = &OPTICS_EYEPIECES[ep_i];
            eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
        }
        if (IsKeyPressed(KEY_F)) gear.filter = (gear.filter + 1) % FILT_COUNT;
        if (IsKeyPressed(KEY_T)) { // sandbox: cycle every scope freely
            scope_i = (scope_i + 1) % OPTICS_NSCOPES;
            gear.scope = &OPTICS_SCOPES[scope_i];
            eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
        }
        if (IsKeyPressed(KEY_M)) // sandbox: cycle mount modes freely
            mount_set_mode(&mnt, (mnt.mode + 1) % 3);
        if (IsKeyPressed(KEY_SPACE)) paused = !paused;
        if (IsKeyPressed(KEY_B)) {
            cfg.home_bortle += IsKeyDown(KEY_LEFT_SHIFT) ? -1 : 1;
            if (cfg.home_bortle < 1) cfg.home_bortle = 1;
            if (cfg.home_bortle > 9) cfg.home_bortle = 9;
        }
        if (IsKeyPressed(KEY_F5)) {
            config_defaults(&cfg);
            config_load(&cfg, "settings.cfg");
            journal.dwell_need_s = cfg.log_dwell_seconds;
            mnt.drift_mult = cfg.drift_multiplier;
        }

        // ---- time ----
        double speed;
        if (view == VIEW_EYEPIECE) {
            speed = cfg.time_scale_eyepiece;
        } else {
            if (IsKeyPressed(KEY_ONE))   chart_speed = 1.0;
            if (IsKeyPressed(KEY_TWO))   chart_speed = cfg.time_scale_chart;
            if (IsKeyPressed(KEY_THREE)) chart_speed = 600.0;
            if (IsKeyPressed(KEY_FOUR))  chart_speed = 6000.0;
            if (IsKeyPressed(KEY_COMMA))  jd -= 1.0 / 24.0;
            if (IsKeyPressed(KEY_PERIOD)) jd += 1.0 / 24.0;
            if (IsKeyPressed(KEY_N)) jd += 1.0;
            if (IsKeyPressed(KEY_P)) jd -= 1.0;
            speed = chart_speed;
        }
        double sim_dt = paused ? 0 : GetFrameTime() * speed;
        jd += sim_dt / 86400.0;

        mount_update(&mnt, jd, cfg.longitude, cfg.latitude);

        // ---- sky state ----
        double sun_ra, sun_dec, sun_alt, sun_az;
        astro_sun_radec(jd, &sun_ra, &sun_dec);
        astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude,
                               sun_ra, sun_dec, &sun_alt, &sun_az);
        const SolarBody *sol0 = solarsys_get(jd);
        double moon_alt, moon_az;
        astro_altaz_from_j2000(jd, cfg.longitude, cfg.latitude,
                               sol0[0].ra, sol0[0].dec, &moon_alt, &moon_az);
        SkyState sky = {
            .sun_alt_deg = sun_alt,
            .bortle = (float)cfg.home_bortle,
            .seeing_arcsec = (float)cfg.seeing_arcsec,
            .transparency = 0.9f,
            .dso_vis_offset = (float)cfg.dso_vis_offset,
            .moon_alt_deg = (float)moon_alt,
            .moon_illum = sol0[0].illum,
        };
        Optics optics = optics_derive(&gear, cfg.realistic_orientation);

        BeginDrawing();
        if (view == VIEW_CHART) {
            chart_handle_input(&chart, &mnt, &cfg, jd, ~0u);
            chart_draw(&chart, &cat, &cfg, jd, &mnt, &optics, NULL, NULL, 2);
            ui_frame_start();
            chart_draw_toggles(&chart, (float)GetScreenWidth() - 190,
                               (float)GetScreenHeight() - 66);
            char hud[240];
            snprintf(hud, sizeof hud,
                     "%s  x%.0f  [space] pause [1-4] speed [,.] hr [n] day [b] bortle "
                     "[wasd] push scope [right-click] red-dot aim [tab] eyepiece "
                     "[e] %s [f] %s [t] %s%s",
                     paused ? "PAUSED" : "RUN", speed,
                     gear.ep->name, OPTICS_FILTER_NAMES[gear.filter], gear.scope->name,
                     embedded ? " [esc] back to menu" : "");
            DrawText(hud, 12, GetScreenHeight() - 24, 12, (Color){ 170, 170, 190, 200 });
            if (embedded) { // top-right, clear of the chart's clock box
                int w1 = MeasureText("JUST OBSERVE", 14);
                int w2 = MeasureText("tonight's sky - no clock, no score", 10);
                DrawText("JUST OBSERVE", GetScreenWidth() - w1 - 12, 10, 14,
                         (Color){ 200, 206, 220, 230 });
                DrawText("tonight's sky - no clock, no score",
                         GetScreenWidth() - w2 - 12, 28, 10,
                         (Color){ 150, 158, 175, 200 });
            }
        } else {
            EyepieceActions act;
            eyepiece_frame(&eps, &cat, &cfg, &sky, &mnt, &gear, &journal, jd,
                           sim_dt, ~0u, ~0u, 0, true, ~0u, &act);
            if (act.select_ep >= 0) {
                ep_i = act.select_ep;
                gear.ep = &OPTICS_EYEPIECES[ep_i];
                eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
            }
            if (act.select_filter >= 0) gear.filter = (FilterId)act.select_filter;
            if (act.cycle_scope) {
                scope_i = (scope_i + act.cycle_scope + OPTICS_NSCOPES) % OPTICS_NSCOPES;
                gear.scope = &OPTICS_SCOPES[scope_i];
                eyepiece_on_swap(&eps, (unsigned)(ep_i * 7919 + scope_i));
            }
            if (act.to_chart) view = VIEW_CHART;
        }
        EndDrawing();
    }
#ifdef STARGAZER_DEMO
    demo_used_s += GetTime() - demo_t0; // the half hour spans re-entries
#endif

    return 0;
}

// The standalone sandbox binary's entry (and the historical name).
int sandbox_run(Config *cfgp, Catalog *catp) {
    return sandbox_run_mode(cfgp, catp, false);
}
