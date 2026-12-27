// Who may change what from the setup web page. No Arduino dependency.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

namespace web {

// The Host header must name an address we are serving on: blocks DNS rebinding.
inline bool hostAllowed(const char* host, const char* apIp, const char* stationIp) {
    for (const char* ip : {apIp, stationIp}) {
        size_t n = strlen(ip);
        if (n && !strncmp(host, ip, n) && (!host[n] || !strcmp(host + n, ":80"))) return true;
    }
    return false;
}

// A change must come from our own page: blocks cross-site posts.
inline bool originAllowed(const char* origin, const char* host) {
    return *host && !strncmp(origin, "http://", 7) && !strcmp(origin + 7, host);
}

enum class Unlock { Ok, Wrong, Closed };

// Five wrong PINs end the session.
struct Gate {
    static constexpr int kTries = 5;
    char pin[5] = "";
    int wrong = 0;

    bool closed() const { return wrong >= kTries || !pin[0]; }
    int left() const { return kTries - wrong; }
    void open(uint32_t random) {
        uint32_t n = random % 10000;
        for (int i = 3; i >= 0; i--, n /= 10) pin[i] = '0' + n % 10;
        pin[4] = 0;
        wrong = 0;
    }
    Unlock attempt(const char* typed) {
        if (closed()) return Unlock::Closed;
        if (!strcmp(typed, pin)) return Unlock::Ok;
        wrong++;
        return closed() ? Unlock::Closed : Unlock::Wrong;
    }
};

// A whole number or decimal within +-limit, nothing else.
inline bool parseDegrees(const char* text, float limit, float& out) {
    char* end;
    float v = strtof(text, &end);
    while (*end == ' ') end++;
    if (end == text || *end || !(v >= -limit && v <= limit)) return false;
    out = v;
    return true;
}

}  // namespace web
