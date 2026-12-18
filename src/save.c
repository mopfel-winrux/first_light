#include "save.h"
#include "optics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void save_defaults(Save *s, double now_jd) {
    memset(s, 0, sizeof *s);
    s->today = (long)now_jd;
    s->owned_scopes = SCOPE_MASK_EYE;       // just your eyes and a planisphere
    s->owned_eps = (1u << 1) | (1u << 2);   // (come bundled with a first scope)
    s->owned_filters = 1u << 0;             // "none"
    s->world_seed = (unsigned)s->today * 2654435761u;
    snprintf(s->site, sizeof s->site, "GHRO");
    s->lat = 34.696;
    s->lon = -80.537;
    s->bortle = 4;
}

bool save_load(Save *s, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    // Zero everything first: saves from older builds may lack newer keys
    // (owned_acc, learned), which must default cleanly, not read as garbage.
    memset(s, 0, sizeof *s);
    char line[600];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line;
        char *v = eq + 1;
        char *nl = strchr(v, '\n');
        if (nl) *nl = 0;
        if (!strcmp(k, "today")) s->today = atol(v);
        else if (!strcmp(k, "rp_spent")) s->rp_spent = atol(v);
        else if (!strcmp(k, "owned_scopes")) s->owned_scopes = (unsigned)atol(v);
        else if (!strcmp(k, "owned_eps")) s->owned_eps = (unsigned)atol(v);
        else if (!strcmp(k, "owned_filters")) s->owned_filters = (unsigned)atol(v);
        else if (!strcmp(k, "owned_acc")) s->owned_acc = (unsigned)atol(v);
        else if (!strcmp(k, "mount_level")) s->mount_level = atoi(v);
        else if (!strcmp(k, "world_seed")) s->world_seed = (unsigned)atol(v);
        else if (!strcmp(k, "learned")) snprintf(s->learned, sizeof s->learned, "%s", v);
        else if (!strcmp(k, "targets")) snprintf(s->targets, sizeof s->targets, "%s", v);
        else if (!strcmp(k, "site")) snprintf(s->site, sizeof s->site, "%s", v);
        else if (!strcmp(k, "lat")) s->lat = atof(v);
        else if (!strcmp(k, "lon")) s->lon = atof(v);
        else if (!strcmp(k, "bortle")) s->bortle = atoi(v);
        else if (!strcmp(k, "club_booked_night")) s->club_booked_night = atol(v);
        else if (!strcmp(k, "club_voucher")) s->club_voucher = atoi(v);
        else if (!strcmp(k, "club_book1")) s->club_book1 = atol(v);
        else if (!strcmp(k, "club_book2")) s->club_book2 = atol(v);
        else if (!strcmp(k, "streak")) s->streak = atoi(v);
        else if (!strcmp(k, "last_night")) s->last_night = atol(v);
        else if (!strcmp(k, "wow_moon")) s->wow_moon = atoi(v);
        else if (!strcmp(k, "wow_planet")) s->wow_planet = atoi(v);
        else if (!strcmp(k, "taught_spotting")) s->taught_spotting = atoi(v);
    }
    fclose(f);
    s->owned_filters |= 1u;
    return true;
}

void save_write(const Save *s, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "today=%ld\nrp_spent=%ld\nowned_scopes=%u\nowned_eps=%u\n"
               "owned_filters=%u\nowned_acc=%u\nmount_level=%d\nworld_seed=%u\n"
               "learned=%s\ntargets=%s\n",
            s->today, s->rp_spent, s->owned_scopes, s->owned_eps,
            s->owned_filters, s->owned_acc, s->mount_level, s->world_seed,
            s->learned, s->targets);
    fprintf(f, "site=%s\nlat=%.4f\nlon=%.4f\nbortle=%d\n",
            s->site, s->lat, s->lon, s->bortle);
    fprintf(f, "club_booked_night=%ld\nclub_voucher=%d\n"
               "club_book1=%ld\nclub_book2=%ld\n",
            s->club_booked_night, s->club_voucher, s->club_book1, s->club_book2);
    fprintf(f, "streak=%d\nlast_night=%ld\n", s->streak, s->last_night);
    fprintf(f, "wow_moon=%d\nwow_planet=%d\ntaught_spotting=%d\n",
            s->wow_moon, s->wow_planet, s->taught_spotting);
    fclose(f);
}

// token-in-comma-list search shared by learned/targets
static bool list_has(const char *list, const char *id) {
    const char *p = list;
    size_t n = strlen(id);
    while ((p = strstr(p, id)) != NULL) {
        bool start = p == list || p[-1] == ',';
        bool end = p[n] == 0 || p[n] == ',';
        if (start && end) return true;
        p += n;
    }
    return false;
}

bool save_is_learned(const Save *s, const char *con) {
    return list_has(s->learned, con);
}

void save_learn(Save *s, const char *con) {
    if (save_is_learned(s, con)) return;
    size_t len = strlen(s->learned);
    if (len + strlen(con) + 2 >= sizeof s->learned) return;
    if (len) strcat(s->learned, ",");
    strcat(s->learned, con);
}

bool save_has_target(const Save *s, const char *id) {
    return list_has(s->targets, id);
}

void save_toggle_target(Save *s, const char *id) {
    if (!save_has_target(s, id)) {
        if (strlen(s->targets) + strlen(id) + 2 >= sizeof s->targets) return;
        if (s->targets[0]) strcat(s->targets, ",");
        strcat(s->targets, id);
        return;
    }
    // remove
    char out[256] = "";
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s", s->targets);
    for (char *tok = strtok(tmp, ","); tok; tok = strtok(NULL, ",")) {
        if (!strcmp(tok, id)) continue;
        if (out[0]) strcat(out, ",");
        strcat(out, tok);
    }
    snprintf(s->targets, sizeof s->targets, "%s", out);
}
