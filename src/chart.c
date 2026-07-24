#include "chart.h"
#include "astro.h"
#include "raylib.h"
#include "rlgl.h"
#include "ui.h"
#include "solarsys.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define D2R (3.14159265358979323846 / 180.0)

typedef struct {
    double n[3], e[3], z[3];       // horizontal basis in equatorial coords
    double C[3], R[3], U[3];       // view center + screen basis in horizontal coords
    double cx, cy, scale;
} Proj;

static void horiz_vec(double az_deg, double alt_deg, double out[3]) {
    double az = az_deg * D2R, alt = alt_deg * D2R;
    out[0] = cos(alt) * cos(az);   // N
    out[1] = cos(alt) * sin(az);   // E
    out[2] = sin(alt);             // U
}

static void proj_setup(Proj *p, const ChartView *v, const Config *cfg, double jd) {
    astro_sky_frame(jd, cfg->longitude, cfg->latitude, p->n, p->e, p->z);
    horiz_vec(v->center_az, v->center_alt, p->C);
    double az = v->center_az * D2R, alt = v->center_alt * D2R;
    p->R[0] = -sin(az); p->R[1] = cos(az); p->R[2] = 0;              // +screen x
    p->U[0] = -sin(alt) * cos(az); p->U[1] = -sin(alt) * sin(az); p->U[2] = cos(alt);
    p->cx = GetScreenWidth() / 2.0;
    p->cy = GetScreenHeight() / 2.0;
    p->scale = v->scale;
}

// Equatorial unit vector -> horizontal components via frame dot products.
static void eq_to_horiz(const Proj *p, const float v[3], double out[3]) {
    out[0] = v[0] * p->n[0] + v[1] * p->n[1] + v[2] * p->n[2];
    out[1] = v[0] * p->e[0] + v[1] * p->e[1] + v[2] * p->e[2];
    out[2] = v[0] * p->z[0] + v[1] * p->z[1] + v[2] * p->z[2];
}

// Stereographic projection of a horizontal-frame unit vector. Returns false if
// the point is on the far hemisphere (culled).
static bool proj_point(const Proj *p, const double P[3], Vector2 *out) {
    double cosc = P[0] * p->C[0] + P[1] * p->C[1] + P[2] * p->C[2];
    if (cosc < -0.3) return false;
    double k = 2.0 / (1.0 + cosc);
    double X = k * (P[0] * p->R[0] + P[1] * p->R[1] + P[2] * p->R[2]) * 0.5;
    double Y = k * (P[0] * p->U[0] + P[1] * p->U[1] + P[2] * p->U[2]) * 0.5;
    out->x = (float)(p->cx + X * p->scale);
    out->y = (float)(p->cy - Y * p->scale);
    return true;
}

static bool on_screen(Vector2 s, float pad) {
    return s.x > -pad && s.y > -pad &&
           s.x < GetScreenWidth() + pad && s.y < GetScreenHeight() + pad;
}

static Color bv_color(float bv) {
    // Rough B-V to display tint.
    if (bv < 0.0f)  return (Color){ 170, 191, 255, 255 };
    if (bv < 0.3f)  return (Color){ 210, 220, 255, 255 };
    if (bv < 0.6f)  return (Color){ 248, 247, 255, 255 };
    if (bv < 1.0f)  return (Color){ 255, 244, 214, 255 };
    if (bv < 1.5f)  return (Color){ 255, 221, 180, 255 };
    return (Color){ 255, 189, 150, 255 };
}

