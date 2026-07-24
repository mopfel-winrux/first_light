#include "catalog.h"
#include "astro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Split a CSV line in place. Handles empty fields; no quoted fields in our data.
static int csv_split(char *line, char **out, int max) {
    int n = 0;
    char *p = line;
    while (n < max) {
        out[n++] = p;
        char *c = strchr(p, ',');
        if (!c) break;
        *c = 0;
        p = c + 1;
    }
    // strip trailing newline from last field
    char *e = out[n - 1] + strlen(out[n - 1]);
    while (e > out[n - 1] && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
    return n;
}

static FILE *open_data(const char *dir, const char *file) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    FILE *f = fopen(path, "r");
    if (!f) fprintf(stderr, "catalog: cannot open %s\n", path);
    return f;
}

static int count_lines(FILE *f) {
    int n = 0;
    char buf[512];
    while (fgets(buf, sizeof buf, f)) n++;
    rewind(f);
    return n > 0 ? n - 1 : 0; // minus header
}

static void copy_field(char *dst, int cap, const char *src) {
    snprintf(dst, cap, "%s", src);
}

bool catalog_load(Catalog *cat, const char *datadir) {
    memset(cat, 0, sizeof *cat);
    char line[512];
    char *f[12];

    FILE *fp = open_data(datadir, "stars.csv");
    if (!fp) return false;
    cat->stars = malloc(sizeof(Star) * count_lines(fp));
    if (!fgets(line, sizeof line, fp)) { fclose(fp); return false; } // header
    while (fgets(line, sizeof line, fp)) {
        if (csv_split(line, f, 6) < 6) continue;
        Star *s = &cat->stars[cat->nstars];
        s->hr = atoi(f[0]);
        s->ra = (float)atof(f[1]);
        s->dec = (float)atof(f[2]);
        s->mag = (float)atof(f[3]);
        s->bv = (float)atof(f[4]);
        copy_field(s->name, sizeof s->name, f[5]);
        astro_radec_to_vec(s->ra, s->dec, s->v);
        cat->nstars++;
    }
    fclose(fp);

    fp = open_data(datadir, "constellation_lines.csv");
    if (!fp) return false;
    cat->segs = malloc(sizeof(ConSeg) * count_lines(fp));
    if (!fgets(line, sizeof line, fp)) { fclose(fp); return false; }
    while (fgets(line, sizeof line, fp)) {
        if (csv_split(line, f, 5) < 5) continue;
        ConSeg *s = &cat->segs[cat->nsegs];
        copy_field(s->con, sizeof s->con, f[0]);
        astro_radec_to_vec(atof(f[1]), atof(f[2]), s->v1);
        astro_radec_to_vec(atof(f[3]), atof(f[4]), s->v2);
        cat->nsegs++;
    }
    fclose(fp);

    fp = open_data(datadir, "constellation_names.csv");
    if (!fp) return false;
    cat->cons = malloc(sizeof(ConName) * count_lines(fp));
    if (!fgets(line, sizeof line, fp)) { fclose(fp); return false; }
    while (fgets(line, sizeof line, fp)) {
        if (csv_split(line, f, 4) < 4) continue;
        ConName *c = &cat->cons[cat->ncons];
        copy_field(c->con, sizeof c->con, f[0]);
        copy_field(c->name, sizeof c->name, f[1]);
        astro_radec_to_vec(atof(f[2]), atof(f[3]), c->v);
        cat->ncons++;
    }
    fclose(fp);

    fp = open_data(datadir, "dso.csv");
    if (!fp) return false;
    cat->dsos = malloc(sizeof(Dso) * count_lines(fp));
    if (!fgets(line, sizeof line, fp)) { fclose(fp); return false; }
    while (fgets(line, sizeof line, fp)) {
        if (csv_split(line, f, 9) < 9) continue;
        Dso *d = &cat->dsos[cat->ndsos];
        copy_field(d->id, sizeof d->id, f[0]);
        copy_field(d->desig, sizeof d->desig, f[1]);
        copy_field(d->common, sizeof d->common, f[2]);
        copy_field(d->type, sizeof d->type, f[3]);
        d->mag = (float)atof(f[4]);
        d->ra = (float)atof(f[5]);
        d->dec = (float)atof(f[6]);
        d->maj = (float)atof(f[7]);
        d->min = (float)atof(f[8]);
        astro_radec_to_vec(d->ra, d->dec, d->v);
        cat->ndsos++;
    }
    fclose(fp);

    // double stars (optional file; game works without it)
    fp = open_data(datadir, "doubles.csv");
    if (fp) {
        int n = count_lines(fp);
        cat->dbls = malloc(sizeof(DoubleStar) * n);
        cat->dbl_dsos = malloc(sizeof(Dso) * n);
        if (fgets(line, sizeof line, fp)) {
            while (fgets(line, sizeof line, fp)) {
                if (csv_split(line, f, 9) < 9) continue;
                DoubleStar *db = &cat->dbls[cat->ndbls];
                copy_field(db->name, sizeof db->name, f[0]);
                db->ra = (float)atof(f[1]);
                db->dec = (float)atof(f[2]);
                db->mag1 = (float)atof(f[3]);
                db->mag2 = (float)atof(f[4]);
                db->sep_arcsec = (float)atof(f[5]);
                db->pa_deg = (float)atof(f[6]);
                db->bv1 = (float)atof(f[7]);
                db->bv2 = (float)atof(f[8]);
                astro_radec_to_vec(db->ra, db->dec, db->v);
                Dso *d = &cat->dbl_dsos[cat->ndbls];
                memset(d, 0, sizeof *d);
                snprintf(d->id, sizeof d->id, "%s", db->name);
                snprintf(d->type, sizeof d->type, "DBL");
                d->mag = db->mag1;
                d->ra = db->ra;
                d->dec = db->dec;
                d->maj = db->sep_arcsec / 60.0f;
                d->min = d->maj;
                memcpy(d->v, db->v, sizeof d->v);
                cat->ndbls++;
            }
        }
        fclose(fp);
    }

    cat->nmessier = 0;
    while (cat->nmessier < cat->ndsos && cat->dsos[cat->nmessier].id[0] == 'M')
        cat->nmessier++;

    // resolve each segment's constellation index (lines gate on knowledge)
    for (int i = 0; i < cat->nsegs; i++) {
        cat->segs[i].con_idx = -1;
        for (int c = 0; c < cat->ncons; c++)
            if (!strcmp(cat->segs[i].con, cat->cons[c].con)) {
                cat->segs[i].con_idx = c;
                break;
            }
    }

    return cat->nstars > 8000 && cat->nsegs > 500 && cat->ndsos >= 110;
}

