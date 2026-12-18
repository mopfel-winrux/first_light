#include "sketch.h"
#include "astro.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Plain-text stroke files: a human can open their own sketches. Format:
//   # First Light sketch v1
//   id M42
//   night 2461760
//   date 2026-12-19
//   s x y x y x y ...        (one line per stroke, unit-circle coords)

void sketch_clear(Sketch *s) {
    s->nstrokes = 0;
    s->npts = 0;
    s->date[0] = 0;
}

bool sketch_stroke_begin(Sketch *s) {
    if (s->nstrokes >= SKETCH_MAX_STROKES || s->npts >= SKETCH_MAX_POINTS)
        return false;
    s->start[s->nstrokes] = s->npts;
    s->count[s->nstrokes] = 0;
    s->nstrokes++;
    return true;
}

bool sketch_stroke_point(Sketch *s, float ux, float uy) {
    if (s->nstrokes == 0 || s->npts >= SKETCH_MAX_POINTS) return false;
    s->x[s->npts] = ux;
    s->y[s->npts] = uy;
    s->npts++;
    s->count[s->nstrokes - 1]++;
    return true;
}

void sketch_undo(Sketch *s) {
    if (s->nstrokes == 0) return;
    s->nstrokes--;
    s->npts = s->start[s->nstrokes];
}

void sketch_path(char *buf, int n, const char *id, long night) {
    snprintf(buf, (size_t)n, "sketches/%s_%ld.txt", id, night);
}

bool sketch_exists(const char *id, long night) {
    char p[96];
    sketch_path(p, sizeof p, id, night);
    return FileExists(p);
}

bool sketch_save(const Sketch *s, const char *id, long night, double jd) {
    MakeDirectory("sketches"); // no-op when it already exists
    char p[96];
    sketch_path(p, sizeof p, id, night);
    FILE *f = fopen(p, "w");
    if (!f) return false;
    int y, mo, d, h, mi, se;
    astro_jd_to_civil(jd, &y, &mo, &d, &h, &mi, &se);
    fprintf(f, "# First Light sketch v1\nid %s\nnight %ld\ndate %04d-%02d-%02d\n",
            id, night, y, mo, d);
    for (int k = 0; k < s->nstrokes; k++) {
        if (s->count[k] < 2) continue;
        fputc('s', f);
        for (int i = s->start[k]; i < s->start[k] + s->count[k]; i++)
            fprintf(f, " %.4f %.4f", (double)s->x[i], (double)s->y[i]);
        fputc('\n', f);
    }
    fclose(f);
    return true;
}

bool sketch_load(Sketch *s, const char *path) {
    sketch_clear(s);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char *line = malloc(SKETCH_MAX_POINTS * 20 + 64);
    if (!line) { fclose(f); return false; }
    while (fgets(line, SKETCH_MAX_POINTS * 20 + 64, f)) {
        if (!strncmp(line, "date ", 5)) {
            snprintf(s->date, sizeof s->date, "%.10s", line + 5);
        } else if (line[0] == 's' && (line[1] == ' ' || line[1] == '\t')) {
            if (!sketch_stroke_begin(s)) break;
            char *c = line + 1;
            for (;;) {
                char *end;
                float ux = strtof(c, &end);
                if (end == c) break;
                c = end;
                float uy = strtof(c, &end);
                if (end == c) break;
                c = end;
                if (!sketch_stroke_point(s, ux, uy)) break;
            }
            if (s->count[s->nstrokes - 1] < 2) sketch_undo(s);
        }
    }
    free(line);
    fclose(f);
    return s->nstrokes > 0;
}

long sketch_find_latest(const char *id, char *path_out, int n) {
    long best = -1;
    if (!DirectoryExists("sketches")) return -1;
    FilePathList fl = LoadDirectoryFiles("sketches");
    size_t idl = strlen(id);
    for (unsigned i = 0; i < fl.count; i++) {
        const char *base = GetFileName(fl.paths[i]);
        if (strncmp(base, id, idl) || base[idl] != '_') continue;
        long night = strtol(base + idl + 1, NULL, 10);
        if (night > best && strstr(base, ".txt")) {
            best = night;
            snprintf(path_out, (size_t)n, "sketches/%s", base);
        }
    }
    UnloadDirectoryFiles(fl);
    return best;
}

void sketch_draw(const Sketch *s, Vector2 c, float R, Color col, float thick) {
    for (int k = 0; k < s->nstrokes; k++) {
        for (int i = s->start[k]; i < s->start[k] + s->count[k] - 1; i++) {
            Vector2 a = { c.x + s->x[i] * R, c.y + s->y[i] * R };
            Vector2 b = { c.x + s->x[i + 1] * R, c.y + s->y[i + 1] * R };
            DrawLineEx(a, b, thick, col);
        }
    }
}

bool sketch_export_png(const Sketch *s, const char *id, long night) {
    const int SZ = 512;
    RenderTexture2D rt = LoadRenderTexture(SZ, SZ);
    if (rt.id == 0) return false;
    BeginTextureMode(rt);
    ClearBackground((Color){ 14, 15, 19, 255 });
    Vector2 c = { SZ / 2.0f, SZ / 2.0f };
    float R = SZ / 2.0f - 24.0f;
    DrawCircleLines((int)c.x, (int)c.y, R, (Color){ 90, 94, 104, 255 });
    sketch_draw(s, c, R, (Color){ 215, 218, 226, 255 }, 2.0f);
    DrawText(id, 16, SZ - 30, 20, (Color){ 170, 178, 195, 255 });
    if (s->date[0])
        DrawText(s->date, SZ - 16 - MeasureText(s->date, 20), SZ - 30, 20,
                 (Color){ 170, 178, 195, 255 });
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img); // render textures come back upside down
    char out[96];
    // raylib writes relative to the CWD — same convention as the save files.
    snprintf(out, sizeof out, "sketch_%s_%ld.png", id, night);
    bool ok = ExportImage(img, out);
    UnloadImage(img);
    UnloadRenderTexture(rt);
    return ok;
}
