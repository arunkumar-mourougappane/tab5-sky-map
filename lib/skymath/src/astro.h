// Rise and set, and pointing guidance. No Arduino dependency.
#pragma once
#include <skymath.h>

namespace sky {

inline float wrap360(float d) {
    d = fmodf(d, 360.0f);
    return d < 0 ? d + 360.0f : d;
}

// Unix seconds for a UT calendar time. Unlike mktime, the time zone setting cannot change it.
inline long long utcSeconds(int year, int month, int day, int hour, int minute, int second) {
    year -= month <= 2;
    int era = year / 400, yoe = year - era * 400;
    int doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    long long days = era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

enum class Track { RisesAndSets, AlwaysUp, NeverUp };

// Seconds until a fixed object next rises or sets. `up` tells which of the two is meant.
inline Track riseSet(float raDeg, float decDeg, float latDeg, float lstDeg, bool& up, float& seconds,
                     float horizonDeg = -0.566f) {  // refraction at the horizon
    float p = latDeg * kRad, d = decDeg * kRad;
    float c = (sinf(horizonDeg * kRad) - sinf(p) * sinf(d)) / (cosf(p) * cosf(d));
    up = c < -1;
    seconds = 0;
    if (c < -1) return Track::AlwaysUp;
    if (c > 1) return Track::NeverUp;
    float h0 = acosf(c) / kRad, hour = wrap360(lstDeg - raDeg);
    up = hour < h0 || hour > 360 - h0;
    float target = up ? h0 : 360 - h0;
    seconds = wrap360(target - hour) / 360.98564736629f * 86400.0f;
    return Track::RisesAndSets;
}

// Azimuth (from north through east) and altitude of an east-north-up unit vector.
inline void azAlt(Vec v, float& az, float& alt) {
    az = wrap360(atan2f(v.x, v.y) / kRad);
    float z = v.z > 1 ? 1 : v.z < -1 ? -1 : v.z;
    alt = asinf(z) / kRad;
}

// Turns about the vertical: azimuth increases by `deg`.
inline Vec turnAz(Vec v, float deg) {
    float c = cosf(deg * kRad), s = sinf(deg * kRad);
    return {v.x * c + v.y * s, -v.x * s + v.y * c, v.z};
}

// Smallest signed angle from `from` to `to`, -180..180.
inline float turnNeeded(float from, float to) { return wrap360(to - from + 180) - 180; }

}  // namespace sky
