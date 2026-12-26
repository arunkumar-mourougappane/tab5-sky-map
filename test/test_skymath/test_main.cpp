// Host tests: pio test -e native
#include <astro.h>
#include <netlist.h>
#include <stdio.h>
#include <search.h>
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
    return UNITY_END();
}
