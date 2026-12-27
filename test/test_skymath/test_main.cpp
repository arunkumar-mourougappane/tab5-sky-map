// Host tests: pio test -e native
#include <astro.h>
#include <netlist.h>
#include <planets.h>
#include <stdio.h>
#include <websetup.h>
#include <manifest.h>
#include <string>
#include <search.h>
#include <sgp4.h>
#include <skymath.h>
#include <unity.h>

using namespace sky;

static void near(Vec want, Vec got, float tol = 0.01f) {
    TEST_ASSERT_FLOAT_WITHIN(tol, want.x, got.x);
    TEST_ASSERT_FLOAT_WITHIN(tol, want.y, got.y);
    TEST_ASSERT_FLOAT_WITHIN(tol, want.z, got.z);
}

// Screen up, sensor x = east, y = north. Turning the body left by 90 degrees about
// "up" leaves sensor x pointing north.
static void test_gyro_turns_the_world_the_opposite_way() {
    Attitude a;
    a.reset({0, 0, 1});
    near({1, 0, 0}, a.toWorld({1, 0, 0}));
    for (int i = 0; i < 1000; i++) a.update({0, 0, kPi / 2}, {0, 0, 1}, 0.001f);
    near({0, 1, 0}, a.toWorld({1, 0, 0}));
    near({0, 0, 1}, a.toWorld({0, 0, 1}));
}

static void test_accelerometer_corrects_tilt_but_not_heading() {
    Attitude a;
    a.reset({0, 0, 1});
    Vec tilted = unit({0.3f, 0, 1});
    for (int i = 0; i < 2000; i++) a.update({0, 0, 0}, tilted, 0.005f);
    near(tilted, a.up, 0.02f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0, a.north.x);
}

static void test_shaking_is_ignored() {
    Attitude a;
    a.reset({0, 0, 1});
    for (int i = 0; i < 100; i++) a.update({0, 0, 0}, {2, 0, 0}, 0.005f);
    near({0, 0, 1}, a.up);
}

static void test_horizon_places_pole_and_zenith() {
    Matrix m = horizon(40, 0);
    Vec pole = m * equatorial(0, 90);
    near({0, cosf(40 * kRad), sinf(40 * kRad)}, pole);
    near({0, 0, 1}, m * equatorial(0, 40));  // on the meridian at dec = latitude
    TEST_ASSERT_TRUE((horizon(0, 0) * equatorial(90, 0)).x > 0.99f);  // hour angle -6 h is due east
}

static void test_sidereal_time_at_j2000() {
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 280.46f, siderealDeg(946728000.0, 0));
}

static void test_rise_and_set() {
    bool up;
    float t;
    // On the equator a star at dec 0 on the meridian sets a little over 6 h later.
    TEST_ASSERT_TRUE(riseSet(0, 0, 0, 0, up, t) == Track::RisesAndSets);
    TEST_ASSERT_TRUE(up);
    TEST_ASSERT_FLOAT_WITHIN(400, 6 * 3600, t);
    TEST_ASSERT_TRUE(riseSet(180, 0, 0, 0, up, t) == Track::RisesAndSets);
    TEST_ASSERT_FALSE(up);
    TEST_ASSERT_TRUE(riseSet(0, 89, 40, 0, up, t) == Track::AlwaysUp);
    TEST_ASSERT_TRUE(riseSet(0, -80, 40, 0, up, t) == Track::NeverUp);
}

static void test_guidance_angles() {
    float az, alt;
    azAlt({1, 0, 0}, az, alt);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90, az);
    azAlt(turnAz({0, 1, 0}, 30), az, alt);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 30, az);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -20, turnNeeded(10, 350));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20, turnNeeded(350, 10));
}

static void test_utc_seconds() {
    TEST_ASSERT_TRUE(utcSeconds(1970, 1, 1, 0, 0, 0) == 0);
    TEST_ASSERT_TRUE(utcSeconds(2000, 1, 1, 12, 0, 0) == 946728000);
    TEST_ASSERT_TRUE(utcSeconds(2028, 2, 29, 23, 59, 59) == 1835481599);
}

static void test_name_matching() {
    char q[32];
    normalise("NGC 0224", q, sizeof q);
    TEST_ASSERT_EQUAL_STRING("ngc224", q);
    normalise("M 100", q, sizeof q);
    TEST_ASSERT_EQUAL_STRING("m100", q);
    TEST_ASSERT_EQUAL_INT(0, matchName("ngc224", "NGC0224"));
    TEST_ASSERT_EQUAL_INT(0, matchName("m31", "M31"));
    TEST_ASSERT_EQUAL_INT(1, matchName("m3", "M31"));
    TEST_ASSERT_EQUAL_INT(2, matchName("galaxy", "Andromeda Galaxy"));
    TEST_ASSERT_EQUAL_INT(-1, matchName("ga", "Andromeda Galaxy"));
    TEST_ASSERT_EQUAL_INT(-1, matchName("", "Vega"));
    TEST_ASSERT_EQUAL_INT(-1, matchName("vega", ""));
}

