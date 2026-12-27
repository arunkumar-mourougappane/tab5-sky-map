// Sun, Moon and planet positions, and precession. No Arduino dependency.
// Planets: JPL's approximate Keplerian elements, valid 1800-2050.
// Moon: the larger terms of Meeus, "Astronomical Algorithms", chapter 47.
#pragma once
#include <skymath.h>

namespace sky {

enum { kSun, kMoon, kMercury, kVenus, kMars, kJupiter, kSaturn, kUranus, kNeptune, kBodies };

struct Body {
    double x, y, z;  // from the Earth's centre, au, J2000 equatorial
    float mag;
    float lit;  // fraction of the disc that is sunlit, seen from the Earth
    double distance() const { return sqrt(x * x + y * y + z * z); }
    Vec direction() const {
        double d = distance();
        return {(float)(x / d), (float)(y / d), (float)(z / d)};
    }
};

constexpr double kDegree = 3.14159265358979323846 / 180.0;
constexpr double kAuKm = 149597870.7;
constexpr double kEarthRadiusKm = 6378.14;

// Julian centuries of dynamical time since J2000. TT runs 69 s ahead of UT.
inline double centuries(double unixSeconds) { return ((unixSeconds + 69) / 86400.0 + 2440587.5 - 2451545.0) / 36525.0; }

inline Matrix operator*(const Matrix& m, const Matrix& n) {
    Vec x{n.a.x, n.b.x, n.c.x}, y{n.a.y, n.b.y, n.c.y}, z{n.a.z, n.b.z, n.c.z};  // columns of n
    return {{dot(m.a, x), dot(m.a, y), dot(m.a, z)},
            {dot(m.b, x), dot(m.b, y), dot(m.b, z)},
            {dot(m.c, x), dot(m.c, y), dot(m.c, z)}};
}

// Turns J2000 equatorial coordinates into those of the date (IAU 1976).
inline Matrix precession(double unixSeconds) {
    double t = centuries(unixSeconds), arcsec = kDegree / 3600;
    double zeta = (2306.2181 + (0.30188 + 0.017998 * t) * t) * t * arcsec;
    double z = (2306.2181 + (1.09468 + 0.018203 * t) * t) * t * arcsec;
    double th = (2004.3109 - (0.42665 + 0.041833 * t) * t) * t * arcsec;
    float cz = cos(z), sz = sin(z), ct = cos(th), st = sin(th), cs = cos(zeta), ss = sin(zeta);
    return {{cz * ct * cs - sz * ss, -cz * ct * ss - sz * cs, -cz * st},
            {sz * ct * cs + cz * ss, -sz * ct * ss + cz * cs, -sz * st},
            {st * cs, -st * ss, ct}};
}

namespace detail {

struct Elements {
    double a, e, i, l, peri, node;       // au and degrees at J2000
    double da, de, di, dl, dperi, dnode;  // per century
};
// Mercury, Venus, Earth-Moon barycentre, Mars, Jupiter, Saturn, Uranus, Neptune.
constexpr Elements kElements[8] = {
    {0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593,
     0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081},
    {0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255,
     0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418},
    {1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0,
     0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0},
    {1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891,
     0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343},
    {5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909,
     -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106},
    {9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448,
     -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794},
    {19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503,
     -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589},
    {30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574,
     0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664}};

struct XYZ {
    double x, y, z;
};

// Position from the Sun in the J2000 ecliptic.
inline XYZ orbit(const Elements& k, double t) {
    double a = k.a + k.da * t, e = k.e + k.de * t, i = (k.i + k.di * t) * kDegree;
    double peri = k.peri + k.dperi * t, node = k.node + k.dnode * t;
    double m = fmod(k.l + k.dl * t - peri, 360.0) * kDegree;
    double w = (peri - node) * kDegree, n = node * kDegree;
    double anomaly = m;
    for (int step = 0; step < 8; step++) anomaly -= (anomaly - e * sin(anomaly) - m) / (1 - e * cos(anomaly));
    double x = a * (cos(anomaly) - e), y = a * sqrt(1 - e * e) * sin(anomaly);
    return {(cos(w) * cos(n) - sin(w) * sin(n) * cos(i)) * x + (-sin(w) * cos(n) - cos(w) * sin(n) * cos(i)) * y,
            (cos(w) * sin(n) + sin(w) * cos(n) * cos(i)) * x + (-sin(w) * sin(n) + cos(w) * cos(n) * cos(i)) * y,
            sin(w) * sin(i) * x + cos(w) * sin(i) * y};
}

// Ecliptic to equatorial, J2000.
inline Body equatorialBody(XYZ p) {
    double c = cos(23.43928 * kDegree), s = sin(23.43928 * kDegree);
    return {p.x, c * p.y - s * p.z, s * p.y + c * p.z, 0, 1};
}

struct Term {
    int8_t d, m, mp, f;
    int32_t size;
};

inline XYZ moon(double t) {
    static constexpr Term longitude[] = {
        {0, 0, 1, 0, 6288774}, {2, 0, -1, 0, 1274027}, {2, 0, 0, 0, 658314}, {0, 0, 2, 0, 213618},
        {0, 1, 0, 0, -185116}, {0, 0, 0, 2, -114332},  {2, 0, -2, 0, 58793}, {2, -1, -1, 0, 57066},
        {2, 0, 1, 0, 53322},   {2, -1, 0, 0, 45758},   {0, 1, -1, 0, -40923}, {1, 0, 0, 0, -34720},
        {0, 1, 1, 0, -30383},  {2, 0, 0, -2, 15327},   {0, 0, 1, 2, -12528}, {0, 0, 1, -2, 10980},
        {4, 0, -1, 0, 10675},  {0, 0, 3, 0, 10034}};
    static constexpr Term latitude[] = {
        {0, 0, 0, 1, 5128122}, {0, 0, 1, 1, 280602}, {0, 0, 1, -1, 277693}, {2, 0, 0, -1, 173237},
        {2, 0, -1, 1, 55413},  {2, 0, -1, -1, 46271}, {2, 0, 0, 1, 32573},  {0, 0, 2, 1, 17198},
        {2, 0, 1, -1, 9266},   {0, 0, 2, -1, 8822},  {2, -1, 0, -1, 8216}};
    static constexpr Term range[] = {
        {0, 0, 1, 0, -20905355}, {2, 0, -1, 0, -3699111}, {2, 0, 0, 0, -2955968}, {0, 0, 2, 0, -569925}};
    double mean = 218.3164477 + 481267.88123421 * t;
    double d = (297.8501921 + 445267.1114034 * t) * kDegree, m = (357.5291092 + 35999.0502909 * t) * kDegree;
    double mp = (134.9633964 + 477198.8675055 * t) * kDegree, f = (93.2720950 + 483202.0175233 * t) * kDegree;
    auto angle = [&](const Term& k) { return k.d * d + k.m * m + k.mp * mp + k.f * f; };
    double lon = 0, lat = 0, km = 385000.56;
    for (const Term& k : longitude) lon += k.size * sin(angle(k));
    for (const Term& k : latitude) lat += k.size * sin(angle(k));
    for (const Term& k : range) km += k.size * cos(angle(k)) / 1000.0;
    // The series counts longitude from the equinox of date; take precession back out.
    lon = (mean + lon / 1e6 - (1.396971 + 0.0003086 * t) * t) * kDegree;
    lat = lat / 1e6 * kDegree;
    double r = km / kAuKm;
    return {r * cos(lat) * cos(lon), r * cos(lat) * sin(lon), r * sin(lat)};
}

}  // namespace detail

inline void bodies(double unixSeconds, Body out[kBodies]) {
    using namespace detail;
    double t = centuries(unixSeconds);
    XYZ earth = orbit(kElements[2], t);
    out[kSun] = equatorialBody({-earth.x, -earth.y, -earth.z});
    out[kSun].mag = -26.7f;
    out[kMoon] = equatorialBody(moon(t));

    double sunDistance = out[kSun].distance();
    for (int body = kMercury; body < kBodies; body++) {
        int row = body == kMercury ? 0 : body == kVenus ? 1 : body - kMars + 3;
        XYZ p = orbit(kElements[row], t);
        Body& b = out[body] = equatorialBody({p.x - earth.x, p.y - earth.y, p.z - earth.z});
        double r = sqrt(p.x * p.x + p.y * p.y + p.z * p.z), d = b.distance();
        double c = (r * r + d * d - sunDistance * sunDistance) / (2 * r * d);
        double phase = acos(c > 1 ? 1 : c < -1 ? -1 : c) / kDegree;
        b.lit = (1 + cos(phase * kDegree)) / 2;
        double base = 5 * log10(r * d), i = phase;
        double mag = body == kMercury ? -0.42 + base + (0.0380 - (0.000273 - 0.000002 * i) * i) * i
                     : body == kVenus ? -4.40 + base + (0.0009 + (0.000239 - 0.00000065 * i) * i) * i
                     : body == kMars  ? -1.52 + base + 0.016 * i
                     : body == kJupiter ? -9.40 + base + 0.005 * i
                     : body == kSaturn  ? -8.88 + base + 0.044 * i  // without the rings
                     : body == kUranus  ? -7.19 + base
                                        : -6.87 + base;
        b.mag = mag;
    }
    // The Moon's lit part, from the angle between it and the Sun.
    Body& moonBody = out[kMoon];
    double md = moonBody.distance();
    double c = (moonBody.x * out[kSun].x + moonBody.y * out[kSun].y + moonBody.z * out[kSun].z) / (md * sunDistance);
    double elongation = acos(c > 1 ? 1 : c < -1 ? -1 : c);
    double phase = atan2(sunDistance * sin(elongation), md - sunDistance * cos(elongation));
    moonBody.lit = (1 + cos(phase)) / 2;
    moonBody.mag = -12.7f + 0.026f * fabs(phase / kDegree) + 4e-9f * pow(phase / kDegree, 4);
}

// Move from the Earth's centre to the observer. Matters for the Moon, by up to a degree.
inline Body fromPlace(Body b, float latDeg, float lstDeg, const Matrix& toDate) {
    double r = kEarthRadiusKm / kAuKm, p = latDeg * kDegree, l = lstDeg * kDegree;
    Vec here{(float)(cos(p) * cos(l)), (float)(cos(p) * sin(l)), (float)sin(p)};  // of date
    Vec j = toDate.a * here.x + toDate.b * here.y + toDate.c * here.z;            // transpose: back to J2000
    b.x -= r * j.x, b.y -= r * j.y, b.z -= r * j.z;
    return b;
}

}  // namespace sky
