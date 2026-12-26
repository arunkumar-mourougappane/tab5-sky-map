// Satellite orbits from two-line elements. The near-Earth part of SGP4 (periods under
// 225 minutes), following Spacetrack Report #3 as revised by Vallado, with WGS-72
// constants. No Arduino dependency.
#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace sky {

struct Orbit {
    int number = 0;       // catalog number
    double epoch = 0;     // Unix seconds
    bool valid = false;
    // elements (radians, radians per minute)
    double bstar, inclination, node, eccentricity, perigee, anomaly, motion;
    // derived once
    bool simple;
    double con41, x1mth2, x7thm1, cosio, sinio, cc1, cc4, cc5, d2, d3, d4, delmo, eta, sinmo, mdot, argpdot, nodedot,
        omgcof, xmcof, nodecf, t2cof, t3cof, t4cof, t5cof, xlcof, aycof;
};

namespace sgp4 {
constexpr double kRe = 6378.135, kXke = 0.0743669161331734, kJ2 = 0.001082616, kJ3 = -0.00000253881,
                 kJ4 = -0.00000165597, kTwoPi = 6.283185307179586;

inline double field(const char* line, int from, int to) {  // 1-based, inclusive
    char s[24] = {0};
    memcpy(s, line + from - 1, to - from + 1);
    return atof(s);
}
// "-11606-4" means -0.11606e-4.
inline double exponent(const char* line, int from) {
    char mantissa[8] = {0};
    memcpy(mantissa + 1, line + from, 5);
    mantissa[0] = '.';
    double v = atof(mantissa) * pow(10.0, field(line, from + 6, from + 7));
    return line[from - 1] == '-' ? -v : v;
}
inline bool checksum(const char* line) {
    if (strlen(line) < 69) return false;
    int sum = 0;
    for (int i = 0; i < 68; i++) sum += line[i] >= '0' && line[i] <= '9' ? line[i] - '0' : line[i] == '-' ? 1 : 0;
    return sum % 10 == line[68] - '0';
}
}  // namespace sgp4