static void test_saved_networks() {
    static net::SavedList list;
    TEST_ASSERT_TRUE(list.put("home", "password1"));
    TEST_ASSERT_TRUE(list.put("open", ""));
    TEST_ASSERT_TRUE(list.put("home", "password2"));
    TEST_ASSERT_EQUAL_INT(2, list.count);
    TEST_ASSERT_EQUAL_STRING("password2", list.items[list.find("home")].password);
    TEST_ASSERT_FALSE(list.put("", "password1"));
    TEST_ASSERT_FALSE(list.put("a name that is far too long to be valid", ""));
    list.remove("home");
    TEST_ASSERT_EQUAL_INT(1, list.count);
    TEST_ASSERT_EQUAL_INT(0, list.find("open"));
    for (int i = 0; i < net::kMaxSaved - 1; i++) {
        char name[8];
        snprintf(name, sizeof name, "n%d", i);
        TEST_ASSERT_TRUE(list.put(name, ""));
    }
    TEST_ASSERT_FALSE(list.put("one too many", ""));
    TEST_ASSERT_TRUE(list.put("open", "password3"));  // updating still works when full
    TEST_ASSERT_TRUE(net::hashText(net::hashText(1, "ab"), "c") != net::hashText(net::hashText(1, "a"), "bc"));
}

// Astrometric J2000 positions from JPL Horizons at 2026-12-26 and 2027-06-15, 00:00 UT.
static const float kHorizons[kBodies][4] = {
    {274.17649f, -23.38013f, 82.73454f, 23.26738f},  // Sun
    {124.01217f, 21.54626f, 212.88557f, -18.65605f},  // Moon
    {269.99455f, -24.69223f, 95.72124f, 21.39584f},  // Mercury
    {225.75385f, -13.81947f, 65.85847f, 20.79017f},  // Venus
    {161.40325f, 11.18562f, 165.07991f, 7.41197f},  // Mars
    {148.91898f, 13.57793f, 144.72364f, 15.04113f},  // Jupiter
    {8.10279f, 0.79666f, 23.99774f, 7.46859f},  // Saturn
    {60.05298f, 20.44128f, 64.62725f, 21.28233f},  // Uranus
    {1.72659f, -0.75767f, 6.15535f, 1.14444f},  // Neptune
};

static float separation(Vec a, Vec b) { return atan2f(length(cross(a, b)), dot(a, b)) / kRad; }

static void test_sun_moon_planets_against_horizons() {
    const long long dates[2] = {utcSeconds(2026, 12, 26, 0, 0, 0), utcSeconds(2027, 6, 15, 0, 0, 0)};
    for (int when = 0; when < 2; when++) {
        Body body[kBodies];
        bodies(dates[when], body);
        for (int i = 0; i < kBodies; i++) {
            float error = separation(body[i].direction(), equatorial(kHorizons[i][2 * when], kHorizons[i][2 * when + 1]));
            char message[48];
            snprintf(message, sizeof message, "body %d date %d: %.3f deg", i, when, error);
            TEST_MESSAGE(message);
            TEST_ASSERT_TRUE_MESSAGE(error < 0.15f, message);
        }
    }
}

// The same source: the Moon from 51.48 N 0 E, and Jupiter in coordinates of date.
static void test_parallax_and_precession() {
    double when = utcSeconds(2026, 12, 26, 0, 0, 0);
    Body body[kBodies];
    bodies(when, body);
    Matrix toDate = precession(when);
    Body moon = fromPlace(body[kMoon], 51.48f, siderealDeg(when, 0), toDate);
    TEST_ASSERT_TRUE(separation(moon.direction(), equatorial(124.35735f, 21.00326f)) < 0.15f);
    Vec jupiter = toDate * equatorial(148.91898f, 13.57793f);
    TEST_ASSERT_TRUE(separation(jupiter, equatorial(149.28983f, 13.44771f)) < 0.02f);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.983f, body[kSun].distance());
    TEST_ASSERT_FLOAT_WITHIN(0.3f, -2.37f, body[kJupiter].mag);
}

// Satellite 00005 from the verification set published with Vallado's SGP4.
static const char* kOne = "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  4753";
static const char* kTwo = "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.82419157413667";

static void test_sgp4_reference_positions() {
    Orbit o;
    TEST_ASSERT_TRUE(parseOrbit(kOne, kTwo, o));
    TEST_ASSERT_EQUAL_INT(5, o.number);
    const double expected[2][4] = {{0, 7022.46529266, -1400.08296755, 0.03995155},
                                   {360, -7154.03120202, -3783.17682504, -3536.19412294}};
    for (auto& e : expected) {
        double r[3];
        TEST_ASSERT_TRUE(propagate(o, e[0], r));
        for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(fabs(r[i] - e[i + 1]) < 0.01);  // km
    }
}

