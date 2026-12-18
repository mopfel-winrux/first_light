#include "eyepiece.h"
#include "astro.h"
#include "raylib.h"
#include "ui.h"
#include "solarsys.h"
#include "events.h"
#include "audio.h"
#include "util.h"
#include "save.h"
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
    float ceq[3];         // field center as an equatorial unit vector
    float cullcos;        // dot-product cull threshold for the star loops
} EpProj;

static void ep_proj_setup(EpProj *p, const Config *cfg, const Mount *m,
                          const Optics *o, double jd, double cx, double cy,
                          double radius_px) {
    astro_sky_frame(jd, cfg->longitude, cfg->latitude, p->n, p->e, p->z);
    astro_horiz_vec(m->aim_az, m->aim_alt, p->C);
    double az = m->aim_az * D2R, alt = m->aim_alt * D2R;
    p->R[0] = -sin(az); p->R[1] = cos(az); p->R[2] = 0;
    p->U[0] = -sin(alt) * cos(az); p->U[1] = -sin(alt) * sin(az); p->U[2] = cos(alt);
    if (o->flip_x) { p->R[0] = -p->R[0]; p->R[1] = -p->R[1]; p->R[2] = -p->R[2]; }
    if (o->flip_y) { p->U[0] = -p->U[0]; p->U[1] = -p->U[1]; p->U[2] = -p->U[2]; }
    p->cx = cx; p->cy = cy;
    p->scale = radius_px / (o->tfov_deg * 0.5 * D2R);
    for (int i = 0; i < 3; i++)
        p->ceq[i] = (float)(p->C[0] * p->n[i] + p->C[1] * p->e[i] +
                            p->C[2] * p->z[i]);
    p->cullcos = cosf((float)((o->tfov_deg * 0.75 + 0.5) * D2R));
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

static unsigned hashstr(const char *s) {
    unsigned h = 2166136261u;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

// One home for the dwell-candidacy rules every observable target shares:
// qualify well inside the field (with keep-hysteresis), rate scales with how
// easy the target is, centering helps, extra_rate carries per-type modifiers
// (averted-gaze engagement, seeing penalties). Tuning lives HERE only.
static void ep_observe(Journal *jr, const Dso *d, float vis, float dist,
                       double Rpx, float extra_rate, bool focused,
                       double sim_dt) {
    float keep_r = journal_is_tracked(jr, d) ? 0.75f : 0.55f;
    if (dist >= keep_r * (float)Rpx) return;
    float rate = 0.45f + 0.35f * vis;
    if (rate > 1.8f) rate = 1.8f;
    if (dist < 0.20f * (float)Rpx) rate *= 1.2f;
    rate *= extra_rate;
    journal_observe(jr, d, vis, focused ? sim_dt : 0.0, rate);
}

void eyepiece_init(EyepieceState *e) {
    e->focus_pos = 0.5f;
    e->focus_sharp = 0.5f; // first light is sharp; swaps require refocusing
    e->wobble_t = 0;
    e->stinger_t = 0;
    e->det_dso = NULL;
    e->det_n = 0;
    e->det_bogus = 0;
    e->sketch_open = false;
    e->sketch_id[0] = 0;
    sketch_clear(&e->sketch);
    e->sk_cache_id[0] = 0;
    e->sk_cache_night = 0;
    e->sk_cache_have = -1;
}

// Does tonight's sketch file exist for id? Cached: the answer only changes
// when the player saves one (Done resets the cache) or the target/night moves.
static bool ep_sketch_tonight(EyepieceState *e, const char *id, long night) {
    if (strcmp(e->sk_cache_id, id) || e->sk_cache_night != night)
        e->sk_cache_have = -1;
    if (e->sk_cache_have < 0) {
        snprintf(e->sk_cache_id, sizeof e->sk_cache_id, "%s", id);
        e->sk_cache_night = night;
        e->sk_cache_have = sketch_exists(id, night) ? 1 : 0;
    }
    return e->sk_cache_have == 1;
}

void eyepiece_on_swap(EyepieceState *e, unsigned seed) {
    // Avalanche so consecutive (scope, eyepiece) seeds land far apart —
    // otherwise every eyepiece is accidentally parfocal. Deterministic: the
    // same combo always focuses at the same knob position (learnable).
    seed = fl_avalanche(seed);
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
    if (dark.a) DrawCircleV(c, R, dark);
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

// Filled ellipse elongated along dir: a triangle fan (raylib's DrawEllipse
// can't rotate). Used for the long cast shadows near the terminator.
static void ep_fill_ellipse_dir(Vector2 c, Vector2 dir, float a, float b,
                                Color col) {
    Vector2 w = { -dir.y, dir.x };
    Vector2 fan[18];
    fan[0] = c;
    for (int i = 0; i <= 16; i++) {
        float t = i * 6.2832f / 16.0f;
        float ca = cosf(t) * a, sb = sinf(t) * b;
        fan[i + 1] = (Vector2){ c.x + dir.x * ca + w.x * sb,
                                c.y + dir.y * ca + w.y * sb };
    }
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling(); // winding depends on dir; draw both faces
    DrawTriangleFan(fan, 18, col);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
}

// The Moon with its surface, SPEC 14 B5: maria with hash-noise texture,
// directional crater shading at the terminator (sunward rim arcs, elongated
// cast shadows), mountain shadow spikes, ray systems near full. e/n are
// screen dirs of lunar east/north; sundir points toward the bright limb.
// All noise is deterministic (fl_frand streams seeded from feature names).
static void ep_draw_moon_surface(Vector2 c, float R, Vector2 e, Vector2 n,
                                 double subsolar_lon, float illum,
                                 Vector2 sundir) {
    float ss = (float)(subsolar_lon * 0.0174533);
    int nf;
    const LunarFeature *lf = solarsys_features(&nf);

    // soft shading band along the terminator: the whole strip reads dimmer,
    // so the relief that pops there has something to pop against
    if (illum < 0.985f) {
        Vector2 u = sundir, w = { -u.y, u.x };
        float s = -(2.0f * illum - 1.0f); // terminator semi-axis (signed)
        for (int i = 0; i <= 10; i++) {
            float t = (-78.0f + 156.0f * i / 10.0f) * 0.0174533f;
            Vector2 tp = { c.x + R * (s * cosf(t) * u.x + sinf(t) * w.x),
                           c.y + R * (s * cosf(t) * u.y + sinf(t) * w.y) };
            draw_glow(tp, R * 0.20f, R * 0.20f, (Color){ 12, 12, 14, 60 });
        }
    }

    for (int i = 0; i < nf; i++) {
        float la = lf[i].lat * 0.0174533f, lo = lf[i].lon * 0.0174533f;
        if (cosf(la) * cosf(lo) < 0.05f) continue; // far side / on the limb
        float ang = acosf(cosf(la) * cosf(lo - ss));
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
        // 0 at the window's edge -> 1 right on the terminator
        float term_t = at_term ? 1.0f - fabsf(ang - 1.5708f) / 0.31f : 0.0f;
        unsigned fseed = hashstr(lf[i].name);

        // local screen direction toward the sun: project a point nudged
        // along the surface toward the subsolar point and subtract
        Vector2 sdir = sundir;
        {
            float dl = lo - ss; // wrap to [-pi, pi]
            while (dl > 3.14159f) dl -= 6.2832f;
            while (dl < -3.14159f) dl += 6.2832f;
            float lo2 = lo - (dl > 0 ? 0.15f : -0.15f);
            float la2 = la * 0.94f;
            float gx = sinf(lo2) * cosf(la2), gy = sinf(la2);
            Vector2 sp = { c.x + (e.x * gx + n.x * gy) * R,
                           c.y + (e.y * gx + n.y * gy) * R };
            float dx = sp.x - fp.x, dy = sp.y - fp.y;
            float dlen = sqrtf(dx * dx + dy * dy);
            if (dlen > 0.5f) { sdir.x = dx / dlen; sdir.y = dy / dlen; }
        }
        Vector2 adir = { -sdir.x, -sdir.y }; // away from the sun

        switch (lf[i].type) {
            case LF_MARE: {
                float mr = rpx * 0.85f;
                if (mr > max_r) mr = max_r;
                if (mr <= 2) break;
                DrawCircleV(fp, mr, (Color){ 104, 104, 100, 105 });
                // basalt mottling: deterministic blotches, a shade apart
                unsigned ms = fseed;
                for (int k = 0; k < 14; k++) {
                    float aa = fl_frand(&ms) * 6.2832f;
                    float rr = sqrtf(fl_frand(&ms)) * mr * 0.78f;
                    float br = mr * (0.14f + fl_frand(&ms) * 0.16f);
                    Vector2 bp = { fp.x + cosf(aa) * rr, fp.y + sinf(aa) * rr };
                    bool darker = (fl_frand(&ms) < 0.6f);
                    draw_glow(bp, br, br * (0.7f + fl_frand(&ms) * 0.5f),
                              darker ? (Color){ 86, 86, 84, 26 }
                                     : (Color){ 150, 150, 144, 18 });
                }
                break;
            }
            case LF_CRATER:
                if (rpx < 1.2f || rpx > max_r) break;
                if (at_term) {
                    // sunlit floor, slightly brighter toward the sun side
                    DrawCircleV(fp, rpx, (Color){ 204, 201, 190, 255 });
                    // elongated cast shadow stretching away from the sun;
                    // longer the closer the terminator (low sun = long shadow)
                    float shlen = rpx * (0.75f + 1.9f * term_t);
                    if (shlen > max_r) shlen = max_r;
                    Vector2 shc = { fp.x + adir.x * shlen * 0.45f,
                                    fp.y + adir.y * shlen * 0.45f };
                    ep_fill_ellipse_dir(shc, adir, shlen * 0.62f,
                                        rpx * (0.78f - 0.18f * term_t),
                                        (Color){ 34, 32, 30, 225 });
                    // bright rim arc catching the sun
                    float sa = atan2f(sdir.y, sdir.x) * 57.2958f;
                    DrawRing(fp, rpx * 0.82f, rpx * 1.06f, sa - 78, sa + 78,
                             18, (Color){ 246, 243, 232,
                                          (unsigned char)(150 + 100 * term_t) });
                    // far rim just peeking over its own shadow
                    DrawRing(fp, rpx * 0.92f, rpx * 1.04f, sa + 150, sa + 210,
                             10, (Color){ 180, 176, 166, 120 });
                } else {
                    // high sun: flat, washed-out ring (full-moon craters hide)
                    DrawCircleLines((int)fp.x, (int)fp.y, rpx,
                                    (Color){ 152, 149, 141, 150 });
                    DrawRing(fp, rpx * 0.84f, rpx, atan2f(sdir.y, sdir.x) * 57.2958f - 70,
                             atan2f(sdir.y, sdir.x) * 57.2958f + 70, 12,
                             (Color){ 196, 193, 183, 70 });
                }
                break;
            case LF_MTN: {
                if (rpx < 2) break;
                unsigned sd = fseed ^ 0x6d6du;
                for (int k = 0; k < 6; k++) {
                    float t = (k - 2.5f) / 2.5f;
                    Vector2 pk = { fp.x + n.x * t * rpx + e.x * t * t * rpx * 0.3f,
                                   fp.y + n.y * t * rpx + e.y * t * t * rpx * 0.3f };
                    float pr2 = 1.0f + fl_frand(&sd) * 1.5f;
                    DrawCircleV(pk, pr2, at_term ? (Color){ 248, 246, 238, 255 }
                                                 : (Color){ 180, 178, 170, 170 });
                    if (at_term) {
                        // shadow spike: a thin dark triangle cast anti-sunward
                        float sl = pr2 * (2.5f + 7.0f * term_t * (0.6f + 0.4f * fl_frand(&sd)));
                        Vector2 tip = { pk.x + adir.x * sl, pk.y + adir.y * sl };
                        Vector2 pw = { -adir.y * pr2 * 0.9f, adir.x * pr2 * 0.9f };
                        DrawTriangle((Vector2){ pk.x + pw.x, pk.y + pw.y },
                                     (Vector2){ pk.x - pw.x, pk.y - pw.y }, tip,
                                     (Color){ 36, 34, 32, 205 });
                        DrawTriangle((Vector2){ pk.x - pw.x, pk.y - pw.y },
                                     (Vector2){ pk.x + pw.x, pk.y + pw.y }, tip,
                                     (Color){ 36, 34, 32, 205 });
                    }
                }
                break;
            }
            case LF_RILLE:
                if (rpx < 3 || !at_term) break;
                // a winding shadowed channel, sun-side lip catching light
                {
                    unsigned rs2 = fseed ^ 0x72u;
                    Vector2 prev = { fp.x - e.x * rpx, fp.y - e.y * rpx };
                    for (int k = 1; k <= 6; k++) {
                        float t = -1.0f + 2.0f * k / 6.0f;
                        float wob = (fl_frand(&rs2) - 0.5f) * rpx * 0.3f;
                        Vector2 pt = { fp.x + e.x * rpx * t + n.x * wob,
                                       fp.y + e.y * rpx * t + n.y * wob };
                        DrawLineEx(prev, pt, 1.5f + term_t,
                                   (Color){ 48, 46, 43, 230 });
                        DrawLineEx((Vector2){ prev.x + sdir.x, prev.y + sdir.y },
                                   (Vector2){ pt.x + sdir.x, pt.y + sdir.y },
                                   1.0f, (Color){ 225, 222, 212, 90 });
                        prev = pt;
                    }
                }
                break;
            case LF_RAY:
                if (illum < 0.9f || rpx < 4) break;
                {
                    // bright ejecta rays fan out near full moon (Tycho/
                    // Copernicus/Kepler); strength grows toward full
                    float rayk = (illum - 0.9f) / 0.1f;
                    unsigned rs = fseed ^ 0x5261u;
                    int nray = 9 + (int)(fl_frand(&rs) * 4);
                    DrawCircleV(fp, rpx * 0.22f, (Color){ 244, 244, 238, 170 });
                    for (int k = 0; k < nray; k++) {
                        float a2 = fl_frand(&rs) * 6.2832f;
                        float len = rpx * (1.1f + fl_frand(&rs) * 1.7f);
                        Vector2 dir2 = { cosf(a2), sinf(a2) };
                        // stay inside the limb
                        Vector2 end = { fp.x + dir2.x * len, fp.y + dir2.y * len };
                        float ec = sqrtf((end.x - c.x) * (end.x - c.x) +
                                         (end.y - c.y) * (end.y - c.y));
                        if (ec > R - 2) len *= (R - 2) / (ec + 1e-3f) * 0.9f;
                        Vector2 mid = { fp.x + dir2.x * len * 0.55f,
                                        fp.y + dir2.y * len * 0.55f };
                        unsigned char a1 = (unsigned char)(46 * rayk);
                        DrawLineEx(fp, mid, 1.5f, (Color){ 242, 242, 236, a1 });
                        DrawLineEx(mid, (Vector2){ fp.x + dir2.x * len,
                                                   fp.y + dir2.y * len },
                                   1.1f, (Color){ 242, 242, 236,
                                                  (unsigned char)(a1 / 2) });
                    }
                }
                break;
        }
    }
}



// ---- the observing minigame (SPEC 14 A1): detail spotting in the field ----
// Real details of the primary target emerge over dwell time at staggered,
// deterministic moments (hash of object id + night); near its emergence a
// detail is only perceivable under averted vision. The player clicks where
// the detail actually sits to "note" it; each note raises the log quality,
// a click on empty field adds a bogus note and a penalty.

enum { // placement codes: where the renderer pins each detail
    DT_CORE, DT_EDGE, DT_ELONG, DT_TINT, DT_RESOLVE,    // generic DSO
    DT_LANE, DT_RINGHOLE, DT_LOBES, DT_COMPANION,       // showpieces
    DT_WINGS, DT_TRAPEZIUM, DT_MOTTLE,
    DT_DBL_SPLIT, DT_DBL_COLOR,                         // double stars
    DT_LUN_FEATURE,                                     // lunar features
    DT_JUP_BELTS, DT_JUP_MOONS, DT_SAT_RINGS,           // planets
    DT_MARS_CAP, DT_PHASE,
};

// frame placement context (single-threaded immediate-mode, like the UI)
static float det_cx, det_cy, det_Rpx;

static void ep_det_add(EyepieceState *e, int tag, const char *label) {
    if (e->det_n >= EP_MAX_DETAILS) return;
    EpDetail *dt = &e->det[e->det_n++];
    snprintf(dt->label, sizeof dt->label, "%s", label);
    dt->tag = tag;
    dt->pos = (Vector2){ 0, 0 };
    dt->on_screen = false;
    dt->perceivable = false;
    dt->noted = false;
}

// The renderer pins a detail where it drew the feature this frame.
static void ep_place_i(EyepieceState *e, int i, Vector2 pos) {
    float dx = pos.x - det_cx, dy = pos.y - det_cy;
    if (dx * dx + dy * dy < (det_Rpx - 4) * (det_Rpx - 4)) {
        e->det[i].pos = pos;
        e->det[i].on_screen = true;
    }
}

static void ep_place(EyepieceState *e, int tag, Vector2 pos) {
    for (int i = 0; i < e->det_n; i++)
        if (e->det[i].tag == tag) { ep_place_i(e, i, pos); return; }
}

// Derive tonight's detail set for the primary target: the same conditions
// the renderer uses, so every detail is genuinely on screen when noted.
// Emergence times are staggered across the dwell, shuffled per (id, night).
static void build_details(EyepieceState *e, const Dso *d, const Catalog *cat,
                          const SkyState *sky, const Loadout *l,
                          const Optics *o, float vis, long night, double jd) {
    e->det_dso = d;
    e->det_n = 0;
    e->det_bogus = 0;
    float ap_mm = l->scope->aperture_mm;
    bool gal = !strcmp(d->type, "GAL"), gc = !strcmp(d->type, "GC");
    bool oc = !strcmp(d->type, "OC");
    bool neb = !strcmp(d->type, "PN") || !strcmp(d->type, "EN") ||
               !strcmp(d->type, "SNR");
    if (!strcmp(d->type, "DBL")) {
        long di = d - cat->dbl_dsos;
        if (di >= 0 && di < cat->ndbls) {
            const DoubleStar *db = &cat->dbls[di];
            ep_det_add(e, DT_DBL_SPLIT, "a clean split");
            if (fabsf(db->bv1 - db->bv2) >= 0.35f)
                ep_det_add(e, DT_DBL_COLOR, "a color contrast");
        }
    } else if (!strcmp(d->type, "LUN")) {
        int nf;
        const LunarFeature *lf = solarsys_features(&nf);
        long fi = d - solarsys_feature_dsos();
        if (fi >= 0 && fi < nf) {
            switch (lf[fi].type) {
                case LF_CRATER:
                    ep_det_add(e, DT_LUN_FEATURE, "a sunlit rim");
                    ep_det_add(e, DT_LUN_FEATURE, "a shadow-filled floor");
                    break;
                case LF_MARE:
                    ep_det_add(e, DT_LUN_FEATURE, "a darker basalt floor");
                    break;
                case LF_MTN:
                    ep_det_add(e, DT_LUN_FEATURE, "peaks catching the sun");
                    break;
                case LF_RILLE:
                    ep_det_add(e, DT_LUN_FEATURE, "a thin shadowed groove");
                    break;
                case LF_RAY:
                    ep_det_add(e, DT_LUN_FEATURE, "bright ray streaks");
                    break;
            }
        }
    } else if (!strcmp(d->type, "SOL")) {
        const Dso *base = solarsys_dsos(jd);
        long si = d - base;
        if (si == 3) ep_det_add(e, DT_MARS_CAP, "a polar cap");
        else if (si == 4) {
            ep_det_add(e, DT_JUP_BELTS, "cloud belts");
            ep_det_add(e, DT_JUP_MOONS, "moons in a line");
        } else if (si == 5) ep_det_add(e, DT_SAT_RINGS, "the rings");
        else if (si == 1 || si == 2) ep_det_add(e, DT_PHASE, "a distinct phase");
    } else {
        if (gc && ap_mm >= 150) ep_det_add(e, DT_EDGE, "edges resolve into stars");
        if ((gc || gal) && vis > 1.2f) ep_det_add(e, DT_CORE, "brighter toward the core");
        if (gal && d->maj > d->min * 1.4f) ep_det_add(e, DT_ELONG, "clearly elongated");
        if (oc) ep_det_add(e, DT_RESOLVE, "resolves into stars");
        if (neb && vis > 2) ep_det_add(e, DT_TINT, "faint green-gray tint");
        if ((!strcmp(d->id, "M31") || !strcmp(d->id, "M104") ||
             !strcmp(d->id, "M64")) && ap_mm >= 150)
            ep_det_add(e, DT_LANE, "a dark dust lane");
        if (!strcmp(d->id, "M57")) ep_det_add(e, DT_RINGHOLE, "a dark center");
        if (!strcmp(d->id, "M27")) ep_det_add(e, DT_LOBES, "a two-lobed shape");
        if (!strcmp(d->id, "M51")) {
            ep_det_add(e, DT_COMPANION, "a companion glow");
            if (ap_mm >= 200 && sky->bortle <= 3.5f)
                ep_det_add(e, DT_MOTTLE, "traces of spiral arms");
        }
        if (!strcmp(d->id, "M42")) {
            ep_det_add(e, DT_WINGS, "nebulous wings");
            if (o->mag > 40)
                ep_det_add(e, DT_TRAPEZIUM, "a tight clump of stars");
        }
        if ((!strcmp(d->id, "M33") || !strcmp(d->id, "M101")) &&
            ap_mm >= 200 && sky->bortle <= 3.5f)
            ep_det_add(e, DT_MOTTLE, "patchy mottling");
    }

    // staggered emergence across the dwell (30%..80%), order shuffled
    // deterministically per (object, night): the same night always plays out
    // the same way, and no two details pop at once
    int n = e->det_n;
    if (n == 0) return;
    float slot[EP_MAX_DETAILS];
    for (int i = 0; i < n; i++)
        slot[i] = n == 1 ? 0.45f : 0.30f + 0.50f * i / (n - 1);
    unsigned seed = fl_hash2(hashstr(d->id), (unsigned)night);
    for (int i = n - 1; i > 0; i--) { // seeded Fisher-Yates
        int j = (int)(fl_hash2(seed, (unsigned)i) % (unsigned)(i + 1));
        float t = slot[i]; slot[i] = slot[j]; slot[j] = t;
    }
    for (int i = 0; i < n; i++) e->det[i].emerge = slot[i];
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
    astro_horiz_vec(mnt->aim_az, mnt->aim_alt, p.C);
    double az = mnt->aim_az * D2R, alt = mnt->aim_alt * D2R;
    p.R[0] = -sin(az); p.R[1] = cos(az); p.R[2] = 0;
    p.U[0] = -sin(alt) * cos(az); p.U[1] = -sin(alt) * sin(az); p.U[2] = cos(alt);
    p.cx = fx; p.cy = fy;
    p.scale = fR / (half_deg * D2R);
    for (int i = 0; i < 3; i++)
        p.ceq[i] = (float)(p.C[0] * p.n[i] + p.C[1] * p.e[i] + p.C[2] * p.z[i]);
    p.cullcos = cosf((float)(half_deg * 1.2 * D2R));

    DrawCircleV((Vector2){ fx, fy }, fR + 3, (Color){ 30, 32, 38, 255 });
    DrawCircleV((Vector2){ fx, fy }, fR, (Color){ 10, 12, 17, 255 });
    for (int i = 0; i < cat->nstars; i++) {
        const Star *s = &cat->stars[i];
        if (s->mag > limit) break;
        if (s->v[0] * p.ceq[0] + s->v[1] * p.ceq[1] + s->v[2] * p.ceq[2] <
            p.cullcos)
            continue;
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
        act->sync_clicked = false; act->cycle_scope = 0;
        act->logged_id[0] = 0;
    }
    ui_frame_start();
    ensure_glow_tex();
    Optics o = optics_derive(l, cfg->realistic_orientation);
    int W = GetScreenWidth(), H = GetScreenHeight();
    double cx = (W - RAIL_W) / 2.0, cy = H / 2.0;
    double Rpx = (cx < cy ? cx : cy) - 18.0;

    // ---- input (keyboard; the rail buttons below mirror all of it) ----
    double nudge = o.tfov_deg * 0.25 * GetFrameTime(); // quarter-field per second
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) mount_nudge(mnt, -nudge, 0);
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) mount_nudge(mnt, nudge, 0);
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) mount_nudge(mnt, 0, nudge);
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) mount_nudge(mnt, 0, -nudge);
    if (IsKeyDown(KEY_LEFT_BRACKET)) {
        e->focus_pos -= 0.35f * GetFrameTime();
        audio_focus_tick();
    }
    if (IsKeyDown(KEY_RIGHT_BRACKET)) {
        e->focus_pos += 0.35f * GetFrameTime();
        audio_focus_tick();
    }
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
    bool is_eye = scope_is_eye(l->scope); // naked eye: nothing to focus
    float seeing_px = (float)(sky->seeing_arcsec / 206265.0 * p.scale
                              * cfg->seeing_strength); // settings.cfg scale
    float defocus = is_eye ? 0 : fabsf(e->focus_pos - e->focus_sharp);
    float defocus_px = defocus * defocus * 60.0f * (float)(Rpx / 300.0);
    float blur_px = seeing_px * 0.5f + defocus_px;
    // The dwell clocks only run while the view is actually focused: you can't
    // "observe" a blur. Seeing wobble doesn't count against you; the knob does.
    bool focused = defocus_px < 1.5f;

    // ---- detail spotting state (SPEC 14 A1) ----
    // Details belong to the primary tracked target (the info-card one).
    // The calendar night drives the deterministic emergence stagger.
    long night = fl_night_of(jd); // same night convention as the ledger
    det_cx = (float)cx; det_cy = (float)cy; det_Rpx = (float)Rpx;
    if (jr->ntrack == 0) {
        e->det_dso = NULL;
        e->det_n = 0;
    } else if (jr->track[0].dso != e->det_dso) {
        build_details(e, jr->track[0].dso, cat, sky, l, &o,
                      jr->track[0].vis, night, jd);
    }
    for (int i = 0; i < e->det_n; i++) e->det[i].on_screen = false;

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
        if (vis_pot > 0.25f) {
            float extra = 1.0f;
            if (gaze_in) { // engaged averted gaze speeds the study
                float gd = sqrtf((mouse.x - sc.x) * (mouse.x - sc.x) +
                                 (mouse.y - sc.y) * (mouse.y - sc.y));
                float g = averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                       (float)cfg->averted_gain_mag);
                if (g > 0) extra *= 1.0f + 0.4f * g / 0.6f;
            }
            if (rmaj < 0.04f * Rpx && sky->seeing_arcsec > 3.0f)
                extra *= 0.75f; // small target boiling in poor seeing
            ep_observe(jr, d, vis_pot, dist, Rpx, extra, focused, sim_dt);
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
                fl_frand(&cseed); fl_frand(&cseed);
                float mmag = d->mag + (glob ? 2.8f : 1.0f)
                           + powf(fl_frand(&cseed), glob ? 1.5f : 1.0f) * 4.5f;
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
                float ang = fl_frand(&seed) * 6.2832f;
                float rad = glob ? powf(fl_frand(&seed), 2.0f) : sqrtf(fl_frand(&seed));
                float mmag = d->mag + (glob ? 2.8f : 1.0f)
                           + powf(fl_frand(&seed), glob ? 1.5f : 1.0f) * 4.5f;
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
                ep_place(e, DT_RINGHOLE, sc);
            } else if (!strcmp(d->id, "M27") && rmaj > 7) {
                // the Dumbbell: two lobes north-south
                tint.a = (unsigned char)(amax * 0.55f);
                draw_glow((Vector2){ sc.x, sc.y - rmaj * 0.42f }, rmaj * 0.55f,
                          rmaj * 0.5f, tint);
                draw_glow((Vector2){ sc.x, sc.y + rmaj * 0.42f }, rmaj * 0.55f,
                          rmaj * 0.5f, tint);
                ep_place(e, DT_LOBES, (Vector2){ sc.x, sc.y - rmaj * 0.42f });
            } else if (!strcmp(d->id, "M42") && rmaj > 10) {
                // the Orion Nebula: wings + the Trapezium
                tint.a = (unsigned char)(amax * 0.5f);
                draw_glow((Vector2){ sc.x - rmaj * 0.55f, sc.y + rmaj * 0.3f },
                          rmaj * 0.7f, rmaj * 0.35f, tint);
                draw_glow((Vector2){ sc.x + rmaj * 0.55f, sc.y + rmaj * 0.25f },
                          rmaj * 0.65f, rmaj * 0.33f, tint);
                ep_place(e, DT_WINGS,
                         (Vector2){ sc.x - rmaj * 0.55f, sc.y + rmaj * 0.3f });
                if (o.mag > 40) {
                    ep_place(e, DT_TRAPEZIUM, sc);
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
                ep_place(e, DT_LANE, (Vector2){ sc.x, sc.y + loff });
            } else if (!strcmp(d->id, "M51") && rmaj > 8) {
                // the Whirlpool's companion; spiral arcs in big glass, dark sky
                tint.a = (unsigned char)(amax * 0.75f);
                draw_glow((Vector2){ sc.x, sc.y - rmaj * 1.15f }, rmaj * 0.45f,
                          rmaj * 0.45f, tint);
                ep_place(e, DT_COMPANION, (Vector2){ sc.x, sc.y - rmaj * 1.15f });
                if (ap_mm >= 200 && sky->bortle <= 3.5f) {
                    ep_place(e, DT_MOTTLE,
                             (Vector2){ sc.x + cosf(1.8f) * rmaj * 0.57f,
                                        sc.y + sinf(1.8f) * rmaj * 0.57f });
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
                    float aa = fl_frand(&ms) * 6.283f;
                    float rr2 = (0.3f + fl_frand(&ms) * 0.55f) * rmaj;
                    Vector2 bp = { sc.x + cosf(aa) * rr2,
                                   sc.y + sinf(aa) * rr2 * (rminE / rmaj) };
                    draw_glow(bp, rmaj * 0.18f, rmaj * 0.15f, blob);
                    if (k2 == 0) ep_place(e, DT_MOTTLE, bp);
                }
            }
        }

        // pin the primary target's distributed details (SPEC 14 A1)
        if (d == e->det_dso) {
            unsigned ds = hashstr(d->id) ^ 0xDE7u;
            float ea = fl_frand(&ds) * 6.2832f;
            ep_place(e, DT_CORE, sc);
            ep_place(e, DT_TINT, sc);
            ep_place(e, DT_RESOLVE,
                     (Vector2){ sc.x + cosf(ea) * rmaj * 0.45f,
                                sc.y + sinf(ea) * rmaj * 0.45f });
            ep_place(e, DT_EDGE,
                     (Vector2){ sc.x + cosf(ea) * rmaj * 0.72f,
                                sc.y + sinf(ea) * rmaj * 0.72f });
            ep_place(e, DT_ELONG, (Vector2){ sc.x + rmaj * 0.7f, sc.y });
        }
    }

    // ---- stars (sorted by mag; averted vision can reach 0.6 past the limit) ----
    for (int i = 0; i < cat->nstars; i++) {
        const Star *s = &cat->stars[i];
        if (s->mag + star_loss > t_limit + (float)cfg->averted_gain_mag) break;
        // one dot product rejects the ~99% of the sky outside the field
        if (s->v[0] * p.ceq[0] + s->v[1] * p.ceq[1] + s->v[2] * p.ceq[2] <
            p.cullcos)
            continue;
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
        Color c = ui_star_color(s->bv);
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
                    float ur = fl_frand(&seed), ud = fl_frand(&seed), um = fl_frand(&seed);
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
                                             sol[i].illum, u_moon);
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
                    ep_observe(jr, &fd2[k], lf2[k].type == LF_RILLE ? 1.2f : 2.0f,
                               fdist, Rpx, 1.0f, focused, sim_dt);
                    if (&fd2[k] == e->det_dso) {
                        // lunar details sit on the feature, nudged apart so a
                        // crater's rim and shadow are two distinct clicks
                        float rpx2 = lf2[k].size_km * 0.5f / 1737.4f * R;
                        if (rpx2 > 40) rpx2 = 40;
                        for (int dk = 0; dk < e->det_n; dk++) {
                            float side = dk == 0 ? 0.55f : -0.55f;
                            ep_place_i(e, dk, (Vector2){
                                fp.x + e_moon.x * rpx2 * side * (e->det_n > 1),
                                fp.y + e_moon.y * rpx2 * side * (e->det_n > 1) });
                        }
                    }
                }
            } else if (i == 1 || i == 2) { // Mercury, Venus: phases
                float R = pr < 1.2f ? 1.2f : pr;
                Color litc = i == 2 ? (Color){ 250, 246, 228, 255 }
                                    : (Color){ 205, 200, 195, 255 };
                ep_draw_phase_disk(sc, R, sundir, sol[i].illum, litc,
                                   (Color){ 28, 29, 33, 255 });
                if (&sdso[i] == e->det_dso && R > 4)
                    ep_place(e, DT_PHASE,
                             (Vector2){ sc.x - sundir.x * R * 0.5f,
                                        sc.y - sundir.y * R * 0.5f });
            } else if (i == 3) { // Mars
                float R = pr < 1.2f ? 1.2f : pr;
                // #21 orange: albedo features and the cap gain contrast,
                // the disk dims slightly (same pattern as UHC on nebulae)
                bool org = l->filter == FILT_ORANGE;
                DrawCircleV(sc, R, org ? (Color){ 212, 110, 60, 255 }
                                       : (Color){ 226, 130, 80, 255 });
                if (R > 6) {
                    DrawCircleV((Vector2){ sc.x, sc.y - R * 0.7f }, R * 0.22f,
                                (Color){ 240, 238, 235,
                                         (unsigned char)(org ? 255 : 230) });
                    ep_place(e, DT_MARS_CAP, (Vector2){ sc.x, sc.y - R * 0.7f });
                }
                if (R > 6 && org) // Syrtis-like dusky shading pops in orange
                    DrawCircleV((Vector2){ sc.x + R * 0.25f, sc.y + R * 0.15f },
                                R * 0.4f, (Color){ 160, 85, 50, 120 });
            } else if (i == 4) { // Jupiter + Galilean moons
                float R = pr < 2 ? 2 : pr;
                bool org = l->filter == FILT_ORANGE;
                DrawCircleV(sc, R, org ? (Color){ 222, 200, 158, 255 }
                                       : (Color){ 236, 222, 192, 255 });
                if (R > 5) {
                    unsigned char ba = org ? 255 : 200; // belt contrast
                    DrawRectangle((int)(sc.x - R * 0.9f), (int)(sc.y - R * 0.45f),
                                  (int)(R * 1.8f), (int)(R * 0.22f),
                                  (Color){ 176, 144, 116, ba });
                    DrawRectangle((int)(sc.x - R * 0.95f), (int)(sc.y + R * 0.18f),
                                  (int)(R * 1.9f), (int)(R * 0.2f),
                                  (Color){ 176, 144, 116,
                                           (unsigned char)(ba - 10) });
                    ep_place(e, DT_JUP_BELTS,
                             (Vector2){ sc.x, sc.y - R * 0.34f });
                }
                float gxy[4][2];
                solarsys_galilean(jd, gxy);
                bool moon_pinned = false;
                for (int g = 0; g < 4; g++) {
                    float gx2 = -gxy[g][0], gy2 = gxy[g][1]; // +west -> screen east flip
                    if (gx2 * gx2 + gy2 * gy2 < 1.1f * 1.1f) continue; // on the disk
                    Vector2 mp2 = { sc.x + (east.x * gx2 + north.x * gy2) * R,
                                    sc.y + (east.y * gx2 + north.y * gy2) * R };
                    DrawCircleV(mp2, 1.4f, (Color){ 235, 235, 228, 240 });
                    if (!moon_pinned && &sdso[i] == e->det_dso) {
                        ep_place(e, DT_JUP_MOONS, mp2);
                        moon_pinned = true;
                    }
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
                    ep_place(e, DT_SAT_RINGS,
                             (Vector2){ sc.x + east.x * 1.8f * R,
                                        sc.y + east.y * 1.8f * R });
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
            ep_observe(jr, &sdso[i], SOLVIS[i], dist, Rpx, 1.0f, focused, sim_dt);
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
                    if (vis_pot > 0.25f)
                        ep_observe(jr, cm, vis_pot, dist, Rpx, 1.0f, focused, sim_dt);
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
        Color c2 = ui_star_color(db->bv2);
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
        ep_observe(jr, &cat->dbl_dsos[i], vis, dist, Rpx, 1.0f, focused, sim_dt);
        if (&cat->dbl_dsos[i] == e->det_dso) {
            ep_place(e, DT_DBL_SPLIT, comp);
            ep_place(e, DT_DBL_COLOR,
                     (Vector2){ (sc.x + comp.x) * 0.5f, (sc.y + comp.y) * 0.5f });
        }
    }

    // field stop + mask outside the circle
    DrawRing((Vector2){ (float)cx, (float)cy }, (float)Rpx, (float)Rpx + 2400.0f,
             0, 360, 64, (Color){ 8, 8, 9, 255 });
    DrawCircleLines((int)cx, (int)cy, (float)Rpx, (Color){ 40, 40, 44, 255 });

    if (gaze_in) // gaze marker (averted-vision aid)
        DrawCircleLines((int)mouse.x, (int)mouse.y, 9, (Color){ 120, 60, 60, 90 });

    // ---- sketching (SPEC 14 A2): freehand strokes over the live view ----
    static bool sk_pen_down = false;
    if (e->sketch_open) {
        sketch_draw(&e->sketch, (Vector2){ (float)cx, (float)cy }, (float)Rpx,
                    (Color){ 205, 208, 215, 175 }, 1.4f);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && gaze_in)
            sk_pen_down = sketch_stroke_begin(&e->sketch);
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && gaze_in && sk_pen_down &&
            e->sketch.nstrokes > 0) {
            float ux = (mouse.x - (float)cx) / (float)Rpx;
            float uy = (mouse.y - (float)cy) / (float)Rpx;
            int last = e->sketch.npts - 1;
            int st = e->sketch.start[e->sketch.nstrokes - 1];
            bool fresh = e->sketch.npts == st; // first point of this stroke
            if (fresh || (e->sketch.x[last] - ux) * (e->sketch.x[last] - ux) +
                         (e->sketch.y[last] - uy) * (e->sketch.y[last] - uy) >
                         0.006f * 0.006f)
                sketch_stroke_point(&e->sketch, ux, uy);
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) sk_pen_down = false;
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) sketch_undo(&e->sketch);
        const char *skmsg = "SKETCHING  -  draw in the field, right-click undoes a stroke";
        DrawText(skmsg, (int)cx - MeasureText(skmsg, 10) / 2, 48, 10,
                 (Color){ 200, 195, 170, 200 });
    } else {
        sk_pen_down = false;
    }

    // ---- detail spotting (SPEC 14 A1): perception, shimmer, noting ----
    if (e->det_dso && !e->sketch_open) {
        float dfrac = 0;
        for (int i = 0; i < jr->ntrack; i++)
            if (jr->track[i].dso == e->det_dso)
                dfrac = (float)(jr->track[i].dwell_s / jr->dwell_need_s);
        for (int k = 0; k < e->det_n; k++) {
            EpDetail *dt = &e->det[k];
            bool per = dt->on_screen && focused && dfrac >= dt->emerge;
            float g = 0;
            if (per && gaze_in) {
                float gd = sqrtf((mouse.x - dt->pos.x) * (mouse.x - dt->pos.x) +
                                 (mouse.y - dt->pos.y) * (mouse.y - dt->pos.y));
                g = averted_gain(gd, (float)Rpx, l->ep->afov_deg,
                                 (float)cfg->averted_gain_mag);
            }
            // fresh out of the dark: only averted vision teases it out;
            // it firms up for direct view a little deeper into the dwell
            if (per && dfrac < dt->emerge + 0.15f && g < 0.08f) per = false;
            dt->perceivable = per;
            if (per && !dt->noted && g > 0.08f) {
                // the faintest affordance: an averted-vision shimmer
                float pulse = 0.5f + 0.5f * sinf(e->wobble_t * 2.1f + k * 2.3f);
                DrawCircleLines((int)dt->pos.x, (int)dt->pos.y,
                                10.0f + pulse * 3.0f,
                                (Color){ 190, 196, 210,
                                         (unsigned char)(14 + pulse * 16) });
            }
        }
        if (gaze_in && e->det_n > 0 &&
            IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            int hit = -1;
            bool near_known = false;
            float best = 40.0f; // generous: you point roughly, not surgically
            for (int k = 0; k < e->det_n; k++) {
                float dx2 = mouse.x - e->det[k].pos.x;
                float dy2 = mouse.y - e->det[k].pos.y;
                float dd = sqrtf(dx2 * dx2 + dy2 * dy2);
                if (e->det[k].on_screen && e->det[k].noted && dd < 40.0f)
                    near_known = true; // re-pointing at a noted detail: no-op
                if (!e->det[k].perceivable || e->det[k].noted) continue;
                if (dd < best) { best = dd; hit = k; }
            }
            if (hit >= 0) {
                e->det[hit].noted = true;
                audio_log_scratch(); // soft pencil scratch: noted
            } else if (!near_known) {
                e->det_bogus++; // noted something that isn't there
                audio_click();  // hesitant: that may not have been real
            }
        }
    }

    if (l->scope->fixed_mag <= 0) // finders ride on telescopes only
        ep_draw_finder(cat, cfg, mnt, jd, sky,
                       ACC_HAS(owned_acc, ACC_FINDER_9X50) ? 2
                       : ACC_HAS(owned_acc, ACC_TELRAD) ? 1 : 0);

    // ---- logging + right rail (all clickable) ----
    journal_frame_end(jr);
    long earned = 0;
    bool log_first = false; // any first-time log this frame (for the stinger)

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
    // display clamp (14.C5): in daylight the photometric numbers are
    // meaningless (lim mag -60, sky -124) — say what the eye would say
    if (sky->sun_alt_deg > -6.0) {
        DrawText(TextFormat("exit pupil %.1f mm   sky too bright", o.exit_pupil_mm), rx, ty, 10, lab); ty += 13;
        DrawText(TextFormat("seeing %.1f\"", sky->seeing_arcsec), rx, ty, 10, lab); ty += 18;
    } else {
        DrawText(TextFormat("exit pupil %.1f mm   lim mag %.1f", o.exit_pupil_mm, t_limit), rx, ty, 10, lab); ty += 13;
        DrawText(TextFormat("sky %.1f   seeing %.1f\"", bg_sb, sky->seeing_arcsec), rx, ty, 10, lab); ty += 18;
    }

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
                // quality multiplier: details noted in the field (A1) and a
                // sketch attached tonight (A2) — same 0.6..2.0 range the old
                // quiz used, so the CSV quality column reads the same
                float mult = 1.0f;
                if (just == e->det_dso && e->det_n > 0) {
                    for (int k = 0; k < e->det_n; k++)
                        if (e->det[k].noted) mult += 0.3f;
                    mult -= 0.25f * e->det_bogus;
                }
                if (ep_sketch_tonight(e, just->id, night)) mult *= 1.15f;
                if (mult < 0.6f) mult = 0.6f;
                if (mult > 2.0f) mult = 2.0f;
                if (!journal_ever_logged(jr, just->id)) log_first = true;
                earned += journal_log_i(jr, i, jd, l, sky->bortle,
                                        sky->seeing_arcsec, mult);
                if (act) // the caller needs the id, not a CSV re-read
                    snprintf(act->logged_id, sizeof act->logged_id, "%s",
                             just->id);
                if (just == e->det_dso) e->det_dso = NULL; // rebuild next frame
                i--; // entry removed; re-examine this slot
                ty += 30;
                continue;
            }
        } else {
            DrawText(!focused ? "out of focus"
                              : TextFormat("observing %s... x%.1f",
                                           jr->track[i].dso->id, jr->track[i].rate),
                     rx + 28, ty + 8, 10,
                     !focused ? (Color){ 220, 130, 90, 255 } : lab);
        }
        ty += 30;
    }
    ty += 4;
    // sketch controls (A2): sketch the field while a dwell runs
    if (!e->sketch_open && jr->ntrack > 0) {
        if (ui_button((Rectangle){ (float)rx, (float)ty, (float)rw, 24 },
                      "Sketch this field")) {
            e->sketch_open = true;
            snprintf(e->sketch_id, sizeof e->sketch_id, "%s",
                     jr->track[0].dso->id);
            char sp[96]; // resume tonight's sketch of this target, if any
            sketch_path(sp, sizeof sp, e->sketch_id, night);
            if (!FileExists(sp) || !sketch_load(&e->sketch, sp))
                sketch_clear(&e->sketch);
        }
        ty += 30;
    } else if (e->sketch_open) {
        if (ui_button((Rectangle){ (float)rx, (float)ty, 70, 24 }, "Done")) {
            if (e->sketch.nstrokes > 0 &&
                sketch_save(&e->sketch, e->sketch_id, night, jd)) {
                e->sk_cache_have = -1; // refresh the sketch-exists cache
                audio_log_scratch();   // pencil down: sketch saved
            }
            e->sketch_open = false;
        }
        if (ui_button((Rectangle){ (float)(rx + 76), (float)ty, 70, 24 }, "Undo"))
            sketch_undo(&e->sketch);
        if (ui_button((Rectangle){ (float)(rx + 152), (float)ty, 70, 24 }, "Cancel"))
            e->sketch_open = false;
        ty += 30;
    }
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
        if (jr->special_id[0] && !strcmp(d->id, jr->special_id)) {
            DrawText(TextFormat("TONIGHT'S SPECIAL  x%.1f RP", jr->special_mult),
                     rx, ty, 10, (Color){ 235, 210, 140, 255 });
            ty += 13;
        }
        if (d->common[0]) {
            DrawText(d->common, rx, ty, 10, lab);
            ty += 13;
        }
        if (!strcmp(d->type, "DBL")) {
            long di = d - cat->dbl_dsos;
            if (di >= 0 && di < cat->ndbls) {
                const DoubleStar *db = &cat->dbls[di];
                int ci = catalog_nearest_con(cat, d);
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
            int ci = catalog_nearest_con(cat, d);
            DrawText(TextFormat("%s in %s", catalog_type_name(d->type),
                                ci >= 0 ? cat->cons[ci].name : "?"), rx, ty, 10, lab);
            ty += 13;
            DrawText(TextFormat("mag %.1f  %.0f' x %.0f'", d->mag, d->maj, d->min),
                     rx, ty, 10, lab);
            ty += 13;
        }
        // field notes: details noted during this dwell + sketch status (A1/A2)
        if (e->det_dso == d) {
            ty += 2;
            for (int k = 0; k < e->det_n; k++) {
                if (!e->det[k].noted) continue;
                DrawText(TextFormat("noted: %s", e->det[k].label), rx, ty, 10,
                         (Color){ 150, 190, 150, 255 });
                ty += 12;
            }
            if (e->det_bogus > 0) {
                DrawText(TextFormat("%d doubtful note%s", e->det_bogus,
                                    e->det_bogus == 1 ? "" : "s"),
                         rx, ty, 10, (Color){ 200, 130, 100, 255 });
                ty += 12;
            }
        }
        if (ep_sketch_tonight(e, d->id, night)) {
            DrawText("sketch attached (x1.15)", rx, ty, 10,
                     (Color){ 235, 210, 140, 255 });
            ty += 12;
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
    DrawText(TextFormat("aim alt %.0f az %.0f   1x real time   |   H: controls",
                        mnt->aim_alt, mnt->aim_az),
             14, H - 22, 10, (Color){ 150, 150, 165, 200 });
    if (earned > 0) {
        audio_log_scratch();
        if (log_first) audio_sting_first();
        else if (jr->last_best_view || jr->last_seasonal) audio_sting_best();
        else audio_ding();
    }
    if (jr->last_seasonal) { // stinger: first log of a new apparition
        jr->last_seasonal = false;
        e->stinger_t = 2.6f;
        e->stinger_msg = "FIRST OF THE SEASON";
        jr->last_best_view = false; // one banner per log
    }
    if (jr->last_best_view) { // stinger: this log beat the personal best
        jr->last_best_view = false;
        e->stinger_t = 2.6f;
        e->stinger_msg = "BEST VIEW YET";
    }
    if (e->stinger_t > 0) {
        e->stinger_t -= GetFrameTime();
        float fade = e->stinger_t > 2.0f ? 1.0f : e->stinger_t / 2.0f;
        const char *msg = e->stinger_msg ? e->stinger_msg : "BEST VIEW YET";
        DrawText(msg, (int)cx - MeasureText(msg, 26) / 2, 84, 26,
                 (Color){ 235, 210, 140, (unsigned char)(255 * fade) });
    }

    return earned;
}