static Color sky_color(double sun_alt, int bortle) {
    // Night floor lifts a touch with light pollution.
    Color night = { (unsigned char)(6 + bortle * 2),
                    (unsigned char)(8 + bortle * 2),
                    (unsigned char)(16 + bortle * 2), 255 };
    if (sun_alt <= -18.0) return night;
    Color day = { 120, 170, 230, 255 };
    Color dusk = { 40, 40, 80, 255 };
    if (sun_alt >= 0.0) return day;
    if (sun_alt > -6.0) { // civil: day -> dusk
        float t = (float)(-sun_alt / 6.0);
        return (Color){ (unsigned char)(day.r + t * (dusk.r - day.r)),
                        (unsigned char)(day.g + t * (dusk.g - day.g)),
                        (unsigned char)(day.b + t * (dusk.b - day.b)), 255 };
    }
    float t = (float)((-sun_alt - 6.0) / 12.0); // nautical+astro: dusk -> night
    return (Color){ (unsigned char)(dusk.r + t * (night.r - dusk.r)),
                    (unsigned char)(dusk.g + t * (night.g - dusk.g)),
                    (unsigned char)(dusk.b + t * (night.b - dusk.b)), 255 };
}

void chart_init(ChartView *v) {
    v->center_az = 180.0;  // face south
    v->center_alt = 35.0;
    v->scale = 500.0;
    v->hide_hud = false;
    v->show_conlines = true;
    v->show_labels = true;
    v->show_dsos = true;
    v->dragging = false;
}

// Inverse stereographic: screen point -> az/alt. Mirrors proj_point's math.
static void unproject(const Proj *p, Vector2 s, double *az, double *alt) {
    double X = (s.x - p->cx) / p->scale;
    double Y = (p->cy - s.y) / p->scale;
    double rho = sqrt(X * X + Y * Y);
    double P[3];
    if (rho < 1e-9) {
        P[0] = p->C[0]; P[1] = p->C[1]; P[2] = p->C[2];
    } else {
        double c = 2.0 * atan(rho);          // proj_point stores tan(theta/2)
        double sc_ = sin(c) / rho, cc = cos(c);
        for (int i = 0; i < 3; i++)
            P[i] = cc * p->C[i] + sc_ * (X * p->R[i] + Y * p->U[i]);
    }
    *alt = asin(P[2] > 1 ? 1 : (P[2] < -1 ? -1 : P[2])) / D2R;
    *az = fmod(atan2(P[1], P[0]) / D2R + 360.0, 360.0);
}

void chart_handle_input(ChartView *v, Mount *mnt, const Config *cfg, double jd,
                        unsigned owned_acc) {
    // push the tube (coarse, like grabbing the scope)
    double push = 25.0 * GetFrameTime();
    if (IsKeyDown(KEY_A)) mount_nudge(mnt, -push, 0);
    if (IsKeyDown(KEY_D)) mount_nudge(mnt, push, 0);
    if (IsKeyDown(KEY_W)) mount_nudge(mnt, 0, push);
    if (IsKeyDown(KEY_S)) mount_nudge(mnt, 0, -push);
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        Proj p;
        proj_setup(&p, v, cfg, jd);
        double az, alt;
        unproject(&p, GetMousePosition(), &az, &alt);
        if (alt > -5.0)
            mount_reddot_point(mnt, az, alt,
                               cfg->reddot_error_deg * ((owned_acc & 16u) ? 0.5 : 1.0),
                               (unsigned)(jd * 86400.0));
    }

    float wheel = GetMouseWheelMove();
    if (wheel != 0) {
        v->scale *= pow(1.15, wheel);
        if (v->scale < 220) v->scale = 220;
        if (v->scale > 40000) v->scale = 40000;
    }
    // Don't pan while the pointer is on the bottom button bar.
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
        GetMousePosition().y < GetScreenHeight() - 52) {
        Vector2 d = GetMouseDelta();
        double degpx = (1.0 / v->scale) / D2R;
        v->center_az -= d.x * degpx / cos(v->center_alt * D2R > 1.4 ? 1.4 : v->center_alt * D2R);
        v->center_alt += d.y * degpx;
    }
    double pan = 60.0 * GetFrameTime() * (500.0 / v->scale) * 4.0;
    if (IsKeyDown(KEY_LEFT))  v->center_az -= pan;
    if (IsKeyDown(KEY_RIGHT)) v->center_az += pan;
    if (IsKeyDown(KEY_UP))    v->center_alt += pan;
    if (IsKeyDown(KEY_DOWN))  v->center_alt -= pan;
    if (v->center_alt > 89.5) v->center_alt = 89.5;
    if (v->center_alt < -20.0) v->center_alt = -20.0;
    v->center_az = fmod(v->center_az + 360.0, 360.0);
    // Display toggles are UI buttons (chart_draw_toggles) — letter keys would
    // collide with WASD scope pushing (D once doubled as the DSO toggle and
    // made markers flicker while slewing).
}

