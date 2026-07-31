#ifndef SPECIAL_H
#define SPECIAL_H

#include "catalog.h"
#include "config.h"

// Tonight's Special (SPEC 13.1): one featured target per night, picked
// deterministically from objects genuinely well-placed during dark hours and
// themed by the night's conditions. Returns a stable Dso (catalog object,
// double star, planet, or lunar feature) or NULL if nothing qualifies.
const Dso *special_for_night(long night, unsigned world_seed,
                             const Catalog *cat, const Config *cfg);

#endif
