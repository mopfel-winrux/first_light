#ifndef UI_H
#define UI_H

#include "raylib.h"
#include <stdbool.h>

// Tiny immediate-mode widgets, dark-red-adapted styling.

bool ui_button(Rectangle r, const char *label);        // true on click
bool ui_button_held(Rectangle r, const char *label);   // true while held
// Clickable list row; draws selection/hover background. True on click.
bool ui_row(Rectangle r, const char *label, const char *right, bool selected,
            Color label_color);
// Draggable horizontal slider; returns true while being dragged.
bool ui_slider(Rectangle track, float *value);
// True if the mouse is over any rect a widget drew this frame (reset each frame).
bool ui_mouse_over_ui(void);
void ui_frame_start(void);
// Display tint for a star's B-V color index (shared by chart + eyepiece).
Color ui_star_color(float bv);

#endif
