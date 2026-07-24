#ifndef CHART_H
#define CHART_H

#include "raylib.h"
#include "catalog.h"
#include "journal.h"
#include "config.h"
#include "mount.h"
#include "optics.h"
#include <stdbool.h>

typedef struct {
    double center_az, center_alt;  // view center, degrees
    double scale;                  // pixels per radian (stereographic)
    bool show_conlines, show_labels, show_dsos;
    bool hide_hud;                 // menu backdrop: skip the info bar
    bool dragging;
} ChartView;

void chart_init(ChartView *v);

// Pan/zoom + scope control: WASD pushes the tube, right-click sights the
// red-dot finder at the clicked spot (with cfg->reddot_error_deg scatter).
void chart_handle_input(ChartView *v, Mount *mnt, const Config *cfg, double jd,
                        unsigned owned_acc);

// Draw the whole chart frame. optics draws the eyepiece-FOV + finder circles
// at the scope aim (pass NULL to skip).
// learned: per-constellation flags (parallel to cat->cons) controlling name
// labels — the chart is the knowledge map. NULL shows every name (sandbox).
// jr + atlas gate DSO markers (release design): marker shown if logged before,
// or atlas >= 1 (bright Messiers, mag <= 7.5), or atlas >= 2 (all). jr == NULL
// shows everything (sandbox / testing).
void chart_draw(const ChartView *v, const Catalog *cat, const Config *cfg,
                double jd, const Mount *mnt, const Optics *optics,
                const bool *learned, const Journal *jr, int atlas);

// Lines/labels/DSOs toggle buttons (draw during the UI pass).
void chart_draw_toggles(ChartView *v, float x, float y);

// Project a J2000 unit vector to chart screen coords. Returns false if the
// point is culled or below the horizon.
bool chart_project(const ChartView *v, const Config *cfg, double jd,
                   const float vec[3], Vector2 *out);

// Inverse: screen point -> J2000 unit vector (false below the horizon).
bool chart_screen_to_j2000(const ChartView *v, const Config *cfg, double jd,
                           Vector2 screen, float out[3]);

#endif
