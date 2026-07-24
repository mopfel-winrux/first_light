#include "raylib.h"
#include "config.h"
#include "catalog.h"
#include "solarsys.h"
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
    config_load(&cfg, "settings.cfg");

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
#ifdef STARGAZER_SANDBOX
    InitWindow(cfg.window_w, cfg.window_h, "First Light [sandbox]");
#else
    InitWindow(cfg.window_w, cfg.window_h, "First Light");
#endif
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);

#ifdef STARGAZER_SANDBOX
    int rc = sandbox_run(&cfg, &cat);
#else
    int rc = game_run(&cfg, &cat);
#endif

    catalog_free(&cat);
    CloseWindow();
    return rc;
}
