#include "raylib.h"
#include "config.h"
#include "catalog.h"
#include "solarsys.h"
#include "audio.h"
#include <stdio.h>

int sandbox_run(Config *cfg, Catalog *cat);
int game_run(Config *cfg, Catalog *cat);

int main(void) {
    // Prefer assets from the working directory (dev runs from the repo root);
    // otherwise run out of the folder the executable lives in (shipped builds,
    // double-clicked on Windows from anywhere).
    if (!FileExists("data/stars.csv")) {
        const char *appdir = GetApplicationDirectory();
        if (appdir && appdir[0]) ChangeDirectory(appdir);
    }

    Config cfg;
    config_defaults(&cfg);
    if (!config_load(&cfg, "settings.cfg"))
        config_save(&cfg, "settings.cfg"); // materialize the knobs on first run

    Catalog cat;
    if (!catalog_load(&cat, "data")) {
        fprintf(stderr, "Failed to load catalogs from data/ next to the executable "
                        "or the working directory — run tools/fetch_data.sh?\n");
        return 1;
    }
    printf("catalog: %d stars, %d segments, %d constellations, %d DSOs, %d doubles\n",
           cat.nstars, cat.nsegs, cat.ncons, cat.ndsos, cat.ndbls);
    if (!solarsys_load_features("data"))
        fprintf(stderr, "warning: moon_features.csv missing - lunar game disabled\n");

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
#if defined(STARGAZER_SANDBOX) && defined(STARGAZER_DEMO)
    InitWindow(cfg.window_w, cfg.window_h, "First Light [sandbox demo]");
#elif defined(STARGAZER_SANDBOX)
    InitWindow(cfg.window_w, cfg.window_h, "First Light [sandbox]");
#elif defined(STARGAZER_DEMO)
    InitWindow(cfg.window_w, cfg.window_h, "First Light [demo]");
#else
    InitWindow(cfg.window_w, cfg.window_h, "First Light");
#endif
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);
    { // window icon: a little diffraction-spiked star, generated
        Image ico = GenImageColor(32, 32, (Color){ 8, 10, 18, 255 });
        for (int i = 0; i < 32; i++) {
            int d = i > 16 ? i - 16 : 16 - i;
            unsigned char a = d < 14 ? (unsigned char)(235 - d * 16) : 0;
            ImageDrawPixel(&ico, i, 16, (Color){ 255, 255, 250, a });
            ImageDrawPixel(&ico, 16, i, (Color){ 255, 255, 250, a });
        }
        ImageDrawCircle(&ico, 16, 16, 3, (Color){ 255, 255, 250, 255 });
        ImageDrawPixel(&ico, 24, 8, (Color){ 200, 210, 235, 255 });
        ImageDrawPixel(&ico, 7, 22, (Color){ 235, 220, 190, 255 });
        SetWindowIcon(ico);
        UnloadImage(ico);
    }
    audio_init((float)cfg.sound_volume, (float)cfg.ambience_volume,
               (float)cfg.music_volume);
    if (cfg.fullscreen && !IsWindowFullscreen()) {
        // raylib wants the window sized to the monitor before going fullscreen
        int mon = GetCurrentMonitor();
        SetWindowSize(GetMonitorWidth(mon), GetMonitorHeight(mon));
        ToggleFullscreen();
    }

#ifdef STARGAZER_SANDBOX
    int rc = sandbox_run(&cfg, &cat);
#else
    int rc = game_run(&cfg, &cat);
#endif

    catalog_free(&cat);
    audio_shutdown();
    CloseWindow();
    return rc;
}