static void test_sgp4_rejects_and_looks() {
    Orbit o;
    char damaged[80];
    strcpy(damaged, kOne);
    damaged[25] = '9';
    TEST_ASSERT_FALSE(parseOrbit(damaged, kTwo, o));
    TEST_ASSERT_FALSE(parseOrbit("1", "2", o));
    // 400 km straight above a point on the equator, with the Sun behind the Earth.
    const double r[3] = {6778.137, 0, 0}, behind[3] = {-1, 0, 0}, side[3] = {0, 1, 0};
    Look l = look(r, 0, 0, side);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90, l.altitude);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 400, l.range);
    TEST_ASSERT_TRUE(l.sunlit);
    TEST_ASSERT_FALSE(look(r, 0, 0, behind).sunlit);
}

static void test_web_setup_rules() {
    TEST_ASSERT_TRUE(web::hostAllowed("192.168.4.1", "192.168.4.1", ""));
    TEST_ASSERT_TRUE(web::hostAllowed("10.0.0.7:80", "192.168.4.1", "10.0.0.7"));
    TEST_ASSERT_FALSE(web::hostAllowed("10.0.0.70", "192.168.4.1", "10.0.0.7"));
    TEST_ASSERT_FALSE(web::hostAllowed("evil.example", "192.168.4.1", "10.0.0.7"));
    TEST_ASSERT_FALSE(web::hostAllowed("", "192.168.4.1", ""));
    TEST_ASSERT_TRUE(web::originAllowed("http://192.168.4.1", "192.168.4.1"));
    TEST_ASSERT_FALSE(web::originAllowed("http://evil.example", "192.168.4.1"));
    TEST_ASSERT_FALSE(web::originAllowed("", "192.168.4.1"));
    TEST_ASSERT_FALSE(web::originAllowed("null", "192.168.4.1"));

    web::Gate gate;
    TEST_ASSERT_TRUE(gate.attempt("0000") == web::Unlock::Closed);  // never opened
    gate.open(10042);
    TEST_ASSERT_EQUAL_STRING("0042", gate.pin);
    for (int i = 0; i < 4; i++) TEST_ASSERT_TRUE(gate.attempt("1111") == web::Unlock::Wrong);
    TEST_ASSERT_TRUE(gate.attempt("0042") == web::Unlock::Ok);
    TEST_ASSERT_TRUE(gate.attempt("1111") == web::Unlock::Closed);
    TEST_ASSERT_TRUE(gate.attempt("0042") == web::Unlock::Closed);  // too late

    float v;
    TEST_ASSERT_TRUE(web::parseDegrees("-93.5 ", 180, v));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -93.5f, v);
    TEST_ASSERT_FALSE(web::parseDegrees("91", 90, v));
    TEST_ASSERT_FALSE(web::parseDegrees("12abc", 90, v));
    TEST_ASSERT_FALSE(web::parseDegrees("", 90, v));
    TEST_ASSERT_FALSE(web::parseDegrees("nan", 90, v));
}

static void test_star_manifest() {
    std::string hash(64, 'a');
    std::string text = "{\n \"format\": 1,\n \"files\": {";
    for (const char* name : starfiles::kNames)
        text += std::string("\"") + name + "\": {\"bytes\": 100, \"count\": 2, \"sha256\": \"" + hash + "\"},";
    text += "}}";
    starfiles::Entry e[starfiles::kFiles];
    TEST_ASSERT_TRUE(starfiles::parseManifest(text.c_str(), e));
    TEST_ASSERT_EQUAL_UINT32(100, e[3].bytes);
    TEST_ASSERT_EQUAL_STRING(hash.c_str(), e[3].sha256);

    auto broken = [&](const std::string& from, const std::string& to) {
        std::string s = text;
        s.replace(s.find(from), from.size(), to);
        return starfiles::parseManifest(s.c_str(), e);
    };
    TEST_ASSERT_FALSE(broken("\"format\": 1", "\"format\": 2"));
    TEST_ASSERT_FALSE(broken("lines.bin", "other.bin"));
    TEST_ASSERT_FALSE(broken("\"bytes\": 100", "\"bytes\": 999999999"));
    TEST_ASSERT_FALSE(broken("aaaa\"}", "zzzz\"}"));
    TEST_ASSERT_FALSE(broken("\"sha256\"", "\"md5\""));  // must not borrow the next file's
    TEST_ASSERT_FALSE(starfiles::parseManifest("Not Found", e));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_gyro_turns_the_world_the_opposite_way);
    RUN_TEST(test_accelerometer_corrects_tilt_but_not_heading);
    RUN_TEST(test_shaking_is_ignored);
    RUN_TEST(test_horizon_places_pole_and_zenith);
    RUN_TEST(test_sidereal_time_at_j2000);
    RUN_TEST(test_rise_and_set);
    RUN_TEST(test_guidance_angles);
    RUN_TEST(test_utc_seconds);
    RUN_TEST(test_name_matching);
    RUN_TEST(test_saved_networks);
    RUN_TEST(test_web_setup_rules);
    RUN_TEST(test_star_manifest);
    RUN_TEST(test_sun_moon_planets_against_horizons);
    RUN_TEST(test_parallax_and_precession);
    RUN_TEST(test_sgp4_reference_positions);
    RUN_TEST(test_sgp4_rejects_and_looks);
    return UNITY_END();
}