// False for damaged lines and for orbits too high for this model.
inline bool parseOrbit(const char* one, const char* two, Orbit& o) {
    using namespace sgp4;
    o = Orbit();
    if (one[0] != '1' || two[0] != '2' || !checksum(one) || !checksum(two)) return false;
    o.number = (int)field(one, 3, 7);
    int year = (int)field(one, 19, 20);
    year += year < 57 ? 2000 : 1900;
    long long days = (year - 1970) * 365LL + (year - 1969) / 4;  // good 1970-2099
    o.epoch = (days + field(one, 21, 32) - 1) * 86400.0;
    double degree = kTwoPi / 360;
    o.bstar = exponent(one, 54);
    o.inclination = field(two, 9, 16) * degree;
    o.node = field(two, 18, 25) * degree;
    o.eccentricity = field(two, 27, 33) * 1e-7;
    o.perigee = field(two, 35, 42) * degree;
    o.anomaly = field(two, 44, 51) * degree;
    double kozai = field(two, 53, 63) * kTwoPi / 1440;
    if (kozai <= kTwoPi / 225 || o.eccentricity >= 1) return false;

    double e = o.eccentricity, omeosq = 1 - e * e, rteosq = sqrt(omeosq);
    o.cosio = cos(o.inclination), o.sinio = sin(o.inclination);
    double cosio2 = o.cosio * o.cosio;
    double ak = pow(kXke / kozai, 2.0 / 3), d1 = 0.75 * kJ2 * (3 * cosio2 - 1) / (rteosq * omeosq);
    double del = d1 / (ak * ak);
    double adel = ak * (1 - del * del - del * (1.0 / 3 + 134 * del * del / 81));
    o.motion = kozai / (1 + d1 / (adel * adel));
    double no = o.motion, ao = pow(kXke / no, 2.0 / 3), po = ao * omeosq, con42 = 1 - 5 * cosio2;
    o.con41 = -con42 - cosio2 - cosio2;
    double rp = ao * (1 - e);
    o.simple = rp < 220 / kRe + 1;

    double sfour = 78 / kRe + 1, qzms24 = pow(42 / kRe, 4), perige = (rp - 1) * kRe;
    if (perige < 156) {
        double s = perige < 98 ? 20 : perige - 78;
        qzms24 = pow((120 - s) / kRe, 4);
        sfour = s / kRe + 1;
    }
    double pinvsq = 1 / (po * po), tsi = 1 / (ao - sfour);
    o.eta = ao * e * tsi;
    double etasq = o.eta * o.eta, eeta = e * o.eta, psisq = fabs(1 - etasq);
    double coef = qzms24 * pow(tsi, 4), coef1 = coef / pow(psisq, 3.5);
    double cc2 = coef1 * no *
                 (ao * (1 + 1.5 * etasq + eeta * (4 + etasq)) + 0.375 * kJ2 * tsi / psisq * o.con41 * (8 + 3 * etasq * (8 + etasq)));
    o.cc1 = o.bstar * cc2;
    double cc3 = e > 1e-4 ? -2 * coef * tsi * (kJ3 / kJ2) * no * o.sinio / e : 0;
    o.x1mth2 = 1 - cosio2;
    o.cc4 = 2 * no * coef1 * ao * omeosq *
            (o.eta * (2 + 0.5 * etasq) + e * (0.5 + 2 * etasq) -
             kJ2 * tsi / (ao * psisq) *
                 (-3 * o.con41 * (1 - 2 * eeta + etasq * (1.5 - 0.5 * eeta)) +
                  0.75 * o.x1mth2 * (2 * etasq - eeta * (1 + etasq)) * cos(2 * o.perigee)));
    o.cc5 = 2 * coef1 * ao * omeosq * (1 + 2.75 * (etasq + eeta) + eeta * etasq);
    double cosio4 = cosio2 * cosio2;
    double t1 = 1.5 * kJ2 * pinvsq * no, t2 = 0.5 * t1 * kJ2 * pinvsq, t3 = -0.46875 * kJ4 * pinvsq * pinvsq * no;
    o.mdot = no + 0.5 * t1 * rteosq * o.con41 + 0.0625 * t2 * rteosq * (13 - 78 * cosio2 + 137 * cosio4);
    o.argpdot = -0.5 * t1 * con42 + 0.0625 * t2 * (7 - 114 * cosio2 + 395 * cosio4) + t3 * (3 - 36 * cosio2 + 49 * cosio4);
    double xhdot1 = -t1 * o.cosio;
    o.nodedot = xhdot1 + (0.5 * t2 * (4 - 19 * cosio2) + 2 * t3 * (3 - 7 * cosio2)) * o.cosio;
    o.omgcof = o.bstar * cc3 * cos(o.perigee);
    o.xmcof = e > 1e-4 ? -2.0 / 3 * coef * o.bstar / eeta : 0;
    o.nodecf = 3.5 * omeosq * xhdot1 * o.cc1;
    o.t2cof = 1.5 * o.cc1;
    o.xlcof = -0.25 * (kJ3 / kJ2) * o.sinio * (3 + 5 * o.cosio) / (fabs(o.cosio + 1) > 1.5e-12 ? 1 + o.cosio : 1.5e-12);
    o.aycof = -0.5 * (kJ3 / kJ2) * o.sinio;
    double delm = 1 + o.eta * cos(o.anomaly);
    o.delmo = delm * delm * delm;
    o.sinmo = sin(o.anomaly);
    o.x7thm1 = 7 * cosio2 - 1;
    o.d2 = o.d3 = o.d4 = o.t3cof = o.t4cof = o.t5cof = 0;
    if (!o.simple) {
        double cc1sq = o.cc1 * o.cc1;
        o.d2 = 4 * ao * tsi * cc1sq;
        double temp = o.d2 * tsi * o.cc1 / 3;
        o.d3 = (17 * ao + sfour) * temp;
        o.d4 = 0.5 * temp * ao * tsi * (221 * ao + 31 * sfour) * o.cc1;
        o.t3cof = o.d2 + 2 * cc1sq;
        o.t4cof = 0.25 * (3 * o.d3 + o.cc1 * (12 * o.d2 + 10 * cc1sq));
        o.t5cof = 0.2 * (3 * o.d4 + 12 * o.cc1 * o.d3 + 6 * o.d2 * o.d2 + 15 * cc1sq * (2 * o.d2 + cc1sq));
    }
    o.valid = true;
    return true;
}

