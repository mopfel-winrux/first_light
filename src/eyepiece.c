#include "eyepiece.h"
#include "astro.h"
#include "raylib.h"
#include "ui.h"
#include "solarsys.h"
#include "events.h"
#include "audio.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define D2R (3.14159265358979323846 / 180.0)
#define RAIL_W 250

typedef struct {
    double n[3], e[3], z[3];
    double C[3], R[3], U[3];
    double cx, cy, scale; // px per radian
} EpProj;

static void horiz_vec(double az_deg, double alt_deg, double out[3]) {
    double az = az_deg * D2R, alt = alt_deg * D2R;
    out[0] = cos(alt) * cos(az);
    out[1] = cos(alt) * sin(az);
    out[2] = sin(alt);
}

static void ep_proj_setup(EpProj *p, const Config *cfg, const Mount *m,
                          const Optics *o, double jd, double cx, double cy,
                          double radius_px) {
    astro_sky_frame(jd, cfg->longitude, cfg->latitude, p->n, p->e, p->z);
    horiz_vec(m->aim_az, m->aim_alt, p->C);
    double az = m->aim_az * D2R, alt = m->aim_alt * D2R;
    p->R[0] = -sin(az); p->R[1] = cos(az); p->R[2] = 0;
    p->U[0] = -sin(alt) * cos(az); p->U[1] = -sin(alt) * sin(az); p->U[2] = cos(alt);
    if (o->flip_x) { p->R[0] = -p->R[0]; p->R[1] = -p->R[1]; p->R[2] = -p->R[2]; }
    if (o->flip_y) { p->U[0] = -p->U[0]; p->U[1] = -p->U[1]; p->U[2] = -p->U[2]; }
    p->cx = cx; p->cy = cy;
    p->scale = radius_px / (o->tfov_deg * 0.5 * D2R);
}

static bool ep_project(const EpProj *p, const float v[3], Vector2 *out) {
    double P[3] = {
        v[0] * p->n[0] + v[1] * p->n[1] + v[2] * p->n[2],
        v[0] * p->e[0] + v[1] * p->e[1] + v[2] * p->e[2],
        v[0] * p->z[0] + v[1] * p->z[1] + v[2] * p->z[2],
    };
    double cosc = P[0] * p->C[0] + P[1] * p->C[1] + P[2] * p->C[2];
    if (cosc < 0.5) return false; // gnomonic valid & fields are small
    double X = (P[0] * p->R[0] + P[1] * p->R[1] + P[2] * p->R[2]) / cosc;
    double Y = (P[0] * p->U[0] + P[1] * p->U[1] + P[2] * p->U[2]) / cosc;
    out->x = (float)(p->cx + X * p->scale);
    out->y = (float)(p->cy - Y * p->scale);
    return true;
}

static Color bv_color(float bv) {
    if (bv < 0.0f)  return (Color){ 180, 198, 255, 255 };
    if (bv < 0.3f)  return (Color){ 215, 224, 255, 255 };
    if (bv < 0.6f)  return (Color){ 248, 247, 255, 255 };
    if (bv < 1.0f)  return (Color){ 255, 244, 214, 255 };
    if (bv < 1.5f)  return (Color){ 255, 221, 180, 255 };
    return (Color){ 255, 189, 150, 255 };
}