void catalog_free(Catalog *cat) {
    free(cat->stars); free(cat->segs); free(cat->cons); free(cat->dsos);
    free(cat->dbls); free(cat->dbl_dsos);
    memset(cat, 0, sizeof *cat);
}

int catalog_nearest_con(const Catalog *cat, const Dso *d) {
    static const Dso *memo_for = NULL;
    static int memo_ci = -1;
    if (d == memo_for) return memo_ci;
    float bd = 1e9f;
    char code[4] = "";
    for (int i = 0; i < cat->nsegs; i++) {
        const float *a = cat->segs[i].v1, *b = cat->segs[i].v2;
        float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        float ap[3] = { d->v[0] - a[0], d->v[1] - a[1], d->v[2] - a[2] };
        float den = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
        float t = den > 1e-12f
                      ? (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / den
                      : 0;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        float cx = a[0] + t * ab[0] - d->v[0];
        float cy = a[1] + t * ab[1] - d->v[1];
        float cz = a[2] + t * ab[2] - d->v[2];
        float dist = cx * cx + cy * cy + cz * cz;
        if (dist < bd) {
            bd = dist;
            memcpy(code, cat->segs[i].con, 4);
        }
    }
    memo_for = d;
    memo_ci = -1;
    for (int i = 0; i < cat->ncons; i++)
        if (!strcmp(cat->cons[i].con, code)) {
            memo_ci = i;
            break;
        }
    return memo_ci;
}

const char *catalog_type_name(const char *t) {
    if (!strcmp(t, "GAL")) return "galaxy";
    if (!strcmp(t, "GC"))  return "globular cluster";
    if (!strcmp(t, "OC"))  return "open cluster";
    if (!strcmp(t, "PN"))  return "planetary nebula";
    if (!strcmp(t, "EN"))  return "emission nebula";
    if (!strcmp(t, "RN"))  return "reflection nebula";
    if (!strcmp(t, "SNR")) return "supernova remnant";
    if (!strcmp(t, "DN"))  return "dark nebula";
    if (!strcmp(t, "COM")) return "comet";
    return "deep-sky object";
}