// Position in km, equatorial of date (TEME), `minutes` after the epoch. False once the
// elements no longer describe an orbit.
inline bool propagate(const Orbit& o, double minutes, double r[3]) {
    using namespace sgp4;
    double t = minutes, t2 = t * t;
    double xmdf = o.anomaly + o.mdot * t, argpdf = o.perigee + o.argpdot * t;
    double argpm = argpdf, mm = xmdf, nodem = o.node + o.nodedot * t + o.nodecf * t2;
    double tempa = 1 - o.cc1 * t, tempe = o.bstar * o.cc4 * t, templ = o.t2cof * t2;
    if (!o.simple) {
        double delm = 1 + o.eta * cos(xmdf);
        double temp = o.omgcof * t + o.xmcof * (delm * delm * delm - o.delmo);
        mm = xmdf + temp;
        argpm = argpdf - temp;
        double t3 = t2 * t, t4 = t3 * t;
        tempa -= o.d2 * t2 + o.d3 * t3 + o.d4 * t4;
        tempe += o.bstar * o.cc5 * (sin(mm) - o.sinmo);
        templ += o.t3cof * t3 + t4 * (o.t4cof + t * o.t5cof);
    }
    double am = pow(kXke / o.motion, 2.0 / 3) * tempa * tempa, em = o.eccentricity - tempe;
    if (am < 0.95 || em >= 1 || em < -0.001) return false;
    if (em < 1e-6) em = 1e-6;
    mm += o.motion * templ;
    double xlm = fmod(mm + argpm + nodem, kTwoPi);
    nodem = fmod(nodem, kTwoPi), argpm = fmod(argpm, kTwoPi);
    mm = fmod(xlm - argpm - nodem, kTwoPi);

    double axnl = em * cos(argpm), temp = 1 / (am * (1 - em * em));
    double aynl = em * sin(argpm) + temp * o.aycof;
    double xl = mm + argpm + nodem + temp * o.xlcof * axnl;
    double u = fmod(xl - nodem, kTwoPi), eo1 = u, s = 0, c = 1;
    for (int step = 0; step < 10; step++) {
        s = sin(eo1), c = cos(eo1);
        double d = (u - aynl * c + axnl * s - eo1) / (1 - c * axnl - s * aynl);
        if (fabs(d) >= 0.95) d = d > 0 ? 0.95 : -0.95;
        eo1 += d;
        if (fabs(d) < 1e-12) break;
    }
    s = sin(eo1), c = cos(eo1);
    double ecose = axnl * c + aynl * s, esine = axnl * s - aynl * c, el2 = axnl * axnl + aynl * aynl;
    double pl = am * (1 - el2);
    if (pl < 0) return false;
    double rl = am * (1 - ecose), betal = sqrt(1 - el2);
    temp = esine / (1 + betal);
    double sinu = am / rl * (s - aynl - axnl * temp), cosu = am / rl * (c - axnl + aynl * temp);
    double su = atan2(sinu, cosu), sin2u = 2 * cosu * sinu, cos2u = 1 - 2 * sinu * sinu;
    double t1 = 0.5 * kJ2 / pl, tt = t1 / pl;
    double mrt = rl * (1 - 1.5 * tt * betal * o.con41) + 0.5 * t1 * o.x1mth2 * cos2u;
    if (mrt < 1) return false;  // it has come down
    su -= 0.25 * tt * o.x7thm1 * sin2u;
    double xnode = nodem + 1.5 * tt * o.cosio * sin2u;
    double xinc = o.inclination + 1.5 * tt * o.cosio * o.sinio * cos2u;
    double ss = sin(su), cs = cos(su), sn = sin(xnode), cn = cos(xnode), si = sin(xinc), ci = cos(xinc);
    r[0] = mrt * (-sn * ci * ss + cn * cs) * kRe;
    r[1] = mrt * (cn * ci * ss + sn * cs) * kRe;
    r[2] = mrt * (si * ss) * kRe;
    return true;
}

struct Look {
    float azimuth, altitude, range;  // degrees, degrees, km
    bool sunlit;
};

// Where a position in km (of date) appears from the ground. `sun` is a unit vector of date.
inline Look look(const double r[3], double latDeg, double lstDeg, const double sun[3]) {
    const double degree = sgp4::kTwoPi / 360, a = 6378.137, e2 = 0.00669437999;  // WGS-84 ground
    double p = latDeg * degree, l = lstDeg * degree, sp = sin(p), cp = cos(p), sl = sin(l), cl = cos(l);
    double n = a / sqrt(1 - e2 * sp * sp);
    double d[3] = {r[0] - n * cp * cl, r[1] - n * cp * sl, r[2] - n * (1 - e2) * sp};
    double east = -sl * d[0] + cl * d[1];
    double north = -sp * cl * d[0] - sp * sl * d[1] + cp * d[2];
    double up = cp * cl * d[0] + cp * sl * d[1] + sp * d[2];
    Look out;
    out.range = sqrt(east * east + north * north + up * up);
    double az = atan2(east, north) / degree;
    out.azimuth = az < 0 ? az + 360 : az;
    out.altitude = asin(up / out.range) / degree;
    double along = r[0] * sun[0] + r[1] * sun[1] + r[2] * sun[2];
    double across2 = r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - along * along;
    out.sunlit = along > 0 || across2 > a * a;  // outside the Earth's shadow, taken as a cylinder
    return out;
}

}  // namespace sky