static unsigned hashstr(const char *s) {
    unsigned h = 2166136261u;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

static float frand(unsigned *st) {
    *st = *st * 1664525u + 1013904223u;
    return (*st >> 8 & 0xFFFFFF) / 16777216.0f;
}

void eyepiece_init(EyepieceState *e, unsigned seed) {
    (void)seed;
    e->focus_pos = 0.5f;
    e->focus_sharp = 0.5f; // first light is sharp; swaps require refocusing
    e->wobble_t = 0;
    e->quiz_open = false;
    e->quiz_dso = NULL;
}

void eyepiece_on_swap(EyepieceState *e, unsigned seed) {
    // Proper avalanche hash: consecutive (scope, eyepiece) seeds must land far
    // apart, or every eyepiece ends up accidentally parfocal. Deterministic:
    // the same combo always focuses at the same knob position (learnable).
    seed ^= seed >> 16; seed *= 0x7feb352du;
    seed ^= seed >> 15; seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    e->focus_sharp = 0.15f + (seed >> 8 & 0xFFFF) / 65535.0f * 0.7f;
}

// Shared soft-glow sprite: a radial gradient stretched per object. Flat
// ellipses band visibly on big targets; a texture is smooth at any size.
static Texture2D glow_tex;

static void ensure_glow_tex(void) {
    if (glow_tex.id != 0) return;
    Image img = GenImageGradientRadial(256, 256, 0.1f, WHITE, BLANK);
    glow_tex = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(glow_tex, TEXTURE_FILTER_BILINEAR);
}

static void draw_glow(Vector2 c, float rx, float ry, Color tint) {
    Rectangle src = { 0, 0, (float)glow_tex.width, (float)glow_tex.height };
    Rectangle dst = { c.x, c.y, rx * 2.0f, ry * 2.0f };
    DrawTexturePro(glow_tex, src, dst, (Vector2){ rx, ry }, 0, tint);
}

// Screen-space direction of sky-north/east at a body (handles all flips).
static void ep_local_dirs(const EpProj *p, double ra, double dec,
                          Vector2 at, Vector2 *north, Vector2 *east) {
    float vn[3], ve[3];
    astro_radec_to_vec(ra, dec + 0.2, vn);
    astro_radec_to_vec(ra + 0.2 / cos(dec * D2R > 1.5 ? 1.5 : dec * D2R), dec, ve);
    Vector2 pn, pe;
    if (ep_project(p, vn, &pn)) {
        float dx = pn.x - at.x, dy = pn.y - at.y;
        float l = sqrtf(dx * dx + dy * dy);
        if (l > 1e-3f) { north->x = dx / l; north->y = dy / l; }
        else { north->x = 0; north->y = -1; }
    } else { north->x = 0; north->y = -1; }
    if (ep_project(p, ve, &pe)) {
        float dx = pe.x - at.x, dy = pe.y - at.y;
        float l = sqrtf(dx * dx + dy * dy);
        if (l > 1e-3f) { east->x = dx / l; east->y = dy / l; }
        else { east->x = -1; east->y = 0; }
    } else { east->x = -1; east->y = 0; }
}

// Phase-correct disk: strip between the sunward limb arc and the terminator
// ellipse. sundir points toward the bright limb on screen.
static void ep_draw_phase_disk(Vector2 c, float R, Vector2 sundir, float illum,
                               Color lit, Color dark) {
    DrawCircleV(c, R, dark);
    Vector2 u = sundir;
    Vector2 w = { -u.y, u.x };
    float s = -(2.0f * illum - 1.0f); // terminator semi-axis (signed)
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    Vector2 strip[66];
    int n = 0;
    for (int i = 0; i <= 16; i++) {
        float t = (-90.0f + 180.0f * i / 16.0f) * 0.0174533f;
        float ct = cosf(t), st = sinf(t);
        strip[n++] = (Vector2){ c.x + R * (ct * u.x + st * w.x),
                                c.y + R * (ct * u.y + st * w.y) };
        strip[n++] = (Vector2){ c.x + R * (s * ct * u.x + st * w.x),
                                c.y + R * (s * ct * u.y + st * w.y) };
    }
    DrawTriangleStrip(strip, n, lit);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
}

// Smooth averted-vision gain (magnitudes) for a gaze offset, mapped through
// the eyepiece's APPARENT field: rod sensitivity is zero (slightly negative)
// at the fovea, peaks ~12 deg off-axis, and declines gently beyond — so a
// wide-AFOV eyepiece literally gives you more retina to avert onto.
static float averted_gain(float gd_px, float Rpx, float afov_deg, float peak) {
    float theta = gd_px / Rpx * afov_deg * 0.5f; // apparent deg off gaze
    float g;
    if (theta < 12.0f) {
        float t = theta / 12.0f;
        g = peak * t * t * (3 - 2 * t);          // smooth rise to the rod peak
    } else {
        float fall = 1.0f - 0.4f * (theta - 12.0f) / 33.0f;
        if (fall < 0.55f) fall = 0.55f;
        g = peak * fall;                          // gentle decline to the edge
    }
    if (theta < 2.5f) {                           // rod-free fovea dip
        float t = theta / 2.5f;
        g -= 0.15f * (1 - t * t * (3 - 2 * t));
    }
    return g;
}

// The Moon with its surface: maria, craters with terminator shadows,
// mountains, rilles, ray systems. e/n are screen dirs of lunar east/north.
// Returns nothing; logging candidacy is handled by the caller per feature.
static void ep_draw_moon_surface(Vector2 c, float R, Vector2 e, Vector2 n,
                                 double subsolar_lon, float illum) {
    int nf;
    const LunarFeature *lf = solarsys_features(&nf);
    for (int i = 0; i < nf; i++) {
        float la = lf[i].lat * 0.0174533f, lo = lf[i].lon * 0.0174533f;
        if (cosf(la) * cosf(lo) < 0.05f) continue; // far side / on the limb
        float ang = acosf(cosf(la) * cosf(lo - (float)(subsolar_lon * 0.0174533)));
        bool lit = ang < 1.53f; // ~88 deg
        if (!lit) continue;
        float fx = sinf(lo) * cosf(la), fy = sinf(la);
        Vector2 fp = { c.x + (e.x * fx + n.x * fy) * R,
                       c.y + (e.y * fx + n.y * fy) * R };
        float rpx = lf[i].size_km * 0.5f / 1737.4f * R;
        // keep patches inside the lunar limb
        float from_c = sqrtf((fp.x - c.x) * (fp.x - c.x) + (fp.y - c.y) * (fp.y - c.y));
        float max_r = R - from_c - 1;
        bool at_term = fabsf(ang - 1.5708f) < 0.31f; // within ~18 deg
        switch (lf[i].type) {
            case LF_MARE: {
                float mr = rpx * 0.85f;
                if (mr > max_r) mr = max_r;
                if (mr > 2)
                    DrawCircleV(fp, mr, (Color){ 108, 108, 104, 95 });
                break;
            }
            case LF_CRATER:
                if (rpx < 1.2f || rpx > max_r) break;
                if (at_term) {
                    DrawCircleV(fp, rpx, (Color){ 208, 205, 194, 255 });
                    // shadow filling the floor from the anti-sun side
                    float sa = atan2f(-(e.y), -(e.x)) * 57.2958f;
                    if (subsolar_lon < 0) sa += 180.0f;
                    DrawCircleSector(fp, rpx * 0.86f, sa - 90, sa + 90, 12,
                                     (Color){ 42, 40, 38, 210 });
                    DrawCircleLines((int)fp.x, (int)fp.y, rpx, (Color){ 120, 118, 112, 255 });
                } else {
                    DrawCircleLines((int)fp.x, (int)fp.y, rpx, (Color){ 155, 152, 144, 160 });
                }
                break;
            case LF_MTN: {
                if (rpx < 2) break;
                unsigned sd = 77;
                for (int k = 0; k < 6; k++) {
                    float t = (k - 2.5f) / 2.5f;
                    Vector2 pk = { fp.x + n.x * t * rpx + e.x * t * t * rpx * 0.3f,
                                   fp.y + n.y * t * rpx + e.y * t * t * rpx * 0.3f };
                    sd = sd * 1664525u + 1013904223u;
                    float pr2 = 1.0f + (sd >> 8 & 0xFF) / 255.0f * 1.5f;
                    DrawCircleV(pk, pr2, at_term ? (Color){ 245, 243, 235, 255 }
                                                 : (Color){ 180, 178, 170, 170 });
                    if (at_term)
                        DrawCircleV((Vector2){ pk.x - e.x * 2.5f, pk.y - e.y * 2.5f },
                                    pr2, (Color){ 45, 43, 40, 170 });
                }
                break;
            }
            case LF_RILLE:
                if (rpx < 3 || !at_term) break;
                DrawLineEx((Vector2){ fp.x - e.x * rpx, fp.y - e.y * rpx },
                           (Vector2){ fp.x + e.x * rpx, fp.y + e.y * rpx },
                           1.5f, (Color){ 60, 58, 55, 200 });
                break;
            case LF_RAY:
                if (illum < 0.9f || rpx < 4) break;
                for (int k = 0; k < 7; k++) {
                    float a2 = k * 0.897f + 0.4f;
                    Vector2 dir2 = { cosf(a2), sinf(a2) };
                    DrawLineEx(fp, (Vector2){ fp.x + dir2.x * rpx, fp.y + dir2.y * rpx },
                               1.2f, (Color){ 240, 240, 234, 42 });
                }
                break;
        }
    }
}

static const char *ep_type_name(const char *t) {
    if (!strcmp(t, "GAL")) return "galaxy";
    if (!strcmp(t, "GC"))  return "globular cluster";
    if (!strcmp(t, "OC"))  return "open cluster";
    if (!strcmp(t, "PN"))  return "planetary nebula";
    if (!strcmp(t, "EN"))  return "emission nebula";
    if (!strcmp(t, "RN"))  return "reflection nebula";
    if (!strcmp(t, "SNR")) return "supernova remnant";
    if (!strcmp(t, "COM")) return "comet";
    return "deep-sky object";
}

// nearest constellation by figure lines (cheap enough, but cached per target)
static int ep_nearest_con(const Catalog *cat, const Dso *d) {
    static const Dso *cache_for = NULL;
    static int cache_ci = -1;
    if (d == cache_for) return cache_ci;
    float bd = 1e9f;
    char code[4] = "";
    for (int i = 0; i < cat->nsegs; i++) {
        const float *a = cat->segs[i].v1, *b = cat->segs[i].v2;
        float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        float apv[3] = { d->v[0] - a[0], d->v[1] - a[1], d->v[2] - a[2] };
        float den = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
        float t = den > 1e-12f
                      ? (apv[0] * ab[0] + apv[1] * ab[1] + apv[2] * ab[2]) / den : 0;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        float cx2 = a[0] + t * ab[0] - d->v[0];
        float cy2 = a[1] + t * ab[1] - d->v[1];
        float cz2 = a[2] + t * ab[2] - d->v[2];
        float dist = cx2 * cx2 + cy2 * cy2 + cz2 * cz2;
        if (dist < bd) { bd = dist; memcpy(code, cat->segs[i].con, 4); }
    }
    cache_for = d;
    cache_ci = -1;
    for (int i = 0; i < cat->ncons; i++)
        if (!strcmp(cat->cons[i].con, code)) { cache_ci = i; break; }
    return cache_ci;
}

// Assemble the detail-spotting quiz for a DSO: which claims about the view
// are actually true with THIS gear under THIS sky? Uses the same conditions
// the renderer uses, so every "real" detail is genuinely on screen.
static int build_quiz(EyepieceState *e, const Dso *d, float ap_mm, float mag,
                      float bortle, float vis, FilterId filt) {
    const char *real[4];
    int nreal = 0;
    bool gal = !strcmp(d->type, "GAL"), gc = !strcmp(d->type, "GC");
    bool oc = !strcmp(d->type, "OC");
    bool neb = !strcmp(d->type, "PN") || !strcmp(d->type, "EN") ||
               !strcmp(d->type, "SNR");
    if (gc && ap_mm >= 150) real[nreal++] = "edges resolve into stars";
    if ((gc || gal) && vis > 1.2f) real[nreal++] = "brighter toward the core";
    if (gal && d->maj > d->min * 1.4f) real[nreal++] = "clearly elongated";
    if (oc) real[nreal++] = "resolves into individual stars";
    if (neb && vis > 2 && nreal < 4) real[nreal++] = "faint green-gray tint";
    if ((!strcmp(d->id, "M31") || !strcmp(d->id, "M104") ||
         !strcmp(d->id, "M64")) && ap_mm >= 150 && nreal < 4)
        real[nreal++] = "a dark dust lane";
    if (!strcmp(d->id, "M57") && nreal < 4) real[nreal++] = "a ring with a dark center";
    if (!strcmp(d->id, "M27") && nreal < 4) real[nreal++] = "a two-lobed shape";
    if (!strcmp(d->id, "M51") && nreal < 4) real[nreal++] = "a companion glow";
    if (!strcmp(d->id, "M42") && mag > 40 && nreal < 4)
        real[nreal++] = "a tight clump of stars inside";
    if (nreal < 2) return 0;
    if (nreal > 3) nreal = 3;

    const char *decoys[7] = {
        "obvious spiral arms", "a dark dust lane", "a bright central star",
        "a strong reddish tint", "twin cores", "it pulses in brightness",
        "a straight dark rift",
    };
    unsigned seed = hashstr(d->id) ^ 0x5157u;
    e->quiz_n = 0;
    for (int i = 0; i < nreal; i++) {
        snprintf(e->quiz_label[e->quiz_n], 40, "%s", real[i]);
        e->quiz_real[e->quiz_n] = true;
        e->quiz_n++;
    }
    while (e->quiz_n < 5) {
        const char *cand = decoys[(seed = seed * 1664525u + 1013904223u) % 7];
        bool dup = false;
        for (int i = 0; i < e->quiz_n; i++)
            if (!strcmp(e->quiz_label[i], cand)) dup = true;
        if (dup) continue;
        snprintf(e->quiz_label[e->quiz_n], 40, "%s", cand);
        e->quiz_real[e->quiz_n] = false;
        e->quiz_n++;
    }
    // seeded shuffle so reals aren't always on top
    for (int i = e->quiz_n - 1; i > 0; i--) {
        int j2 = (int)((seed = seed * 1664525u + 1013904223u) % (unsigned)(i + 1));
        char tmp[40];
        memcpy(tmp, e->quiz_label[i], 40);
        memcpy(e->quiz_label[i], e->quiz_label[j2], 40);
        memcpy(e->quiz_label[j2], tmp, 40);
        bool tb = e->quiz_real[i];
        e->quiz_real[i] = e->quiz_real[j2];
        e->quiz_real[j2] = tb;
    }
    memset(e->quiz_pick, 0, sizeof e->quiz_pick);
    return e->quiz_n;
}

// Picture-in-picture finder (red-dot / Telrad / 9x50 RACI): the missing rung
// between the chart and the eyepiece. Correct-image, aimed with the mount.
static void ep_draw_finder(const Catalog *cat, const Config *cfg,
                           const Mount *mnt, double jd, const SkyState *sky,
                           int kind) {
    float fR = 100, fx = 120, fy = 120;
    float half_deg = kind == 2 ? 2.5f : 6.0f;      // 9x50: 5-deg field
    float limit = sky_nelm(sky) + (kind == 2 ? 3.2f : 0.0f);
    EpProj p;
    astro_sky_frame(jd, cfg->longitude, cfg->latitude, p.n, p.e, p.z);
    horiz_vec(mnt->aim_az, mnt->aim_alt, p.C);
    double az = mnt->aim_az * D2R, alt = mnt->aim_alt * D2R;
    p.R[0] = -sin(az); p.R[1] = cos(az); p.R[2] = 0;
    p.U[0] = -sin(alt) * cos(az); p.U[1] = -sin(alt) * sin(az); p.U[2] = cos(alt);
    p.cx = fx; p.cy = fy;
    p.scale = fR / (half_deg * D2R);

    DrawCircleV((Vector2){ fx, fy }, fR + 3, (Color){ 30, 32, 38, 255 });
    DrawCircleV((Vector2){ fx, fy }, fR, (Color){ 10, 12, 17, 255 });
    for (int i = 0; i < cat->nstars; i++) {
        const Star *s = &cat->stars[i];
        if (s->mag > limit) break;
        Vector2 sc;
        if (!ep_project(&p, s->v, &sc)) continue;
        float ddx = sc.x - fx, ddy = sc.y - fy;
        if (ddx * ddx + ddy * ddy > fR * fR) continue;
        float r = (limit + 0.3f - s->mag) * (kind == 2 ? 0.28f : 0.4f);
        if (r < 0.6f) r = 0.6f;
        if (r > 3.2f) r = 3.2f;
        DrawCircleV(sc, r, (Color){ 225, 228, 236, 240 });
    }
    const SolarBody *sol = solarsys_get(jd);
    for (int i = 0; i < SOLAR_NBODIES; i++) {
        if (sol[i].mag > limit) continue;
        Vector2 sc;
        if (!ep_project(&p, sol[i].v, &sc)) continue;
        float ddx = sc.x - fx, ddy = sc.y - fy;
        if (ddx * ddx + ddy * ddy > fR * fR) continue;
        float r = sol[i].is_moon
                      ? sol[i].angsize_arcsec * 0.5f * (float)(p.scale / 206265.0)
                      : 2.6f;
        if (r < 2) r = 2;
        DrawCircleV(sc, r, (Color){ 235, 233, 222, 250 });
    }
    // reticle
    if (kind == 0) {
        DrawCircleV((Vector2){ fx, fy }, 2.5f, (Color){ 255, 70, 60, 230 });
    } else if (kind == 1) {
        for (int ring = 0; ring < 3; ring++) {
            float rr = (ring == 0 ? 0.25f : ring == 1 ? 1.0f : 2.0f) / half_deg * fR;
            DrawCircleLines((int)fx, (int)fy, rr, (Color){ 255, 70, 60, 200 });
        }
    } else {
        DrawLine((int)fx - (int)fR, (int)fy, (int)fx + (int)fR, (int)fy,
                 (Color){ 130, 60, 55, 200 });
        DrawLine((int)fx, (int)fy - (int)fR, (int)fx, (int)fy + (int)fR,
                 (Color){ 130, 60, 55, 200 });
    }
    DrawCircleLines((int)fx, (int)fy, fR, (Color){ 70, 74, 84, 255 });
    DrawText(kind == 0 ? "red-dot" : kind == 1 ? "Telrad" : "9x50 finder",
             (int)fx - 24, (int)(fy + fR) + 6, 10, (Color){ 140, 148, 165, 220 });
}

// Sky background SB -> a plausible eyepiece-field gray.
static Color bg_color(float sb) {
    float t = (22.5f - sb) / 6.0f; // 22.5 dark .. 16.5 bright
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return (Color){ (unsigned char)(4 + t * 60),
                    (unsigned char)(5 + t * 62),
                    (unsigned char)(8 + t * 66), 255 };
}

long eyepiece_frame(EyepieceState *e, const Catalog *cat, const Config *cfg,
                    const SkyState *sky, Mount *mnt, const Loadout *l,
                    Journal *jr, double jd, double sim_dt,
                    unsigned owned_eps, unsigned owned_filters, long rp_spent,
                    bool goto_available, unsigned owned_acc, EyepieceActions *act) {
    if (act) {
        act->select_ep = -1; act->select_filter = -1; act->to_chart = false;
        act->sync_clicked = false; act->logged = NULL; act->cycle_scope = 0;
    }
    ui_frame_start();
    ensure_glow_tex();
    Optics o = optics_derive(l, cfg->realistic_orientation);
    int W = GetScreenWidth(), H = GetScreenHeight();
    double cx = (W - RAIL_W) / 2.0, cy = H / 2.0;
    double Rpx = (cx < cy ? cx : cy) - 18.0;

    // ---- input (keyboard; the rail buttons below mirror all of it) ----
    double nudge = o.tfov_deg * 0.25 * GetFrameTime(); // quarter-field per second
    if (IsKeyDown(KEY_A)) mount_nudge(mnt, -nudge, 0);
    if (IsKeyDown(KEY_D)) mount_nudge(mnt, nudge, 0);
    if (IsKeyDown(KEY_W)) mount_nudge(mnt, 0, nudge);
    if (IsKeyDown(KEY_S)) mount_nudge(mnt, 0, -nudge);
    if (IsKeyDown(KEY_LEFT_BRACKET))  e->focus_pos -= 0.35f * GetFrameTime();
    if (IsKeyDown(KEY_RIGHT_BRACKET)) e->focus_pos += 0.35f * GetFrameTime();
    if (e->focus_pos < 0) e->focus_pos = 0;
    if (e->focus_pos > 1) e->focus_pos = 1;
    e->wobble_t += GetFrameTime();

    EpProj p;
    ep_proj_setup(&p, cfg, mnt, &o, jd, cx, cy, Rpx);

    float t_limit = sky_telescopic_limit(sky, l, &o);
    float bg_sb = sky_eyepiece_bg_sb(sky, l, &o);
    float star_loss = sky_filter_star_loss(l->filter);

    ClearBackground((Color){ 12, 12, 14, 255 });
    DrawCircle((int)cx, (int)cy, (float)Rpx, bg_color(bg_sb));

    Vector2 mouse = GetMousePosition();
    float gaze_d = sqrtf((mouse.x - (float)cx) * (mouse.x - (float)cx) +
                         (mouse.y - (float)cy) * (mouse.y - (float)cy));
    bool gaze_in = gaze_d < Rpx;

    // blur: seeing (arcsec -> px, grows with magnification) + defocus
    bool is_eye = l->scope->aperture_mm <= 7.5f; // naked eye: nothing to focus
    float seeing_px = (float)(sky->seeing_arcsec / 206265.0 * p.scale);
    float defocus = is_eye ? 0 : fabsf(e->focus_pos - e->focus_sharp);
    float defocus_px = defocus * defocus * 60.0f * (float)(Rpx / 300.0);
    float blur_px = seeing_px * 0.5f + defocus_px;
    // The dwell clocks only run while the view is actually focused: you can't
    // "observe" a blur. Seeing wobble doesn't count against you; the knob does.
    bool focused = defocus_px < 1.5f;

    // ---- DSOs (under the stars; clusters add their own stars) ----
    // Every qualifying object in the field accrues dwell simultaneously.
    journal_frame_begin(jr);
    for (int i = 0; i < cat->ndsos; i++) {
        const Dso *d = &cat->dsos[i];
        Vector2 sc;
        if (!ep_project(&p, d->v, &sc)) continue;
        float dx = sc.x - (float)cx, dy = sc.y - (float)cy;
        float dist = sqrtf(dx * dx + dy * dy);
        float rmaj = (float)(d->maj / 60.0 * D2R * 0.5 * p.scale);
        if (dist > Rpx + rmaj) continue;
        float vis = sky_dso_visibility(sky, l, &o, d);

        // Observation tracking assumes the observer uses averted vision as a
        // technique — it must NOT depend on where the mouse happens to be,
        // or moving to the Log button resets the dwell. The gaze bonus below
        // is visual only. Hysteresis: qualify well inside the field, keep
        // until the object nears the field stop.
        float vis_pot = vis + (float)cfg->averted_gain_mag * 0.85f;
        float keep_r = journal_is_tracked(jr, d) ? 0.75f : 0.55f;
        if (dist < keep_r * Rpx && vis_pot > 0.25f) {
            // Observation speed: bright/easy objects read fast, threshold
            // smudges demand patience; centering and engaged (averted) gaze
            // help; bad seeing slows the study of small targets.
            float rate = 0.45f + 0.35f * vis_pot;
            if (rate > 1.8f) rate = 1.8f;
            if (dist < 0.20f * Rpx) rate *= 1.2f;
            if (gaze_in) {
                float gd = sqrtf((mouse.x - sc.x) * (mouse.x - sc.x) +
                                 (mouse.y - sc.y) * (mouse.y - sc.y));
                float g = averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                       (float)cfg->averted_gain_mag);
                if (g > 0) rate *= 1.0f + 0.4f * g / 0.6f;
            }
            if (rmaj < 0.04f * Rpx && sky->seeing_arcsec > 3.0f)
                rate *= 0.75f; // small target boiling in poor seeing
            journal_observe(jr, d, vis_pot, focused ? sim_dt : 0.0, rate);
        }

        // averted vision: smooth retinal-sensitivity curve (rendering only)
        if (gaze_in) {
            float gd = sqrtf((mouse.x - sc.x) * (mouse.x - sc.x) +
                             (mouse.y - sc.y) * (mouse.y - sc.y));
            vis += averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                (float)cfg->averted_gain_mag);
        }
        if (vis <= 0.0f) continue;

        float rmin = (float)(d->min / 60.0 * D2R * 0.5 * p.scale);
        if (rmaj < 2) rmaj = 2;
        if (rmin < 1.5f) rmin = 1.5f;
        float a = vis * 26.0f;
        if (a > 85) a = 85;
        // Defocus smears the glow: spreads radius, conserves light. A big
        // nebula barely changes; a small planetary washes out fast.
        if (blur_px > 0.5f) {
            float k2 = (rmaj * rmin) / ((rmaj + blur_px) * (rmin + blur_px));
            a *= k2;
            rmaj += blur_px;
            rmin += blur_px;
        }
        unsigned seed = hashstr(d->id);
        bool cluster = !strcmp(d->type, "OC");
        bool glob = !strcmp(d->type, "GC");

        if (cluster || glob) {
            // Member stars resolve individually against the limit; the
            // unresolved bulk stays as a glow underneath (a globular in a
            // small scope is a fuzzy ball, in a big one a blizzard).
            int nmem = glob ? (int)(d->maj * 10) : (int)(d->maj * 2);
            if (glob) { if (nmem > 220) nmem = 220; if (nmem < 40) nmem = 40; }
            else      { if (nmem > 90) nmem = 90;  if (nmem < 10) nmem = 10; }
            unsigned cseed = seed;
            int shown = 0, total = 0;
            for (int k = 0; k < nmem; k++) { // count pass
                frand(&cseed); frand(&cseed);
                float mmag = d->mag + (glob ? 2.8f : 1.0f)
                           + powf(frand(&cseed), glob ? 1.5f : 1.0f) * 4.5f;
                total++;
                if (t_limit - (mmag + star_loss) >= 0) shown++;
            }
            float resolved = total ? (float)shown / total : 0;
            float glow_a = a * (1.0f - resolved * 0.75f);
            Color gl = { 212, 216, 222, (unsigned char)(glow_a * 0.7f) };
            draw_glow(sc, rmaj, rmaj, gl); // unresolved bulk
            gl.a = (unsigned char)(glow_a * 0.95f);
            draw_glow(sc, rmaj * (glob ? 0.45f : 0.6f), rmaj * (glob ? 0.45f : 0.6f), gl);
            for (int k = 0; k < nmem; k++) { // resolved sprinkle
                float ang = frand(&seed) * 6.2832f;
                float rad = glob ? powf(frand(&seed), 2.0f) : sqrtf(frand(&seed));
                float mmag = d->mag + (glob ? 2.8f : 1.0f)
                           + powf(frand(&seed), glob ? 1.5f : 1.0f) * 4.5f;
                float rel = t_limit - (mmag + star_loss);
                if (rel < 0) continue;
                Vector2 ps = { sc.x + cosf(ang) * rad * rmaj,
                               sc.y + sinf(ang) * rad * rmaj };
                float sr = 0.7f + rel * 0.16f;
                if (sr > 2.2f) sr = 2.2f;
                float al = rel > 1.5f ? 220 : 80 + rel * 90;
                if (blur_px > sr) { // members are stars: same defocus rule
                    al *= (sr / blur_px) * (sr / blur_px);
                    sr = blur_px;
                    al += 10;
                }
                DrawCircleV(ps, sr, (Color){ 240, 240, 235, (unsigned char)al });
            }
        } else {
            bool galaxy = !strcmp(d->type, "GAL");
            Color tint = (!strcmp(d->type, "PN") || !strcmp(d->type, "EN"))
                             ? (Color){ 190, 225, 205, 0 } : (Color){ 210, 212, 218, 0 };
            // Soft gradient sprite: halo + brighter middle. Objects filling
            // the field get a gentler wash so they read as glow, not paint.
            // (Per-object morphology arrives in M4.)
            float amax = a;
            if (rmaj > 0.4f * Rpx) amax *= 0.5f;
            float rminE = galaxy ? rmin : rmaj * 0.85f;
            tint.a = (unsigned char)(amax * 0.7f);
            draw_glow(sc, rmaj, rminE, tint);
            tint.a = (unsigned char)(amax * 0.9f);
            draw_glow(sc, rmaj * 0.5f, rminE * 0.5f, tint);
            if (galaxy && vis > 1.5f) { // brighter core
                Color core = { 225, 225, 228,
                               (unsigned char)(a * 1.3f > 120 ? 120 : a * 1.3f) };
                draw_glow(sc, rmaj * 0.22f, rmin * 0.22f, core);
            }

            // ---- signature morphology for the showpieces ----
            float ap_mm = l->scope->aperture_mm;
            if (!strcmp(d->id, "M57") && rmaj > 6) {
                // the Ring: darker center hole
                Color hole = bg_color(bg_sb);
                hole.a = 190;
                DrawEllipse((int)sc.x, (int)sc.y, rmaj * 0.42f, rminE * 0.42f, hole);
            } else if (!strcmp(d->id, "M27") && rmaj > 7) {
                // the Dumbbell: two lobes north-south
                tint.a = (unsigned char)(amax * 0.55f);
                draw_glow((Vector2){ sc.x, sc.y - rmaj * 0.42f }, rmaj * 0.55f,
                          rmaj * 0.5f, tint);
                draw_glow((Vector2){ sc.x, sc.y + rmaj * 0.42f }, rmaj * 0.55f,
                          rmaj * 0.5f, tint);
            } else if (!strcmp(d->id, "M42") && rmaj > 10) {
                // the Orion Nebula: wings + the Trapezium
                tint.a = (unsigned char)(amax * 0.5f);
                draw_glow((Vector2){ sc.x - rmaj * 0.55f, sc.y + rmaj * 0.3f },
                          rmaj * 0.7f, rmaj * 0.35f, tint);
                draw_glow((Vector2){ sc.x + rmaj * 0.55f, sc.y + rmaj * 0.25f },
                          rmaj * 0.65f, rmaj * 0.33f, tint);
                if (o.mag > 40) {
                    float ts = (float)(20.0 / 206265.0 * p.scale); // ~20" clump
                    DrawCircleV((Vector2){ sc.x - ts * 0.5f, sc.y - ts * 0.4f }, 1.3f, RAYWHITE);
                    DrawCircleV((Vector2){ sc.x + ts * 0.5f, sc.y - ts * 0.1f }, 1.2f, RAYWHITE);
                    DrawCircleV((Vector2){ sc.x - ts * 0.1f, sc.y + ts * 0.5f }, 1.2f, RAYWHITE);
                    DrawCircleV((Vector2){ sc.x + ts * 0.2f, sc.y - ts * 0.6f }, 1.1f, RAYWHITE);
                }
            } else if ((!strcmp(d->id, "M31") || !strcmp(d->id, "M104") ||
                        !strcmp(d->id, "M64")) && ap_mm >= 150 && rmaj > 24) {
                // dust lane emerges with aperture
                Color lane = bg_color(bg_sb);
                lane.a = 150;
                float loff = rminE * (!strcmp(d->id, "M31") ? 0.35f : 0.18f);
                DrawLineEx((Vector2){ sc.x - rmaj * 0.85f, sc.y + loff },
                           (Vector2){ sc.x + rmaj * 0.85f, sc.y + loff },
                           rminE * 0.14f + 1, lane);
            } else if (!strcmp(d->id, "M51") && rmaj > 8) {
                // the Whirlpool's companion; spiral arcs in big glass, dark sky
                tint.a = (unsigned char)(amax * 0.75f);
                draw_glow((Vector2){ sc.x, sc.y - rmaj * 1.15f }, rmaj * 0.45f,
                          rmaj * 0.45f, tint);
                if (ap_mm >= 200 && sky->bortle <= 3.5f) {
                    Color arc = { 215, 218, 224, (unsigned char)(amax * 0.5f) };
                    DrawCircleSector((Vector2){ sc.x, sc.y }, rmaj * 0.75f,
                                     20, 160, 18, (Color){ 0, 0, 0, 0 });
                    for (int seg2 = 0; seg2 < 10; seg2++) {
                        float aa = 0.4f + seg2 * 0.28f;
                        float rr2 = rmaj * (0.35f + seg2 * 0.045f);
                        DrawCircleV((Vector2){ sc.x + cosf(aa) * rr2,
                                               sc.y + sinf(aa) * rr2 },
                                    1.6f, arc);
                    }
                }
            } else if ((!strcmp(d->id, "M33") || !strcmp(d->id, "M101")) &&
                       ap_mm >= 200 && sky->bortle <= 3.5f && rmaj > 26) {
                // spiral mottling under dark skies
                unsigned ms = hashstr(d->id);
                Color blob = { 214, 217, 223, (unsigned char)(amax * 0.4f) };
                for (int k2 = 0; k2 < 6; k2++) {
                    float aa = frand(&ms) * 6.283f;
                    float rr2 = (0.3f + frand(&ms) * 0.55f) * rmaj;
                    draw_glow((Vector2){ sc.x + cosf(aa) * rr2,
                                         sc.y + sinf(aa) * rr2 * (rminE / rmaj) },
                              rmaj * 0.18f, rmaj * 0.15f, blob);
                }
            }
        }

    }

    // ---- stars (sorted by mag; averted vision can reach 0.6 past the limit) ----
    for (int i = 0; i < cat->nstars; i++) {
        const Star *s = &cat->stars[i];
        if (s->mag + star_loss > t_limit + (float)cfg->averted_gain_mag) break;
        Vector2 sc;
        if (!ep_project(&p, s->v, &sc)) continue;
        float dx = sc.x - (float)cx, dy = sc.y - (float)cy;
        if (dx * dx + dy * dy > Rpx * Rpx) continue;
        float rel = t_limit - (s->mag + star_loss);

        if (gaze_in && rel < 1.5f) { // averted vision on threshold stars
            float gd = sqrtf((mouse.x - sc.x) * (mouse.x - sc.x) +
                             (mouse.y - sc.y) * (mouse.y - sc.y));
            rel += averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                (float)cfg->averted_gain_mag);
        }
        if (rel < 0) continue;

        // seeing wobble, stronger at high magnification
        unsigned ph = (unsigned)i * 2654435761u;
        float amp = seeing_px * 0.55f;
        Vector2 w = { sc.x + amp * sinf(e->wobble_t * 6.1f + (ph & 63)),
                      sc.y + amp * sinf(e->wobble_t * 4.7f + (ph >> 6 & 63)) };

        float r = 0.9f + rel * 0.26f;
        if (r > 5.5f) r = 5.5f;
        Color c = bv_color(s->bv);
        if (rel < 1.5f) c.a = (unsigned char)(70 + rel * 120);

        if (blur_px > r) { // blurred: spread the same light thinner
            float k = r / blur_px;
            c.a = (unsigned char)(c.a * k * k + 14);
            DrawCircleV(w, blur_px, c);
        } else {
            if (rel > 7.0f)
                DrawCircleV(w, r * 2.1f, (Color){ c.r, c.g, c.b, 36 });
            DrawCircleV(w, r, c);
        }
    }

    // ---- procedural faint field stars below catalog depth (mag 10+) ----
    // Deterministic per 1-degree sky cell: same field always shows the same
    // pattern, and it drifts with the sky like everything else. Texture only —
    // charts never show these, so star hopping still runs on real stars.
    if (t_limit + 0.6f > 10.0f) {
        double cra = atan2(p.n[1] * p.C[0] + p.e[1] * p.C[1] + p.z[1] * p.C[2],
                           p.n[0] * p.C[0] + p.e[0] * p.C[1] + p.z[0] * p.C[2]) / D2R;
        double cz = p.n[2] * p.C[0] + p.e[2] * p.C[1] + p.z[2] * p.C[2];
        double cdec = asin(cz > 1 ? 1 : (cz < -1 ? -1 : cz)) / D2R;
        if (cra < 0) cra += 360.0;
        double rr = o.tfov_deg * 0.75 + 0.5;
        for (int di = (int)floor(cdec - rr); di <= (int)floor(cdec + rr); di++) {
            if (di < -90 || di > 89) continue;
            double cosd = cos((di + 0.5) * D2R);
            double ra_span = rr / (cosd < 0.1 ? 0.1 : cosd);
            for (int ri = (int)floor(cra - ra_span); ri <= (int)floor(cra + ra_span); ri++) {
                int rw = ((ri % 360) + 360) % 360;
                unsigned seed = (unsigned)((di + 90) * 360 + rw) * 2654435761u + 17u;
                int K = (int)(150.0 * cosd);
                for (int k = 0; k < K; k++) {
                    float ur = frand(&seed), ud = frand(&seed), um = frand(&seed);
                    float mag = 10.0f + 5.5f * powf(um, 0.45f);
                    float rel = t_limit - (mag + star_loss);
                    if (rel < -0.6f) continue;
                    float sv[3];
                    astro_radec_to_vec(rw + ur, di + ud, sv);
                    Vector2 sc;
                    if (!ep_project(&p, sv, &sc)) continue;
                    float ddx = sc.x - (float)cx, ddy = sc.y - (float)cy;
                    if (ddx * ddx + ddy * ddy > Rpx * Rpx) continue;
                    if (gaze_in && rel < 0.6f) {
                        float gd = sqrtf((mouse.x - sc.x) * (mouse.x - sc.x) +
                                         (mouse.y - sc.y) * (mouse.y - sc.y));
                        rel += averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                            (float)cfg->averted_gain_mag);
                    }
                    if (rel < 0) continue;
                    float r = 0.8f + rel * 0.2f;
                    if (r > 2.2f) r = 2.2f;
                    unsigned char al = rel > 1.5f ? 200 : (unsigned char)(60 + rel * 93);
                    if (blur_px > r) {
                        float kk = r / blur_px;
                        al = (unsigned char)(al * kk * kk + 10);
                        DrawCircleV(sc, blur_px, (Color){ 235, 235, 232, al });
                    } else {
                        DrawCircleV(sc, r, (Color){ 235, 235, 232, al });
                    }
                }
            }
        }
    }

    // ---- solar system bodies (on top of the star field) ----
    {
        const SolarBody *sol = solarsys_get(jd);
        const Dso *sdso = solarsys_dsos(jd);
        double sun_ra, sun_dec;
        astro_sun_radec(jd, &sun_ra, &sun_dec);
        for (int i = 0; i < SOLAR_NBODIES; i++) {
            Vector2 sc;
            if (!ep_project(&p, sol[i].v, &sc)) continue;
            float dx = sc.x - (float)cx, dy = sc.y - (float)cy;
            float dist = sqrtf(dx * dx + dy * dy);
            float pr = sol[i].angsize_arcsec * (float)(p.scale / 206265.0) * 0.5f;
            if (dist > Rpx + pr) continue;

            Vector2 north, east;
            ep_local_dirs(&p, sol[i].ra, sol[i].dec, sc, &north, &east);
            // toward the sun on screen (for phases)
            float pa = sol[i].is_moon ? sol[i].limb_pa_deg * 0.0174533f : 0;
            Vector2 sundir;
            if (sol[i].is_moon) {
                sundir.x = north.x * cosf(pa) + east.x * sinf(pa);
                sundir.y = north.y * cosf(pa) + east.y * sinf(pa);
            } else {
                // project the sun's direction through this body's tangent plane
                float sv2[3];
                astro_radec_to_vec(sun_ra, sun_dec, sv2);
                Vector2 ps;
                if (ep_project(&p, sv2, &ps)) {
                    float sx = ps.x - sc.x, sy = ps.y - sc.y;
                    float sl = sqrtf(sx * sx + sy * sy);
                    if (sl > 1e-3f) { sundir.x = sx / sl; sundir.y = sy / sl; }
                    else sundir = east;
                } else {
                    double dra = sun_ra - sol[i].ra;
                    while (dra > 180) dra -= 360;
                    while (dra < -180) dra += 360;
                    float ang = atan2f((float)(sun_dec - sol[i].dec), (float)dra);
                    sundir.x = east.x * cosf(ang) + north.x * sinf(ang);
                    sundir.y = east.y * cosf(ang) + north.y * sinf(ang);
                }
            }

            float app_as = sol[i].angsize_arcsec * o.mag; // apparent size at eye
            static const Color PCOL2[7] = {
                { 205, 200, 195, 255 }, { 250, 246, 228, 255 }, { 226, 130, 80, 255 },
                { 236, 222, 192, 255 }, { 235, 224, 190, 255 }, { 170, 220, 220, 255 },
                { 150, 185, 255, 255 },
            };
            if (!sol[i].is_moon && app_as < 100.0f) {
                // unresolvable: a brilliant tinted point (Venus at 1x, etc.)
                float rel = t_limit - sol[i].mag;
                if (rel < 0.3f) rel = 0.3f;
                float r2 = 0.9f + rel * 0.26f;
                if (r2 > 6) r2 = 6;
                Color c2 = PCOL2[i - 1];
                DrawCircleV(sc, r2 * 2.0f, (Color){ c2.r, c2.g, c2.b, 50 });
                DrawCircleV(sc, r2, c2);
            } else if (sol[i].is_moon) {
                float R = pr < 3 ? 3 : pr;
                // lunar east appears toward the sky-WEST (IAU convention:
                // Mare Orientale is on the west limb as seen from Earth)
                Vector2 e_moon = { -east.x, -east.y };
                double ss_lon = solarsys_moon_subsolar_lon(jd);
                Vector2 u_moon = ss_lon >= 0 ? e_moon
                                             : (Vector2){ -e_moon.x, -e_moon.y };
                if (R < 9) {
                    // naked-eye scale: just the bright phase shape, no dark
                    // side (invisible against the sky) and no surface detail
                    ep_draw_phase_disk(sc, R, u_moon, sol[i].illum,
                                       (Color){ 232, 230, 218, 255 },
                                       (Color){ 232, 230, 218, 0 });
                    DrawCircleV(sc, R * 1.6f,
                                (Color){ 232, 230, 218, 36 }); // glare
                } else {
                    ep_draw_phase_disk(sc, R, u_moon, sol[i].illum,
                                       (Color){ 228, 226, 212, 255 },
                                       (Color){ 30, 31, 36, 255 });
                    if (R > 22)
                        ep_draw_moon_surface(sc, R, e_moon, north, ss_lon,
                                             sol[i].illum);
                    DrawCircleLines((int)sc.x, (int)sc.y, R, (Color){ 60, 60, 62, 180 });
                }

                // ---- lunar feature observation tracking ----
                int nf2;
                const LunarFeature *lf2 = solarsys_features(&nf2);
                const Dso *fd2 = solarsys_feature_dsos();
                float moon_as = sol[i].angsize_arcsec;
                for (int k = 0; k < nf2; k++) {
                    if (l->scope->aperture_mm < lf2[k].min_ap_mm) continue;
                    float la = lf2[k].lat * 0.0174533f, lo = lf2[k].lon * 0.0174533f;
                    if (cosf(la) * cosf(lo) < 0.05f) continue;
                    float ang = acosf(cosf(la) *
                                      cosf(lo - (float)(ss_lon * 0.0174533)));
                    if (ang > 1.53f) continue; // in darkness
                    bool at_term = fabsf(ang - 1.5708f) < 0.31f;
                    // relief features only shine at the terminator; rays near full
                    if ((lf2[k].type == LF_CRATER || lf2[k].type == LF_MTN ||
                         lf2[k].type == LF_RILLE) && !at_term) continue;
                    if (lf2[k].type == LF_RAY && sol[i].illum < 0.9f) continue;
                    // must be resolvable: apparent size at the eye > ~10 arcmin
                    float app = lf2[k].size_km / 3474.0f * moon_as * o.mag;
                    if (app < (lf2[k].type == LF_MARE ? 150.0f : 600.0f)) continue;
                    float fx = sinf(lo) * cosf(la), fy = sinf(la);
                    Vector2 fp = { sc.x + (e_moon.x * fx + north.x * fy) * R,
                                   sc.y + (e_moon.y * fx + north.y * fy) * R };
                    float fdx = fp.x - (float)cx, fdy = fp.y - (float)cy;
                    float fdist = sqrtf(fdx * fdx + fdy * fdy);
                    float keep2 = journal_is_tracked(jr, &fd2[k]) ? 0.75f : 0.55f;
                    if (fdist > keep2 * Rpx) continue;
                    float fvis = lf2[k].type == LF_RILLE ? 1.2f : 2.0f;
                    float frate = 0.45f + 0.35f * fvis;
                    if (fdist < 0.20f * Rpx) frate *= 1.2f;
                    journal_observe(jr, &fd2[k], fvis, focused ? sim_dt : 0.0, frate);
                }
            } else if (i == 1 || i == 2) { // Mercury, Venus: phases
                float R = pr < 1.2f ? 1.2f : pr;
                Color litc = i == 2 ? (Color){ 250, 246, 228, 255 }
                                    : (Color){ 205, 200, 195, 255 };
                ep_draw_phase_disk(sc, R, sundir, sol[i].illum, litc,
                                   (Color){ 28, 29, 33, 255 });
            } else if (i == 3) { // Mars
                float R = pr < 1.2f ? 1.2f : pr;
                DrawCircleV(sc, R, (Color){ 226, 130, 80, 255 });
                if (R > 6) DrawCircleV((Vector2){ sc.x, sc.y - R * 0.7f }, R * 0.22f,
                                       (Color){ 240, 238, 235, 230 }); // polar cap
            } else if (i == 4) { // Jupiter + Galilean moons
                float R = pr < 2 ? 2 : pr;
                DrawCircleV(sc, R, (Color){ 236, 222, 192, 255 });
                if (R > 5) {
                    DrawRectangle((int)(sc.x - R * 0.9f), (int)(sc.y - R * 0.45f),
                                  (int)(R * 1.8f), (int)(R * 0.22f),
                                  (Color){ 176, 144, 116, 200 });
                    DrawRectangle((int)(sc.x - R * 0.95f), (int)(sc.y + R * 0.18f),
                                  (int)(R * 1.9f), (int)(R * 0.2f),
                                  (Color){ 176, 144, 116, 190 });
                }
                float gxy[4][2];
                solarsys_galilean(jd, gxy);
                for (int g = 0; g < 4; g++) {
                    float gx2 = -gxy[g][0], gy2 = gxy[g][1]; // +west -> screen east flip
                    if (gx2 * gx2 + gy2 * gy2 < 1.1f * 1.1f) continue; // on the disk
                    Vector2 mp2 = { sc.x + (east.x * gx2 + north.x * gy2) * R,
                                    sc.y + (east.y * gx2 + north.y * gy2) * R };
                    DrawCircleV(mp2, 1.4f, (Color){ 235, 235, 228, 240 });
                }
            } else if (i == 5) { // Saturn + rings
                float R = pr < 2 ? 2 : pr;
                float tilt = solarsys_saturn_ring_tilt(jd);
                float rb = fabsf(sinf(tilt * 0.0174533f));
                if (R > 3) {
                    // ring ellipse along the east-west line
                    for (int e = 0; e < 24; e++) {
                        float a0 = e * 6.2832f / 24, a1 = (e + 1) * 6.2832f / 24;
                        Vector2 p0 = { sc.x + (east.x * cosf(a0) * 2.25f + north.x * sinf(a0) * 2.25f * rb) * R,
                                       sc.y + (east.y * cosf(a0) * 2.25f + north.y * sinf(a0) * 2.25f * rb) * R };
                        Vector2 p1 = { sc.x + (east.x * cosf(a1) * 2.25f + north.x * sinf(a1) * 2.25f * rb) * R,
                                       sc.y + (east.y * cosf(a1) * 2.25f + north.y * sinf(a1) * 2.25f * rb) * R };
                        DrawLineEx(p0, p1, R * 0.34f, (Color){ 216, 206, 178, 220 });
                    }
                }
                DrawCircleV(sc, R, (Color){ 235, 224, 190, 255 });
            } else { // Uranus, Neptune, Mercury fallback
                float R = pr < 1.0f ? 1.0f : pr;
                Color c2 = i == 6 ? (Color){ 170, 220, 220, 255 }
                                  : (Color){ 150, 185, 255, 255 };
                DrawCircleV(sc, R, c2);
            }

            // Observation tracking. Payout difficulty scales with how small
            // and elusive the body is (Neptune >> Venus); the Moon is exempt —
            // its RP lives in the surface-feature system.
            //           Moon Mercury Venus Mars Jupiter Saturn Uranus Neptune
            static const float SOLVIS[8] = { 5.0f, 1.2f, 4.5f, 2.5f,
                                             4.0f, 3.5f, 1.0f, 0.6f };
            if (sol[i].mag + star_loss > t_limit + 0.6f) continue; // not visible
            float vis = SOLVIS[i];
            float keep_r = journal_is_tracked(jr, &sdso[i]) ? 0.75f : 0.55f;
            if (dist < keep_r * Rpx) {
                float rate = 0.45f + 0.35f * vis;
                if (rate > 1.8f) rate = 1.8f;
                if (dist < 0.20f * Rpx) rate *= 1.2f;
                journal_observe(jr, &sdso[i], vis, focused ? sim_dt : 0.0, rate);
            }
        }
    }

    // ---- comet, if one is gracing the sky ----
    {
        const Dso *cm = events_comet(jd);
        Vector2 sc;
        if (cm && ep_project(&p, cm->v, &sc)) {
            float dx = sc.x - (float)cx, dy = sc.y - (float)cy;
            float dist = sqrtf(dx * dx + dy * dy);
            float rmaj = (float)(cm->maj / 60.0 * D2R * 0.5 * p.scale);
            if (dist < Rpx + rmaj) {
                float vis = sky_dso_visibility(sky, l, &o, cm);
                if (vis > 0) {
                    double sra2, sdec2;
                    astro_sun_radec(jd, &sra2, &sdec2);
                    Vector2 north, east;
                    ep_local_dirs(&p, cm->ra, cm->dec, sc, &north, &east);
                    float sv3[3];
                    astro_radec_to_vec(sra2, sdec2, sv3);
                    Vector2 ps, tdir = { 0.7f, -0.7f };
                    if (ep_project(&p, sv3, &ps)) {
                        float tdx = sc.x - ps.x, tdy = sc.y - ps.y;
                        float tl = sqrtf(tdx * tdx + tdy * tdy);
                        if (tl > 1) { tdir.x = tdx / tl; tdir.y = tdy / tl; }
                    } else {
                        double dra = cm->ra - sra2;
                        while (dra > 180) dra -= 360;
                        while (dra < -180) dra += 360;
                        float a2 = atan2f((float)(cm->dec - sdec2), (float)dra);
                        tdir.x = -(east.x * cosf(a2) + north.x * sinf(a2));
                        tdir.y = -(east.y * cosf(a2) + north.y * sinf(a2));
                    }
                    if (rmaj < 4) rmaj = 4;
                    float a = vis * 26.0f;
                    if (a > 85) a = 85;
                    Color tint = { 190, 230, 220, (unsigned char)(a * 0.8f) };
                    // coma + tail (two stretched glows down-sun)
                    draw_glow(sc, rmaj, rmaj, tint);
                    tint.a = (unsigned char)(a * 0.5f);
                    draw_glow((Vector2){ sc.x + tdir.x * rmaj * 1.6f,
                                         sc.y + tdir.y * rmaj * 1.6f },
                              rmaj * 1.8f, rmaj * 0.9f, tint);
                    tint.a = (unsigned char)(a * 0.9f);
                    draw_glow(sc, rmaj * 0.4f, rmaj * 0.4f, tint);
                    float vis_pot = vis + (float)cfg->averted_gain_mag * 0.85f;
                    float keep_r = journal_is_tracked(jr, cm) ? 0.75f : 0.55f;
                    if (dist < keep_r * Rpx && vis_pot > 0.25f) {
                        float rate = 0.45f + 0.35f * vis_pot;
                        if (rate > 1.8f) rate = 1.8f;
                        journal_observe(jr, cm, vis_pot, focused ? sim_dt : 0.0, rate);
                    }
                }
            }
        }
    }

    // ---- double stars: split them if your optics can ----
    for (int i = 0; i < cat->ndbls; i++) {
        const DoubleStar *db = &cat->dbls[i];
        Vector2 sc;
        if (!ep_project(&p, db->v, &sc)) continue;
        float dx = sc.x - (float)cx, dy = sc.y - (float)cy;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist > Rpx) continue;
        if (db->mag2 + star_loss > t_limit) continue; // companion invisible
        float dawes = 116.0f / l->scope->aperture_mm;
        bool split = db->sep_arcsec > dawes &&
                     db->sep_arcsec > sky->seeing_arcsec * 0.7f &&
                     db->sep_arcsec * o.mag > 120.0f; // ~2' apparent
        if (!split) continue;
        Vector2 north, east;
        ep_local_dirs(&p, db->ra, db->dec, sc, &north, &east);
        float pa = db->pa_deg * 0.0174533f;
        float off = db->sep_arcsec * (float)(p.scale / 206265.0);
        Vector2 comp = { sc.x + (north.x * cosf(pa) + east.x * sinf(pa)) * off,
                         sc.y + (north.y * cosf(pa) + east.y * sinf(pa)) * off };
        float rel2 = t_limit - (db->mag2 + star_loss);
        float r2 = 0.9f + rel2 * 0.26f;
        if (r2 > 4.5f) r2 = 4.5f;
        Color c2 = bv_color(db->bv2);
        if (blur_px > r2) {
            float k2 = r2 / blur_px;
            c2.a = (unsigned char)(255 * k2 * k2 + 14);
            DrawCircleV(comp, blur_px, c2);
        } else {
            DrawCircleV(comp, r2, c2);
        }
        // splitting a pair is the achievement: tight pairs pay more
        float vis = (db->sep_arcsec / (dawes > sky->seeing_arcsec * 0.7f
                                           ? dawes : sky->seeing_arcsec * 0.7f)
                     - 1.0f) * 2.0f + 0.5f;
        if (vis < 0.4f) vis = 0.4f;
        if (vis > 5) vis = 5;
        float keep_r = journal_is_tracked(jr, &cat->dbl_dsos[i]) ? 0.75f : 0.55f;
        if (dist < keep_r * Rpx) {
            float rate = 0.45f + 0.35f * vis;
            if (rate > 1.8f) rate = 1.8f;
            if (dist < 0.20f * Rpx) rate *= 1.2f;
            journal_observe(jr, &cat->dbl_dsos[i], vis, focused ? sim_dt : 0.0, rate);
        }
    }

    // field stop + mask outside the circle
    DrawRing((Vector2){ (float)cx, (float)cy }, (float)Rpx, (float)Rpx + 2400.0f,
             0, 360, 64, (Color){ 8, 8, 9, 255 });
    DrawCircleLines((int)cx, (int)cy, (float)Rpx, (Color){ 40, 40, 44, 255 });

    if (gaze_in) // gaze marker (averted-vision aid)
        DrawCircleLines((int)mouse.x, (int)mouse.y, 9, (Color){ 120, 60, 60, 90 });

    if (l->scope->fixed_mag <= 0) // finders ride on telescopes only
        ep_draw_finder(cat, cfg, mnt, jd, sky,
                       (owned_acc & 32u) ? 2 : (owned_acc & 16u) ? 1 : 0);

    // ---- logging + right rail (all clickable) ----
    journal_frame_end(jr);
    long earned = 0;

    int rx = W - RAIL_W + 14;
    int rw = RAIL_W - 28;
    Color lab = { 130, 140, 160, 255 }, val = { 220, 224, 235, 255 };
    int ty = 14;
    // scope switcher (club nights put the big domes in this list)
    if (ui_button((Rectangle){ (float)rx, (float)ty - 2, 16, 16 }, "<") && act)
        act->cycle_scope = -1;
    if (ui_button((Rectangle){ (float)(rx + rw - 16), (float)ty - 2, 16, 16 }, ">") && act)
        act->cycle_scope = 1;
    DrawText(l->scope->name, rx + 22, ty, 10, val);
    ty += 20;
    DrawText(TextFormat("%.0fx   field %.2f deg", o.mag, o.tfov_deg), rx, ty, 10, lab); ty += 13;
    DrawText(TextFormat("exit pupil %.1f mm   lim mag %.1f", o.exit_pupil_mm, t_limit), rx, ty, 10, lab); ty += 13;
    DrawText(TextFormat("sky %.1f   seeing %.1f\"", bg_sb, sky->seeing_arcsec), rx, ty, 10, lab); ty += 18;

    DrawText(l->scope->fixed_mag > 0 ? "FIXED OPTICS" : "EYEPIECE", rx, ty, 10, lab);
    ty += 13;
    int cur_ep = (int)(l->ep - OPTICS_EYEPIECES);
    if (l->scope->fixed_mag > 0) {
        DrawText(TextFormat("%.0fx erect image", o.mag), rx + 4, ty, 10, val);
        ty += 17;
    } else
    for (int i = 0; i < OPTICS_NEYEPIECES; i++) {
        if (!((owned_eps >> i) & 1u)) continue;
        if (ui_row((Rectangle){ (float)rx, (float)ty, (float)rw, 16 },
                   OPTICS_EYEPIECES[i].name,
                   TextFormat("%.0fx", l->scope->focal_mm / OPTICS_EYEPIECES[i].focal_mm),
                   i == cur_ep, val) && act)
            act->select_ep = i;
        ty += 17;
    }
    ty += 5;
    DrawText("FILTER", rx, ty, 10, lab); ty += 13;
    for (int i = 0; i < FILT_COUNT; i++) {
        if (!((owned_filters >> i) & 1u)) continue;
        if (ui_row((Rectangle){ (float)rx, (float)ty, (float)rw, 16 },
                   OPTICS_FILTER_NAMES[i], NULL, i == (int)l->filter, val) && act)
            act->select_filter = i;
        ty += 17;
    }
    ty += 6;
    if (!is_eye) {
        DrawText("FOCUS", rx, ty, 10, lab); ty += 14;
        ui_slider((Rectangle){ (float)rx, (float)ty, (float)rw, 8 }, &e->focus_pos);
        ty += 20;
    }

    // nudge pad (labels follow the mount's axes)
    bool eq = mnt->mode != MOUNT_ALTAZ;
    int nx = rx + rw / 2 - 16, nsz = 32;
    double bn = o.tfov_deg * 0.25 * GetFrameTime();
    if (ui_button_held((Rectangle){ (float)nx, (float)ty, (float)nsz, (float)nsz },
                       eq ? "+dec" : "up")) mount_nudge(mnt, 0, bn);
    if (ui_button_held((Rectangle){ (float)(nx - nsz - 4), (float)(ty + nsz + 4), (float)nsz, (float)nsz },
                       eq ? "-ra" : "left")) mount_nudge(mnt, -bn, 0);
    if (ui_button_held((Rectangle){ (float)(nx + nsz + 4), (float)(ty + nsz + 4), (float)nsz, (float)nsz },
                       eq ? "+ra" : "right")) mount_nudge(mnt, bn, 0);
    if (ui_button_held((Rectangle){ (float)nx, (float)(ty + 2 * (nsz + 4)), (float)nsz, (float)nsz },
                       eq ? "-dec" : "down")) mount_nudge(mnt, 0, -bn);
    ty += 3 * (nsz + 4) + 6;

    // one dwell ring + log row per tracked target (L logs the first ready one)
    bool l_key = IsKeyPressed(KEY_L);
    for (int i = 0; i < jr->ntrack; i++) {
        float frac = (float)(jr->track[i].dwell_s / jr->dwell_need_s);
        if (frac > 1) frac = 1;
        bool ready = journal_ready_i(jr, i);
        DrawRing((Vector2){ (float)(rx + 12), (float)(ty + 14) }, 8, 11,
                 -90, -90 + frac * 360, 24,
                 ready ? GREEN : (Color){ 170, 150, 60, 255 });
        if (ready) {
            if (ui_button((Rectangle){ (float)(rx + 28), (float)ty, (float)(rw - 28), 26 },
                          TextFormat("Log %s", jr->track[i].dso->id)) || l_key) {
                l_key = false;
                const Dso *just = jr->track[i].dso;
                bool dsoish = strcmp(just->type, "SOL") && strcmp(just->type, "LUN") &&
                              strcmp(just->type, "DBL");
                if (dsoish && !e->quiz_open &&
                    build_quiz(e, just, l->scope->aperture_mm, o.mag, sky->bortle,
                               jr->track[i].vis, l->filter) >= 3) {
                    e->quiz_open = true;
                    e->quiz_dso = just;
                } else {
                    long got = journal_log_i(jr, i, jd, l,
                                             sky->bortle, sky->seeing_arcsec, 1.0f);
                    earned += got;
                    if (got > 0 && act) act->logged = just;
                    i--; // entry removed; re-examine this slot
                }
                ty += 30;
                continue;
            }
        } else {
            DrawText(!focused ? "out of focus!"
                              : TextFormat("observing %s... x%.1f",
                                           jr->track[i].dso->id, jr->track[i].rate),
                     rx + 28, ty + 8, 10,
                     !focused ? (Color){ 220, 130, 90, 255 } : lab);
        }
        ty += 30;
    }
    ty += 4;
    if (goto_available && jr->ntrack > 0) {
        if (ui_button((Rectangle){ (float)rx, (float)ty, (float)rw, 24 },
                      "Sync GoTo on this field") && act)
            act->sync_clicked = true;
        ty += 30;
    }
    if (ui_button((Rectangle){ (float)rx, (float)ty, (float)rw, 26 }, "Back to chart")
        && act)
        act->to_chart = true;
    ty += 34;
    DrawText(TextFormat("RP %ld", jr->rp - rp_spent), rx, ty, 20, (Color){ 235, 210, 140, 255 });
    ty += 28;

    // ---- what you're looking at ----
    if (jr->ntrack > 0) {
        const Dso *d = jr->track[0].dso;
        DrawLineEx((Vector2){ (float)rx, (float)ty }, (Vector2){ (float)(rx + rw), (float)ty },
                   1, (Color){ 60, 66, 80, 255 });
        ty += 8;
        bool fresh = !journal_ever_logged(jr, d->id);
        DrawText(d->id, rx, ty, 14, val);
        if (fresh)
            DrawText("NEW", rx + MeasureText(d->id, 14) + 8, ty + 2, 10,
                     (Color){ 235, 210, 140, 255 });
        ty += 18;
        if (d->common[0]) {
            DrawText(d->common, rx, ty, 10, lab);
            ty += 13;
        }
        if (!strcmp(d->type, "DBL")) {
            long di = d - cat->dbl_dsos;
            if (di >= 0 && di < cat->ndbls) {
                const DoubleStar *db = &cat->dbls[di];
                int ci = ep_nearest_con(cat, d);
                DrawText(TextFormat("double star in %s",
                                    ci >= 0 ? cat->cons[ci].name : "?"), rx, ty, 10, lab);
                ty += 13;
                DrawText(TextFormat("sep %.1f\"  mags %.1f + %.1f",
                                    db->sep_arcsec, db->mag1, db->mag2), rx, ty, 10, lab);
                ty += 13;
            }
        } else if (!strcmp(d->type, "LUN")) {
            int nf3;
            const LunarFeature *lf3 = solarsys_features(&nf3);
            const Dso *base = solarsys_feature_dsos();
            long fi = d - base;
            if (fi >= 0 && fi < nf3) {
                static const char *LT[] = { "lunar mare", "lunar crater",
                                            "lunar mountains", "lunar rille",
                                            "crater ray system" };
                DrawText(LT[lf3[fi].type], rx, ty, 10, lab);
                ty += 13;
                DrawText(TextFormat("%.0f km across", lf3[fi].size_km), rx, ty, 10, lab);
                ty += 13;
            }
        } else if (!strcmp(d->type, "SOL")) {
            DrawText(d->maj > 15 ? "our Moon" : "planet", rx, ty, 10, lab);
            ty += 13;
            DrawText(TextFormat("mag %.1f  %.0f\" across", d->mag, d->maj * 60), rx, ty, 10, lab);
            ty += 13;
        } else {
            int ci = ep_nearest_con(cat, d);
            DrawText(TextFormat("%s in %s", ep_type_name(d->type),
                                ci >= 0 ? cat->cons[ci].name : "?"), rx, ty, 10, lab);
            ty += 13;
            DrawText(TextFormat("mag %.1f  %.0f' x %.0f'", d->mag, d->maj, d->min),
                     rx, ty, 10, lab);
            ty += 13;
        }
    }

    // bottom: aim + drift direction
    double drift_jd = jd + 10.0 / 86400.0;
    EpProj p2 = p;
    astro_sky_frame(drift_jd, cfg->longitude, cfg->latitude, p2.n, p2.e, p2.z);
    float cvec[3] = { 0, 0, 0 };
    // equatorial vector currently at field center = row-major inverse transform
    cvec[0] = (float)(p.n[0] * p.C[0] + p.e[0] * p.C[1] + p.z[0] * p.C[2]);
    cvec[1] = (float)(p.n[1] * p.C[0] + p.e[1] * p.C[1] + p.z[1] * p.C[2]);
    cvec[2] = (float)(p.n[2] * p.C[0] + p.e[2] * p.C[1] + p.z[2] * p.C[2]);
    Vector2 c_now = { (float)cx, (float)cy }, c_next;
    if (ep_project(&p2, cvec, &c_next)) {
        float ddx = c_next.x - c_now.x, ddy = c_next.y - c_now.y;
        float dlen = sqrtf(ddx * ddx + ddy * ddy);
        if (dlen > 0.01f) {
            float ux = ddx / dlen, uy = ddy / dlen;
            Vector2 a0 = { (float)cx + ux * ((float)Rpx - 30), (float)cy + uy * ((float)Rpx - 30) };
            Vector2 a1 = { a0.x + ux * 16, a0.y + uy * 16 };
            DrawLineEx(a0, a1, 2, (Color){ 120, 80, 80, 140 });
            DrawText("drift", (int)a1.x - 12, (int)a1.y + 6, 10, (Color){ 120, 80, 80, 140 });
        }
    }
    DrawText(TextFormat("aim alt %.0f az %.0f   1x real time", mnt->aim_alt, mnt->aim_az),
             14, H - 22, 10, (Color){ 150, 150, 165, 200 });
    if (earned > 0) audio_ding();

    // ---- detail-spotting quiz (optional log step) ----
    if (e->quiz_open) {
        int qi = -1;
        for (int i = 0; i < jr->ntrack; i++)
            if (jr->track[i].dso == e->quiz_dso) qi = i;
        if (qi < 0) {
            e->quiz_open = false; // target slipped away
        } else {
            int qw = 340, qh = 96 + e->quiz_n * 24;
            int qx = (int)cx - qw / 2, qy = (int)cy - qh / 2;
            DrawRectangle(qx, qy, qw, qh, (Color){ 18, 22, 30, 246 });
            DrawRectangleLines(qx, qy, qw, qh, (Color){ 90, 98, 118, 255 });
            DrawText(TextFormat("What did you notice in %s?", e->quiz_dso->id),
                     qx + 14, qy + 12, 12, RAYWHITE);
            DrawText("pick everything you can actually see",
                     qx + 14, qy + 30, 10, (Color){ 140, 150, 170, 255 });
            for (int i = 0; i < e->quiz_n; i++) {
                Rectangle rr = { (float)(qx + 12), (float)(qy + 48 + i * 24),
                                 (float)(qw - 24), 22 };
                if (ui_row(rr, e->quiz_label[i], e->quiz_pick[i] ? "[x]" : "[ ]",
                           e->quiz_pick[i], (Color){ 210, 214, 226, 255 }))
                    e->quiz_pick[i] = !e->quiz_pick[i];
            }
            float by2 = (float)(qy + qh - 36);
            if (ui_button((Rectangle){ (float)(qx + 12), by2, 130, 28 }, "Log it")) {
                int hits = 0, misses = 0;
                for (int i = 0; i < e->quiz_n; i++) {
                    if (e->quiz_pick[i] && e->quiz_real[i]) hits++;
                    if (e->quiz_pick[i] && !e->quiz_real[i]) misses++;
                }
                float mult = 1.0f + 0.3f * hits - 0.25f * misses;
                if (mult < 0.6f) mult = 0.6f;
                if (mult > 2.0f) mult = 2.0f;
                const Dso *just = e->quiz_dso;
                long got = journal_log_i(jr, qi, jd, l,
                                         sky->bortle, sky->seeing_arcsec, mult);
                earned += got;
                if (got > 0 && act) act->logged = just;
                e->quiz_open = false;
            }
            if (ui_button((Rectangle){ (float)(qx + 152), by2, 100, 28 }, "Skip quiz")) {
                const Dso *just = e->quiz_dso;
                long got = journal_log_i(jr, qi, jd, l,
                                         sky->bortle, sky->seeing_arcsec, 1.0f);
                earned += got;
                if (got > 0 && act) act->logged = just;
                e->quiz_open = false;
            }
            if (ui_button((Rectangle){ (float)(qx + qw - 76), by2, 64, 28 }, "Back"))
                e->quiz_open = false;
        }
    }

    return earned;
}
