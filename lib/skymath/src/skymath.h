// Attitude and projection maths. No Arduino dependency, so it is tested on the host.
#pragma once
#include <math.h>

namespace sky {

constexpr float kPi = 3.14159265358979f;
constexpr float kRad = kPi / 180.0f;

struct Vec {
    float x, y, z;
};
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec a) { return sqrtf(dot(a, a)); }
inline Vec unit(Vec a) {
    float n = length(a);
    return n > 1e-9f ? a * (1.0f / n) : Vec{0, 0, 1};
}

// Keeps the world's "up" and "north" expressed in sensor coordinates. Gyro moves them,
// the accelerometer pulls "up" back to gravity. North is arbitrary until aligned.
class Attitude {
  public:
    Vec up{0, 0, 1}, north{0, 1, 0};

    void reset(Vec accel) {
        up = unit(accel);
        Vec guess = fabsf(up.y) < 0.9f ? Vec{0, 1, 0} : Vec{1, 0, 0};
        north = unit(guess - up * dot(guess, up));
    }

    // gyro in rad/s, accel in g, dt in seconds. A world-fixed vector seen from a body
    // turning at w changes by -w x v.
    void update(Vec gyro, Vec accel, float dt, float gain = 0.6f) {
        float rate = length(gyro);
        if (rate > 1e-6f) {
            Vec axis = gyro * (1.0f / rate);
            float angle = -rate * dt, c = cosf(angle), s = sinf(angle);
            auto turn = [&](Vec v) { return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c)); };
            up = turn(up);
            north = turn(north);
        }
        float g = length(accel);
        if (g > 0.9f && g < 1.1f) {  // skip while shaken: the reading is not gravity
            float k = gain * dt;
            if (k > 1) k = 1;
            up = up + (accel * (1.0f / g) - up) * k;
        }
        up = unit(up);
        north = unit(north - up * dot(north, up));
    }

    Vec east() const { return cross(north, up); }
    // A sensor-frame direction as east, north, up.
    Vec toWorld(Vec s) const { return {dot(s, east()), dot(s, north), dot(s, up)}; }
};

struct Matrix {
    Vec a, b, c;  // rows
    Vec operator*(Vec v) const { return {dot(a, v), dot(b, v), dot(c, v)}; }
};

inline Vec equatorial(float raDeg, float decDeg) {
    float ra = raDeg * kRad, dec = decDeg * kRad;
    return {cosf(dec) * cosf(ra), cosf(dec) * sinf(ra), sinf(dec)};
}

// Equatorial unit vector to east, north, up.
inline Matrix horizon(float latDeg, float lstDeg) {
    float p = latDeg * kRad, l = lstDeg * kRad;
    return {{-sinf(l), cosf(l), 0},
            {-sinf(p) * cosf(l), -sinf(p) * sinf(l), cosf(p)},
            {cosf(p) * cosf(l), cosf(p) * sinf(l), sinf(p)}};
}

// Local sidereal time in degrees from Unix seconds (UT) and east longitude.
inline float siderealDeg(double unixSeconds, double lonDeg) {
    double days = unixSeconds / 86400.0 + 2440587.5 - 2451545.0;
    double t = fmod(280.46061837 + 360.98564736629 * days + lonDeg, 360.0);
    return (float)(t < 0 ? t + 360.0 : t);
}

}  // namespace sky
