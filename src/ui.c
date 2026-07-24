#include "ui.h"
#include "audio.h"

static bool g_over_ui = false;

void ui_frame_start(void) { g_over_ui = false; }
bool ui_mouse_over_ui(void) { return g_over_ui; }

static bool hover(Rectangle r) {
    bool h = CheckCollisionPointRec(GetMousePosition(), r);
    if (h) g_over_ui = true;
    return h;
}

bool ui_button(Rectangle r, const char *label) {
    bool h = hover(r);
    bool down = h && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    DrawRectangleRec(r, down ? (Color){ 60, 46, 46, 255 }
                            : h ? (Color){ 46, 52, 66, 255 }
                                : (Color){ 32, 36, 48, 255 });
    DrawRectangleLinesEx(r, 1, h ? (Color){ 200, 110, 90, 255 }
                                 : (Color){ 90, 98, 118, 255 });
    int fs = r.height >= 30 ? 14 : 10;
    int tw = MeasureText(label, fs);
    DrawText(label, (int)(r.x + (r.width - tw) / 2),
             (int)(r.y + (r.height - fs) / 2), fs,
             h ? RAYWHITE : (Color){ 200, 206, 220, 255 });
    bool clicked = h && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    if (clicked) audio_click();
    return clicked;
}

bool ui_button_held(Rectangle r, const char *label) {
    bool h = hover(r);
    bool held = h && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    DrawRectangleRec(r, held ? (Color){ 70, 52, 50, 255 }
                             : h ? (Color){ 46, 52, 66, 255 }
                                 : (Color){ 32, 36, 48, 255 });
    DrawRectangleLinesEx(r, 1, (Color){ 90, 98, 118, 255 });
    int fs = 12;
    int tw = MeasureText(label, fs);
    DrawText(label, (int)(r.x + (r.width - tw) / 2),
             (int)(r.y + (r.height - fs) / 2), fs, (Color){ 200, 206, 220, 255 });
    return held;
}

bool ui_row(Rectangle r, const char *label, const char *right, bool selected,
            Color label_color) {
    bool h = hover(r);
    if (selected)
        DrawRectangleRec(r, (Color){ 44, 40, 52, 255 });
    else if (h)
        DrawRectangleRec(r, (Color){ 36, 40, 52, 255 });
    if (selected)
        DrawRectangleLinesEx(r, 1, (Color){ 200, 110, 90, 200 });
    DrawText(label, (int)r.x + 8, (int)(r.y + (r.height - 10) / 2), 10, label_color);
    if (right) {
        int tw = MeasureText(right, 10);
        DrawText(right, (int)(r.x + r.width - tw - 8),
                 (int)(r.y + (r.height - 10) / 2), 10, label_color);
    }
    return h && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
}

bool ui_slider(Rectangle track, float *value) {
    Rectangle hit = { track.x - 4, track.y - 8, track.width + 8, track.height + 16 };
    bool h = hover(hit);
    DrawRectangleRec(track, (Color){ 40, 44, 52, 255 });
    float x = track.x + *value * (track.width - 4);
    DrawRectangle((int)x, (int)track.y - 3, 4, (int)track.height + 6,
                  h ? RAYWHITE : (Color){ 200, 206, 220, 255 });
    if (h && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        *value = (GetMousePosition().x - track.x) / (track.width - 4);
        if (*value < 0) *value = 0;
        if (*value > 1) *value = 1;
        return true;
    }
    return false;
}

Color ui_star_color(float bv) {
    if (bv < 0.0f)  return (Color){ 180, 198, 255, 255 };
    if (bv < 0.3f)  return (Color){ 215, 224, 255, 255 };
    if (bv < 0.6f)  return (Color){ 248, 247, 255, 255 };
    if (bv < 1.0f)  return (Color){ 255, 244, 214, 255 };
    if (bv < 1.5f)  return (Color){ 255, 221, 180, 255 };
    return (Color){ 255, 189, 150, 255 };
}
