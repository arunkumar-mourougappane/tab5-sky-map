// Where the Sun, Moon and planets are now, and the sky's rotation into the horizon.
#include "app.h"

namespace app {

static sky::Body bodies[sky::kBodies];
static sky::Matrix toDate;
static double computedAt = -1e9;
static float computedLat, computedLon;

static const char* const kNames[sky::kBodies] = {"Sun",    "Moon",    "Mercury", "Venus",  "Mars",
                                                 "Jupiter", "Saturn", "Uranus",  "Neptune"};

static sky::Body at(int index, double when) {
    sky::Body all[sky::kBodies];
    sky::bodies(when, all);
    if (index == sky::kMoon)  // near enough for where you stand to matter
        all[index] = sky::fromPlace(all[index], state.lat, sky::siderealDeg(when, state.lon), sky::precession(when));
    return all[index];
}

// Cheap to call often: recomputes every few seconds, or when the time or place changes.
void updateBodies() {
    double now = unixNow();
    if (fabs(now - computedAt) < 5 && fabsf(state.lat - computedLat) < 0.05f && fabsf(state.lon - computedLon) < 0.05f) return;
    computedAt = now, computedLat = state.lat, computedLon = state.lon;
    toDate = sky::precession(now);
    sky::bodies(now, bodies);
    bodies[sky::kMoon] = sky::fromPlace(bodies[sky::kMoon], state.lat, sky::siderealDeg(now, state.lon), toDate);
}

const sky::Body& body(int index) { return bodies[index]; }
const char* bodyName(int index) { return kNames[index]; }

// J2000 directions, as the catalog stores them, to east, north, up.
sky::Matrix horizonNow() { return sky::horizon(state.lat, lstNow()) * toDate; }

static void ofDate(sky::Vec v, float& ra, float& dec) {
    sky::Vec d = toDate * v;
    ra = sky::wrap360(atan2f(d.y, d.x) / sky::kRad);
    dec = asinf(constrain(d.z, -1.0f, 1.0f)) / sky::kRad;
}

// The Sun and the Moon move while the sky turns, so work out where they will be at the event.
sky::Track riseSetOf(const Selection& s, bool& up, float& seconds) {
    sky::Vec v;
    float ra, dec, mag;
    if (!objectData(s, v, ra, dec, mag)) return sky::Track::NeverUp;
    bool moves = s.kind == Kind::Body;
    float horizon = moves && s.index <= sky::kMoon ? -0.833f : -0.566f;  // upper edge of the disc
    double now = unixNow();
    float lst = lstNow();
    ofDate(v, ra, dec);
    sky::Track track = sky::riseSet(ra, dec, state.lat, lst, up, seconds, horizon);
    for (int step = 0; moves && step < 3 && track == sky::Track::RisesAndSets; step++) {
        ofDate(at(s.index, now + seconds).direction(), ra, dec);
        track = sky::riseSet(ra, dec, state.lat, lst, up, seconds, horizon);
    }
    return track;
}

}  // namespace app
