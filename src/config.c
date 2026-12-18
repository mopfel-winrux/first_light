#include "config.h"
#include "astro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void config_defaults(Config *c) {
    c->latitude = 34.696;      // Gayle H. Riggsbee Observatory, Taxahaw SC
    c->longitude = -80.537;
    c->home_bortle = 4;
    c->darksite_bortle = 2;
    c->darksite_cost_rp = 75;
    c->time_scale_chart = 30.0;
    c->time_scale_chart_min = 8.0;
    c->time_scale_eyepiece = 1.0;
    c->window_w = 1280;
    c->window_h = 800;
    c->fullscreen = false;
    c->start_jd = 0.0;
    c->seeing_arcsec = 2.5;
    c->reddot_error_deg = 1.5;
    c->realistic_orientation = true;
    c->log_dwell_seconds = 20.0;
    c->dso_vis_offset = 0.3;
    c->averted_gain_mag = 0.6;
    c->sound_volume = 0.7;
    c->music_volume = 0.5;
    c->ambience_volume = 0.8;
    // Year-sim retune (sim_year, 2026-12): PB re-logs were 2/3 of annual
    // income at 0.5 (every gear jump and steady night re-opened the whole
    // catalog at 2.5x base); 0.25 keeps the "best view yet" moment at 1.25x.
    c->best_view_frac = 0.25;
    c->special_mult = 2.5;
    // Pacing package (year-sim verified, ruled 2026-12-18): thresholds at
    // 0.9/1.6 mean a view must be comfortably held before it pays full value,
    // and rp_multiplier 0.5 halves the global scale. With the repriced first
    // rungs this lands each gear tier after ~15-25 good nights (SPEC 14 A3).
    c->rp_glimpse_vis = 0.90;
    c->rp_seen_vis = 1.60;
    // View-quality fractions read literally: journal_log_i clamps the
    // "harder sightings pay more" bonus to the seen tier, so a glimpse
    // really pays 35% (the year-sim caught the bonus cancelling the cut).
    c->rp_glimpse_frac = 0.35;
    c->rp_seen_frac = 0.70;
    c->rp_multiplier = 0.5;
    c->drift_multiplier = 1.0;
    c->seeing_strength = 1.0;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
        *--e = 0;
    return s;
}

