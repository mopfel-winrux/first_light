#ifndef SKETCH_H
#define SKETCH_H

#include "raylib.h"
#include <stdbool.h>

// Eyepiece sketching (SPEC 14 A2): freehand strokes drawn over the live view,
// stored as plain text next to the save files (sketches/<id>_<night>.txt).
// Points live in unit-circle coordinates (field center 0,0; field stop r=1)
// so the journal can redraw a sketch at any size.

#define SKETCH_MAX_STROKES 64
#define SKETCH_MAX_POINTS 4096

typedef struct {
    int nstrokes;
    int start[SKETCH_MAX_STROKES]; // index of each stroke's first point
    int count[SKETCH_MAX_STROKES];
    float x[SKETCH_MAX_POINTS], y[SKETCH_MAX_POINTS];
    int npts;
    char date[20]; // "YYYY-MM-DD" (filled on save/load)
} Sketch;

void sketch_clear(Sketch *s);
bool sketch_stroke_begin(Sketch *s);                     // false when full
bool sketch_stroke_point(Sketch *s, float ux, float uy); // append to last
void sketch_undo(Sketch *s);                             // drop last stroke

// sketches/<id>_<night>.txt — game-dir relative, like the save files.
void sketch_path(char *buf, int n, const char *id, long night);
bool sketch_exists(const char *id, long night);
bool sketch_save(const Sketch *s, const char *id, long night, double jd);
bool sketch_load(Sketch *s, const char *path);
// Newest sketch file for id; fills path_out, returns its night (-1 = none).
long sketch_find_latest(const char *id, char *path_out, int n);

// Redraw strokes mapped onto a circle at c with radius R.
void sketch_draw(const Sketch *s, Vector2 c, float R, Color col, float thick);
// Render to sketch_<id>_<night>.png next to the save files. True on success.
bool sketch_export_png(const Sketch *s, const char *id, long night);

#endif
