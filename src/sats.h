// A short list of satellites that can be seen by eye, their orbits from the SD card,
// and fetching newer orbits over Wi-Fi.
#pragma once
#include <sgp4.h>
#include <skymath.h>

namespace sats {

constexpr int kCount = 8;

struct Pass {
    bool found;
    bool now;           // already above 10 degrees
    bool visible;       // sunlit against a dark sky at some point
    double rise, set;   // Unix seconds, above 10 degrees
    float highest, from;  // degrees: greatest height, azimuth at the start
};

void begin();                    // loads what the card holds
void update();                   // moves them; call every frame
bool known(int i);               // has a usable orbit
const char* name(int i);
const sky::Look& look(int i);
sky::Vec direction(int i);       // J2000, like everything else in the sky
float ageDays(int i);            // of the orbit data
const Pass& nextPass(int i);     // within a day; computed once, then remembered

enum class State { Idle, Fetching, Done, TooSoon, NoWifi, Failed };
struct Status {
    State state;
    int fetched;          // satellites updated by the last run
    double updatedAt;     // Unix seconds of the last successful update, 0 if never
    char source[16];
};
void requestUpdate();
Status status();
uint32_t revision();

}  // namespace sats
