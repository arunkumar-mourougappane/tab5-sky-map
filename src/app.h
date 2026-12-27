// Shared types and state.
#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include <astro.h>
#include <planets.h>
#include <skymath.h>

namespace app {

constexpr int kW = 1280, kH = 720;
constexpr int kBarH = 88, kDockH = 112;
constexpr int kSheetX = 800;  // the details sheet covers the sky from here

struct Star {
    sky::Vec v;
    float ra, dec, mag, bv;
    uint32_t name;
};
struct Deep {
    sky::Vec v;
    float ra, dec, mag;
    uint32_t name, id;
    uint8_t type, messier;
};
struct Segment {
    sky::Vec a, b;
};
struct Catalog {
    Star* stars = nullptr;
    Deep* deep = nullptr;
    Segment* lines = nullptr;
    char* names = nullptr;
    int starCount = 0, deepCount = 0, lineCount = 0;
};

struct Settings {
    bool lines = true, grid = true, night = false, deepSky = true;
    uint8_t brightness = 160;
    float magLimit = 6.0f;
    uint8_t zone = 2;  // index into kZones
};

enum class Screen { Sky, Settings, Status, Align, Zone, Browse, Typing, Networks, Scan, Password, Updates, Phone };

// Display only: all calculation is in universal time.
struct Zone {
    const char* name;
    const char* rule;  // POSIX TZ
};
constexpr Zone kZones[] = {{"Universal (UT)", "UTC0"},
                           {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
                           {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
                           {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
                           {"Arizona", "MST7"},
                           {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
                           {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
                           {"Hawaii", "HST10"},
                           {"UK", "GMT0BST,M3.5.0/1,M10.5.0"},
                           {"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
                           {"India", "IST-5:30"},
                           {"Japan", "JST-9"}};
constexpr int kZoneCount = sizeof kZones / sizeof *kZones;
void applyZone();
enum class Kind { None, Star, Deep, Body, Satellite };

struct Selection {
    Kind kind = Kind::None;
    int index = 0;
};

struct State {
    Screen screen = Screen::Sky;
    Selection selected, guide, alignOn;
    bool follow = true, aligned = false, card = false;
    bool maskNames = false;  // for screenshots: show no network names
    uint32_t alignedAt = 0;
    float yaw = 135;                 // degrees added to the sensor azimuth
    float viewAz = 135, viewAlt = 35;  // used when not following
    float fov = 80;
    float lat = 40, lon = -90;
    bool fix = false;
    int satellites = 0;
    double unixAt = 0;  // UT seconds at millis() == timeAt
    uint32_t timeAt = 0;
    sky::Vec screenUp{1, 0, 0};  // sensor axis that points up the screen
    bool learnedUp = false;
};

extern Catalog catalog;
extern Settings settings;
extern State state;

inline double unixNow() { return state.unixAt + (millis() - state.timeAt) / 1000.0; }
inline float lstNow() { return sky::siderealDeg(unixNow(), state.lon); }

// catalog.cpp
bool loadCatalog();
const char* objectName(const Selection& s, char* buffer, size_t size);
bool objectData(const Selection& s, sky::Vec& v, float& ra, float& dec, float& mag);

// bodies.cpp: Sun, Moon and planets
void updateBodies();
const sky::Body& body(int index);
const char* bodyName(int index);
sky::Matrix horizonNow();  // J2000 equatorial to east, north, up
sky::Track riseSetOf(const Selection& s, bool& up, float& seconds);

// search.cpp: best matches first. Returns how many were written.
int searchCatalog(const char* query, Selection* out, int max);
int brightUp(Selection* out, int max);  // stars above the horizon, brightest first
int messierList(Selection* out, int max);
int planetList(Selection* out, int max);
int satelliteList(Selection* out, int max);

// sensors.cpp
extern SemaphoreHandle_t i2cLock;
void startSensors();
sky::Attitude attitude();
void readGps();

// sky.cpp
struct Camera {
    sky::Vec r, u, f;  // right, up the screen, out of the back; east-north-up
};
Camera camera();
void drawSky(const Camera& cam, bool cleared);
bool pickObject(int x, int y, Selection& out);

// ui.cpp
void uiBegin();
void uiFrame();
void uiRefresh();
void uiTouch(int x, int y, int dx, int dy, bool pressed, bool clicked);
void saveSettings();

// console.cpp
void consolePoll();

}  // namespace app