// Three small toggle buttons; call inside the drawing pass wherever fits.
void chart_draw_toggles(ChartView *v, float x, float y) {
    if (ui_button((Rectangle){ x, y, 56, 26 },
                  v->show_conlines ? "[lines]" : "lines"))
        v->show_conlines = !v->show_conlines;
    if (ui_button((Rectangle){ x + 60, y, 56, 26 },
                  v->show_labels ? "[labels]" : "labels"))
        v->show_labels = !v->show_labels;
    if (ui_button((Rectangle){ x + 120, y, 56, 26 },
                  v->show_dsos ? "[DSOs]" : "DSOs"))
        v->show_dsos = !v->show_dsos;
}

// Permissive projection for ground fill: the normal cull (cosc < -0.3) leaves
// the deep below-horizon region uncovered at full zoom-out. Distortion doesn't
// matter for a fill, so allow almost the whole sphere and clamp the blowup.
static bool proj_ground_pt(const Proj *p, const double P[3], Vector2 *out) {
    double cosc = P[0] * p->C[0] + P[1] * p->C[1] + P[2] * p->C[2];
    if (cosc < -0.95) return false;
    double k = 2.0 / (1.0 + cosc);
    if (k > 60.0) k = 60.0;
    double X = k * (P[0] * p->R[0] + P[1] * p->R[1] + P[2] * p->R[2]) * 0.5;
    double Y = k * (P[0] * p->U[0] + P[1] * p->U[1] + P[2] * p->U[2]) * 0.5;
    out->x = (float)(p->cx + X * p->scale);
    out->y = (float)(p->cy - Y * p->scale);
    return true;
}