bool config_load(Config *c, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *p = trim(line);
        if (*p == '#' || *p == 0) continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = trim(p), *val = trim(eq + 1);
        if (!strcmp(key, "latitude")) c->latitude = atof(val);
        else if (!strcmp(key, "longitude")) c->longitude = atof(val);
        else if (!strcmp(key, "home_bortle")) c->home_bortle = atoi(val);
        else if (!strcmp(key, "darksite_bortle")) c->darksite_bortle = atoi(val);
        else if (!strcmp(key, "darksite_cost_rp")) c->darksite_cost_rp = atoi(val);
        else if (!strcmp(key, "time_scale_chart")) c->time_scale_chart = atof(val);
        else if (!strcmp(key, "time_scale_chart_min")) c->time_scale_chart_min = atof(val);
        else if (!strcmp(key, "time_scale_eyepiece")) c->time_scale_eyepiece = atof(val);
        else if (!strcmp(key, "window_w")) c->window_w = atoi(val);
        else if (!strcmp(key, "window_h")) c->window_h = atoi(val);
        else if (!strcmp(key, "fullscreen")) c->fullscreen = atoi(val) != 0;
        else if (!strcmp(key, "seeing_arcsec")) c->seeing_arcsec = atof(val);
        else if (!strcmp(key, "reddot_error_deg")) c->reddot_error_deg = atof(val);
        else if (!strcmp(key, "realistic_orientation")) c->realistic_orientation = atoi(val) != 0;
        else if (!strcmp(key, "log_dwell_seconds")) c->log_dwell_seconds = atof(val);
        else if (!strcmp(key, "dso_vis_offset")) c->dso_vis_offset = atof(val);
        else if (!strcmp(key, "averted_gain_mag")) c->averted_gain_mag = atof(val);
        else if (!strcmp(key, "sound_volume")) c->sound_volume = atof(val);
        else if (!strcmp(key, "music_volume")) c->music_volume = atof(val);
        else if (!strcmp(key, "ambience_volume")) c->ambience_volume = atof(val);
        else if (!strcmp(key, "best_view_frac")) c->best_view_frac = atof(val);
        else if (!strcmp(key, "special_mult")) c->special_mult = atof(val);
        else if (!strcmp(key, "rp_glimpse_vis")) c->rp_glimpse_vis = atof(val);
        else if (!strcmp(key, "rp_seen_vis")) c->rp_seen_vis = atof(val);
        else if (!strcmp(key, "rp_glimpse_frac")) c->rp_glimpse_frac = atof(val);
        else if (!strcmp(key, "rp_seen_frac")) c->rp_seen_frac = atof(val);
        else if (!strcmp(key, "rp_multiplier")) c->rp_multiplier = atof(val);
        else if (!strcmp(key, "drift_multiplier")) c->drift_multiplier = atof(val);
        else if (!strcmp(key, "seeing_strength")) c->seeing_strength = atof(val);
        else if (!strcmp(key, "start_date")) {
            // ISO "YYYY-MM-DD HH:MM" interpreted as UTC
            int y, mo, d, h = 0, mi = 0;
            if (sscanf(val, "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) >= 3)
                c->start_jd = astro_jd_from_civil(y, mo, d, h, mi, 0);
        }
    }
    fclose(f);
    if (c->home_bortle < 1) c->home_bortle = 1;
    if (c->home_bortle > 9) c->home_bortle = 9;
    return true;
}

void config_save(const Config *c, const char *path) {
    char keep[64][160];
    int nkeep = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        char line[160];
        while (fgets(line, sizeof line, f) && nkeep < 64) {
            char probe[160];
            snprintf(probe, sizeof probe, "%s", line);
            char *eq = strchr(probe, '=');
            bool known = false;
            if (eq) {
                *eq = 0;
                char *k = trim(probe);
                const char *keys[] = { "latitude", "longitude", "home_bortle",
                    "darksite_bortle", "darksite_cost_rp",
                    "time_scale_chart", "time_scale_chart_min",
                    "time_scale_eyepiece",
                    "window_w", "window_h", "fullscreen",
                    "seeing_arcsec", "reddot_error_deg",
                    "realistic_orientation", "log_dwell_seconds", "dso_vis_offset",
                    "averted_gain_mag", "sound_volume", "music_volume",
                    "ambience_volume", "best_view_frac",
                    "special_mult", "streak_bonus_pct", "rp_glimpse_vis",
                    "rp_seen_vis", "rp_glimpse_frac", "rp_seen_frac",
                    "rp_multiplier", "drift_multiplier", "seeing_strength" };
                for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++)
                    if (!strcmp(k, keys[i])) known = true;
            }
            if (!known) snprintf(keep[nkeep++], 160, "%s", line);
        }
        fclose(f);
    }
    f = fopen(path, "w");
    if (!f) return;
    if (nkeep == 0)
        fputs("# First Light settings - every balance knob lives here.\n"
              "# The game reads this file at startup (the Settings screen\n"
              "# edits it); the sandbox also reloads it live with F5.\n"
              "# Per-save observers override latitude/longitude/home_bortle.\n"
              "# Optional: start_date = YYYY-MM-DD HH:MM (UTC) for testing.\n"
              "# time_scale_chart_min: chart-speed floor in the game (the\n"
              "#   night is a budget). rp_glimpse/seen_vis+frac: view-quality\n"
              "#   RP tiers; rp_multiplier/drift_multiplier/seeing_strength:\n"
              "#   global economy / mount-drift / seeing-blur scales.\n\n",
              f);
    for (int i = 0; i < nkeep; i++) fputs(keep[i], f);
    fprintf(f,
        "latitude = %.4f\nlongitude = %.4f\nhome_bortle = %d\n"
        "darksite_bortle = %d\ndarksite_cost_rp = %d\n"
        "time_scale_chart = %g\ntime_scale_eyepiece = %g\n"
        "window_w = %d\nwindow_h = %d\nseeing_arcsec = %g\n"
        "reddot_error_deg = %g\nrealistic_orientation = %d\n"
        "log_dwell_seconds = %g\ndso_vis_offset = %g\naverted_gain_mag = %g\n",
        c->latitude, c->longitude, c->home_bortle, c->darksite_bortle,
        c->darksite_cost_rp,
        c->time_scale_chart, c->time_scale_eyepiece, c->window_w, c->window_h,
        c->seeing_arcsec, c->reddot_error_deg, c->realistic_orientation ? 1 : 0,
        c->log_dwell_seconds, c->dso_vis_offset, c->averted_gain_mag);
    fprintf(f, "fullscreen = %d\n", c->fullscreen ? 1 : 0);
    fprintf(f, "sound_volume = %g\nmusic_volume = %g\nambience_volume = %g\n",
            c->sound_volume, c->music_volume, c->ambience_volume);
    fprintf(f, "best_view_frac = %g\nspecial_mult = %g\n",
            c->best_view_frac, c->special_mult);
    fprintf(f, "time_scale_chart_min = %g\n", c->time_scale_chart_min);
    fprintf(f, "rp_glimpse_vis = %g\nrp_seen_vis = %g\n"
               "rp_glimpse_frac = %g\nrp_seen_frac = %g\n",
            c->rp_glimpse_vis, c->rp_seen_vis,
            c->rp_glimpse_frac, c->rp_seen_frac);
    fprintf(f, "rp_multiplier = %g\ndrift_multiplier = %g\n"
               "seeing_strength = %g\n",
            c->rp_multiplier, c->drift_multiplier, c->seeing_strength);
    fclose(f);
}
