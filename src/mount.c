#include "mount.h"
#include "astro.h"
#include "audio.h"
#include <math.h>

void mount_init(Mount *m) {
    m->mode = MOUNT_ALTAZ;
    m->aim_az = 180.0;
    m->aim_alt = 45.0;
    m->track_ra = 0;
    m->track_dec = 0;
    m->lst = 0;
    m->lat = 0;
    m->polar_error_deg = 0;
    m->drift_mult = 1.0;
    m->last_jd = 0;
    m->slewing = false;
    m->slew_ra = 0;
    m->slew_dec = 0;
}

static double clampd(double x, double lo, double hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static void hold_current_radec(Mount *m) {
    double ha, dec;
    astro_altaz_to_hadec(m->aim_alt, m->aim_az, m->lat, &ha, &dec);
    m->track_ra = m->lst - ha;
    m->track_dec = dec;
}

void mount_update(Mount *m, double jd, double lon_deg, double lat_deg) {
    m->lst = astro_lst_deg(jd, lon_deg);
    m->lat = lat_deg;
    double dt_min = m->last_jd > 0 ? (jd - m->last_jd) * 1440.0 : 0.0;
    if (dt_min < 0 || dt_min > 30) dt_min = 0;
    m->last_jd = jd;

    if (m->slewing) {
        // slew toward target at ~6 deg/s of sim time
        double step = 6.0 * dt_min * 60.0;
        double dra = m->slew_ra - m->track_ra;
        while (dra > 180) dra -= 360;
        while (dra < -180) dra += 360;
        double ddec = m->slew_dec - m->track_dec;
        double dist = sqrt(dra * dra + ddec * ddec);
        if (dist <= step || step <= 0) {
            if (dist <= step) {
                m->track_ra = m->slew_ra;
                m->track_dec = m->slew_dec;
                m->slewing = false;
            }
        } else {
            m->track_ra += dra / dist * step;
            m->track_dec += ddec / dist * step;
        }
    } else if (m->mode == MOUNT_EQ_TRACK && m->polar_error_deg > 0.01) {
        // Sloppy polar alignment: the "tracked" field still drifts, mostly in
        // declination, ~3 arcmin/min per degree of error.
        m->track_dec += m->polar_error_deg * 0.05 * dt_min * m->drift_mult;
        if (m->track_dec > 89.9) m->track_dec = 89.9;
    } else if (m->mode != MOUNT_EQ_TRACK && m->drift_mult < 0.999
               && dt_min > 0) {
        // drift_multiplier < 1 (settings.cfg): counter a fraction of the
        // sidereal motion on manual mounts — an accessibility assist, not a
        // simulation claim. The sky itself stays honest; only the tube
        // quietly follows it.
        double ha, dec;
        astro_altaz_to_hadec(m->aim_alt, m->aim_az, m->lat, &ha, &dec);
        double dlst = dt_min * (360.985647 / 1440.0); // sidereal deg moved
        ha -= (1.0 - m->drift_mult) * dlst;
        astro_hadec_to_altaz(ha, dec, m->lat, &m->aim_alt, &m->aim_az);
    }

    if (m->mode == MOUNT_EQ_TRACK) {
        double ha = m->lst - m->track_ra;
        astro_hadec_to_altaz(ha, m->track_dec, m->lat, &m->aim_alt, &m->aim_az);
    }
}

void mount_goto(Mount *m, double ra_od_deg, double dec_deg) {
    if (m->mode != MOUNT_EQ_TRACK) mount_set_mode(m, MOUNT_EQ_TRACK);
    m->slew_ra = ra_od_deg;
    m->slew_dec = dec_deg;
    m->slewing = true;
}

void mount_set_mode(Mount *m, MountMode mode) {
    m->mode = mode;
    if (mode == MOUNT_EQ_TRACK) hold_current_radec(m);
}

void mount_nudge(Mount *m, double daz, double dalt) {
    audio_nudge_tick(); // soft mechanical tick (self-throttled)
    if (m->mode == MOUNT_ALTAZ) {
        double c = cos(m->aim_alt * 3.14159265358979 / 180.0);
        if (c < 0.05) c = 0.05;
        m->aim_az = fmod(m->aim_az + daz / c + 360.0, 360.0);
        m->aim_alt = clampd(m->aim_alt + dalt, -5.0, 89.9);
        return;
    }
    // EQ: inputs run along the polar axes.
    double ha, dec;
    astro_altaz_to_hadec(m->aim_alt, m->aim_az, m->lat, &ha, &dec);
    double c = cos(dec * 3.14159265358979 / 180.0);
    if (c < 0.05) c = 0.05;
    ha += daz / c;
    dec = clampd(dec + dalt, -89.9, 89.9);
    astro_hadec_to_altaz(ha, dec, m->lat, &m->aim_alt, &m->aim_az);
    if (m->mode == MOUNT_EQ_TRACK) hold_current_radec(m);
}

void mount_reddot_point(Mount *m, double az, double alt, double error_deg,
                        unsigned seed) {
    seed = seed * 1664525u + 1013904223u;
    double a = (seed >> 8 & 0xFFFF) / 65535.0 * 6.28318;
    seed = seed * 1664525u + 1013904223u;
    double r = sqrt((seed >> 8 & 0xFFFF) / 65535.0) * error_deg;
    m->aim_az = fmod(az + r * sin(a) + 360.0, 360.0);
    m->aim_alt = clampd(alt + r * cos(a), -5.0, 89.9);
    if (m->mode == MOUNT_EQ_TRACK) hold_current_radec(m);
}