static void draw_ground(const Proj *p) {
    Color ground = { 18, 26, 16, 255 };
    Color hline = { 70, 90, 70, 255 };
    // Winding flips with view orientation, so disable backface culling here.
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    // Bands from the horizon to near the nadir, then a cap fan at the nadir,
    // so the ground covers everything below the horizon at any zoom.
    static const double band_alt[] = { 0.0, -20.0, -45.0, -75.0 };
    for (int b = 0; b < 3; b++) {
        Vector2 strip[184];
        int n = 0;
        Vector2 prev_h;
        bool prev_ok = false;
        for (int az = 0; az <= 360; az += 4) {
            double h[3], g[3];
            horiz_vec(az, band_alt[b], h);
            horiz_vec(az, band_alt[b + 1], g);
            Vector2 sh, sg;
            bool ok = proj_ground_pt(p, h, &sh) && proj_ground_pt(p, g, &sg);
            if (ok && n < 182) {
                strip[n++] = sg;
                strip[n++] = sh;
            } else if (n > 2) {
                DrawTriangleStrip(strip, n, ground);
                n = 0;
            }
            if (b == 0 && ok && prev_ok) DrawLineEx(prev_h, sh, 2.0f, hline);
            prev_h = sh;
            prev_ok = ok;
        }
        if (n > 2) DrawTriangleStrip(strip, n, ground);
    }
    double nadir[3] = { 0, 0, -1 };
    Vector2 sn;
    if (proj_ground_pt(p, nadir, &sn)) {
        Vector2 prev;
        bool prev_ok = false;
        for (int az = 0; az <= 360; az += 4) {
            double g[3];
            horiz_vec(az, -75.0, g);
            Vector2 sg;
            bool ok = proj_ground_pt(p, g, &sg);
            if (ok && prev_ok) {
                DrawTriangle(sn, prev, sg, ground);
                DrawTriangle(sn, sg, prev, ground);
            }
            prev = sg;
            prev_ok = ok;
        }
    }
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    const char *names[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    for (int i = 0; i < 8; i++) {
        double hp[3];
        horiz_vec(i * 45.0, 1.5, hp);
        Vector2 s;
        if (proj_point(p, hp, &s) && on_screen(s, 0))
            DrawText(names[i], (int)s.x - 6, (int)s.y - 10, 20, (Color){ 140, 170, 140, 255 });
    }
}

// Scope aim indicator: the eyepiece's true FOV plus the 4-deg red-dot ring.
static void draw_scope_marker(const Proj *p, const Mount *mnt, const Optics *o) {
    double aim[3];
    horiz_vec(mnt->aim_az, mnt->aim_alt, aim);
    Vector2 sc;
    if (!proj_point(p, aim, &sc)) return;
    Color rc = { 220, 70, 60, 200 };
    float r_fov = (float)(o->tfov_deg * 0.5 * D2R * p->scale);
    float r_dot = (float)(2.0 * D2R * p->scale);
    if (r_fov < 3) r_fov = 3;
    DrawCircleLines((int)sc.x, (int)sc.y, r_fov, rc);
    DrawCircleLines((int)sc.x, (int)sc.y, r_dot, (Color){ 220, 70, 60, 90 });
    DrawLine((int)sc.x - (int)r_dot - 6, (int)sc.y, (int)sc.x - (int)r_fov - 2, (int)sc.y, rc);
    DrawLine((int)sc.x + (int)r_fov + 2, (int)sc.y, (int)sc.x + (int)r_dot + 6, (int)sc.y, rc);
}

void chart_draw(const ChartView *v, const Catalog *cat, const Config *cfg,
                double jd, const Mount *mnt, const Optics *optics,
                const bool *learned, const Journal *jr, int atlas) {
    Proj p;
    proj_setup(&p, v, cfg, jd);

    double sun_ra, sun_dec;
    astro_sun_radec(jd, &sun_ra, &sun_dec);
    float sunv[3];
    astro_radec_to_vec(sun_ra, sun_dec, sunv);
    double sun_h[3];
    eq_to_horiz(&p, sunv, sun_h);
    double sun_alt = asin(sun_h[2] < -1 ? -1 : (sun_h[2] > 1 ? 1 : sun_h[2])) / D2R;

    ClearBackground(sky_color(sun_alt, cfg->home_bortle));

    // Naked-eye limiting magnitude washes out with twilight: ~6.5 in full dark
    // down to -1 (only Venus/Sirius class) in daylight. M2 refines this model.
    float limit_mag;
    if (sun_alt <= -18.0) limit_mag = 6.7f;
    else if (sun_alt >= 0.0) limit_mag = -1.0f;
    else limit_mag = -1.0f + (float)(-sun_alt / 18.0) * 7.7f;

    float zf = (float)pow(v->scale / 500.0, 0.35);

    // constellation lines
    if (v->show_conlines) {
        Color lc = { 60, 90, 130, 180 };
        for (int i = 0; i < cat->nsegs; i++) {
            // you haven't drawn this one yet — its figure stays a mystery
            if (learned && cat->segs[i].con_idx >= 0 &&
                cat->segs[i].con_idx < 128 && !learned[cat->segs[i].con_idx])
                continue;
            double h1[3], h2[3];
            eq_to_horiz(&p, cat->segs[i].v1, h1);
            eq_to_horiz(&p, cat->segs[i].v2, h2);
            if (h1[2] < -0.1 && h2[2] < -0.1) continue;
            Vector2 a, b;
            if (proj_point(&p, h1, &a) && proj_point(&p, h2, &b) &&
                (on_screen(a, 100) || on_screen(b, 100)))
                DrawLineV(a, b, lc);
        }
    }

    // stars (catalog is sorted by magnitude: stop at the current limit)
    for (int i = 0; i < cat->nstars; i++) {
        const Star *s = &cat->stars[i];
        if (s->mag > limit_mag) break;
        double h[3];
        eq_to_horiz(&p, s->v, h);
        if (h[2] < -0.05) continue;
        Vector2 sc;
        if (!proj_point(&p, h, &sc) || !on_screen(sc, 8)) continue;
        float r = (6.8f - s->mag) * 0.42f * zf;
        if (r < 0.6f) r = 0.6f;
        Color c = bv_color(s->bv);
        float fade = limit_mag - s->mag; // soften stars near the limit
        if (fade < 1.0f) c.a = (unsigned char)(90 + fade * 165);
        if (s->mag < 1.5f)
            DrawCircleV(sc, r * 1.9f, (Color){ c.r, c.g, c.b, 40 });
        DrawCircleV(sc, r, c);
        if (v->show_labels && s->name[0] && (s->mag < 0.8f || v->scale > 900))
            DrawText(s->name, (int)sc.x + 6, (int)sc.y + 4, 10,
                     (Color){ 150, 160, 190, 200 });
    }

    // DSO markers
    if (v->show_dsos && v->scale > 350) {
        Color dc = { 200, 160, 90, 200 };
        for (int i = 0; i < cat->ndsos; i++) {
            const Dso *d = &cat->dsos[i];
            if (jr) { // release gating: your atlas + your logbook
                bool known = journal_ever_logged(jr, d->id) || atlas >= 2 ||
                             (atlas >= 1 && d->mag <= 7.5f);
                if (!known) continue;
            }
            double h[3];
            eq_to_horiz(&p, d->v, h);
            if (h[2] < -0.02) continue;
            Vector2 sc;
            if (!proj_point(&p, h, &sc) || !on_screen(sc, 10)) continue;
            float r = 3.0f * zf;
            if (!strcmp(d->type, "GC")) {
                DrawCircleLinesV(sc, r, dc);
                DrawLineV((Vector2){ sc.x - r, sc.y }, (Vector2){ sc.x + r, sc.y }, dc);
                DrawLineV((Vector2){ sc.x, sc.y - r }, (Vector2){ sc.x, sc.y + r }, dc);
            } else if (!strcmp(d->type, "OC")) {
                DrawCircleLinesV(sc, r, dc);
            } else if (!strcmp(d->type, "GAL")) {
                DrawEllipseLines((int)sc.x, (int)sc.y, r * 1.5f, r * 0.7f, dc);
            } else { // nebulae & rest: square
                DrawRectangleLines((int)(sc.x - r), (int)(sc.y - r),
                                   (int)(2 * r), (int)(2 * r), dc);
            }
            if (v->show_labels && v->scale > 700)
                DrawText(d->id, (int)sc.x + 6, (int)sc.y - 12, 10, dc);
        }
    }

    // constellation names
    if (v->show_labels && v->show_conlines && v->scale < 1400) {
        for (int i = 0; i < cat->ncons; i++) {
            if (learned && !learned[i]) continue;
            double h[3];
            eq_to_horiz(&p, cat->cons[i].v, h);
            if (h[2] < 0.05) continue;
            Vector2 sc;
            if (proj_point(&p, h, &sc) && on_screen(sc, 0))
                DrawText(cat->cons[i].name, (int)sc.x - 20, (int)sc.y, 12,
                         (Color){ 90, 110, 150, 160 });
        }
    }

    // solar system: sun disk, moon disk, planet dots
    {
        if (sun_alt > -1.0) {
            Vector2 ssc;
            if (proj_point(&p, sun_h, &ssc) && on_screen(ssc, 40)) {
                float sr = (float)(0.267 * D2R * v->scale);
                if (sr < 5) sr = 5;
                DrawCircleV(ssc, sr * 2.2f, (Color){ 255, 240, 200, 60 });
                DrawCircleV(ssc, sr, (Color){ 255, 250, 235, 255 });
            }
        }
        const SolarBody *sol = solarsys_get(jd);
        for (int i = 0; i < SOLAR_NBODIES; i++) {
            double h[3];
            eq_to_horiz(&p, sol[i].v, h);
            if (h[2] < -0.02) continue;
            Vector2 sc;
            if (!proj_point(&p, h, &sc) || !on_screen(sc, 20)) continue;
            if (sol[i].is_moon) {
                float mr = (float)(sol[i].angsize_arcsec / 3600.0 * D2R * 0.5 * v->scale);
                if (mr < 4) mr = 4;
                unsigned char lum = (unsigned char)(120 + sol[i].illum * 135);
                DrawCircleV(sc, mr, (Color){ lum, lum, (unsigned char)(lum * 0.94f), 255 });
                if (v->show_labels)
                    DrawText("Moon", (int)sc.x + (int)mr + 4, (int)sc.y - 5, 10,
                             (Color){ 200, 200, 190, 220 });
            } else {
                if (sol[i].mag > limit_mag + 1.5f) continue;
                static const Color PCOL[7] = {
                    { 200, 200, 200, 255 }, { 250, 248, 235, 255 }, { 235, 140, 90, 255 },
                    { 250, 235, 205, 255 }, { 245, 230, 180, 255 }, { 180, 225, 225, 255 },
                    { 150, 185, 255, 255 },
                };
                float r = (6.8f - sol[i].mag) * 0.42f * zf;
                if (r < 1.5f) r = 1.5f;
                if (r > 7) r = 7;
                Color c = PCOL[i - 1];
                DrawCircleV(sc, r * 1.9f, (Color){ c.r, c.g, c.b, 45 });
                DrawCircleV(sc, r, c);
                if (v->show_labels && (v->scale > 700 || sol[i].mag < 1.0f))
                    DrawText(sol[i].name, (int)sc.x + 6, (int)sc.y + 4, 10,
                             (Color){ 190, 185, 170, 220 });
            }
        }
    }

    draw_ground(&p);

    if (mnt && optics) draw_scope_marker(&p, mnt, optics);

    // HUD
    if (v->hide_hud) return;
    int y, mo, d, hh, mi, ss;
    const char *tzl = "LT";
    double off = astro_local_offset_hours(jd, cfg->longitude, &tzl);
    astro_jd_to_civil(jd + off / 24.0, &y, &mo, &d, &hh, &mi, &ss);
    double lst = astro_lst_deg(jd, cfg->longitude);
    char buf[160];
    snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d %s   LST %05.1f   Bortle %d",
             y, mo, d, hh, mi, tzl, lst, cfg->home_bortle);
    DrawRectangle(8, 8, MeasureText(buf, 20) + 16, 28, (Color){ 0, 0, 0, 120 });
    DrawText(buf, 16, 12, 20, RAYWHITE);
}

bool chart_project(const ChartView *v, const Config *cfg, double jd,
                   const float vec[3], Vector2 *out) {
    Proj p;
    proj_setup(&p, v, cfg, jd);
    double h[3];
    eq_to_horiz(&p, vec, h);
    if (h[2] < 0.03) return false;
    return proj_point(&p, h, out) && on_screen(*out, 0);
}

bool chart_screen_to_j2000(const ChartView *v, const Config *cfg, double jd,
                           Vector2 screen, float out[3]) {
    Proj p;
    proj_setup(&p, v, cfg, jd);
    double az, alt;
    unproject(&p, screen, &az, &alt);
    if (alt < -2.0) return false;
    double h[3];
    horiz_vec(az, alt, h);
    for (int i = 0; i < 3; i++)
        out[i] = (float)(h[0] * p.n[i] + h[1] * p.e[i] + h[2] * p.z[i]);
    return true;
}
