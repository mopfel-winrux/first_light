#ifndef EVENTS_H
#define EVENTS_H

#include "catalog.h"
#include "weather.h"
#include <stdbool.h>

// Sky events (SPEC 2): meteor showers on real dates, ISS passes, procedural
// comets — with the weather-insurance rule: an event's peak night is never
// fully clouded out.

typedef struct {
    const char *name;
    int month, day;      // peak date
    float zhr;
    float ra, dec;       // radiant, J2000
} Shower;

void events_init(unsigned world_seed);

// Shower active within +-2 days of its peak (NULL otherwise).
const Shower *events_active_shower(double jd);

// Clamp clouds on event-peak nights (call after weather_for_night).
void events_weather_insurance(long night, Weather *w);

// Procedural comet: ~40% of 120-day cycles produce one visible for ~30 days.
// Returns the loggable record (type COM, stable pointer) or NULL.
const Dso *events_comet(double jd);

// ISS pass for the night, if any: start jd, duration (days), path from
// (az0 -> az0+sweep) with a sine altitude peaking at peak_alt.
bool events_iss_pass(long night, double *start_jd, double *dur_days,
                     float *az0, float *sweep, float *peak_alt);

// ---- calendar queries (SPEC 13.6): per-night lookups for the 28-day grid ----
// Shower whose peak falls within +-1 night; is_peak set on the peak night
// itself (same night convention as events_weather_insurance).
const Shower *events_shower_on_night(long night, bool *is_peak);
// Comet apparition that evening while brighter than ~mag 9; fills id/mag.
bool events_comet_on_night(long night, char *id, int idcap, float *mag);
// Does the night get a good ISS pass?
bool events_iss_on_night(long night);

// March new-moon window: 2x RP on Messier logs, badged on the calendar (13.8).
bool events_marathon_night(long night);

#endif
