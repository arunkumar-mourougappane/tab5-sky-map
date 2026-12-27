// Status bar, dock, details sheet and pages. Symbols where they are clear, words otherwise.
// Each redraw lays out the screen again and records what can be tapped.
#include <Preferences.h>
#include <SD_MMC.h>

#include <algorithm>
#include <functional>

#include "app.h"
#include "net.h"
#include "sats.h"
#include "starfiles.h"
#include "web.h"

namespace app {

using sky::Vec;

Settings settings;
State state;

namespace {

enum class Icon { Follow, Align, Night, Settings, Guide, Info, Stop, Close, Back, Plus, Minus };

struct Target {
    int16_t x, y, w, h;
    std::function<void()> act;
};
constexpr int kMaxTargets = 64;  // the keyboard alone needs 40
Target targets[kMaxTargets];
int targetCount;
enum class List { Bright, Planets, Satellites, Messier, Results };
List list = List::Bright;
int listPage;
char query[24];
char secret[64];              // password being typed
char joinName[33];            // network it is for
char forgetAsk[33];           // network awaiting "Forget?" confirmation
bool showSecret, shift, symbols;
int netPage;
const char* fieldError;       // shown under the field until the next key
net::Snapshot wifi;

// The gyro drifts about 0.7 degrees a minute and nothing corrects it but aligning again.
constexpr uint32_t kAlignStaleMs = 10 * 60 * 1000;
bool alignmentStale() { return state.aligned && millis() - state.alignedAt >= kAlignStaleMs; }

// The backlight is the largest drain: dim it when nobody is touching or moving the tablet.
constexpr uint32_t kDimAfterMs = 3 * 60 * 1000;
uint32_t activeAt;
bool dimmed;

// Joining sweeps until it ends; success and failure draw themselves, then leave.
enum class Anim { None, Joining, Success, Failure };
Anim anim;
uint32_t animAt, animStep;
bool cardDrawn;
char animName[33];
constexpr uint32_t kResultMs = 1600;
constexpr int kCardX = 440, kCardY = 200, kCardW = 400, kCardH = 340;
bool dirty = true;       // chrome and sky must be repainted
bool skyCleared = true;  // the map forgets what it had drawn

struct Palette {
    uint16_t back, panel, face, edge, ink, dim, accent, onAccent, good, warn, bad, off;
};
Palette p;

uint16_t c(uint8_t r, uint8_t g, uint8_t b) { return M5.Display.color565(r, g, b); }

void loadPalette() {
    if (settings.night)
        p = {c(6, 0, 0),    c(26, 0, 0),   c(42, 2, 0),   c(110, 20, 14), c(255, 80, 66), c(225, 68, 56),
             c(84, 8, 4),   c(255, 80, 66), c(255, 80, 66), c(255, 80, 66), c(255, 80, 66), c(190, 54, 44)};
    else
        p = {c(5, 7, 13),     c(24, 33, 58),   c(42, 57, 92),   c(90, 112, 160),  c(238, 242, 251), c(174, 187, 214),
             c(124, 188, 255), c(4, 16, 31),    c(98, 217, 154), c(255, 198, 92),  c(255, 138, 138),
             c(120, 126, 144)};
}

void target(int x, int y, int w, int h, std::function<void()> act) {
    if (targetCount < kMaxTargets) targets[targetCount++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, std::move(act)};
}

void panel(int x, int y, int w, int h, int radius = 24) {
    M5.Display.fillRoundRect(x, y, w, h, radius, p.panel);
    M5.Display.drawRoundRect(x, y, w, h, radius, p.edge);
}

void words(const char* s, int x, int y, uint16_t color, const lgfx::IFont* font = &fonts::DejaVu24,
           textdatum_t datum = textdatum_t::top_left) {
    auto& d = M5.Display;
    d.setFont(font);
    d.setTextDatum(datum);
    d.setTextColor(color);
    d.drawString(s, x, y);
    d.setTextDatum(textdatum_t::top_left);
}

void thick(int x0, int y0, int x1, int y1, uint16_t color) { M5.Display.drawWideLine(x0, y0, x1, y1, 2.0f, color); }

void icon(Icon which, int x, int y, uint16_t color, uint16_t behind) {
    auto& d = M5.Display;
    switch (which) {
        case Icon::Follow:  // a tablet in motion
            d.drawRoundRect(x - 13, y - 19, 26, 38, 4, color);
            d.drawRoundRect(x - 12, y - 18, 24, 36, 3, color);
            d.fillArc(x, y, 30, 26, 150, 210, color);
            d.fillArc(x, y, 30, 26, 330, 390, color);
            break;
        case Icon::Align:  // compass needle
            d.fillArc(x, y, 26, 22, 0, 360, color);
            d.fillTriangle(x, y - 17, x + 10, y + 12, x, y + 5, color);
            d.fillTriangle(x, y - 17, x - 10, y + 12, x, y + 5, color);
            break;
        case Icon::Night:
            d.fillCircle(x, y, 22, color);
            d.fillCircle(x + 11, y - 8, 18, behind);
            break;
        case Icon::Settings:
            for (int i = -1; i <= 1; i += 2) {
                thick(x - 24, y + i * 10, x + 24, y + i * 10, color);
                d.fillCircle(x - i * 9, y + i * 10, 8, color);
                d.fillCircle(x - i * 9, y + i * 10, 4, behind);
            }
            break;
        case Icon::Guide:
            d.fillTriangle(x + 22, y - 22, x - 22, y - 4, x - 2, y + 2, color);
            d.fillTriangle(x + 22, y - 22, x - 2, y + 2, x + 4, y + 22, color);
            break;
        case Icon::Info:
            d.fillArc(x, y, 24, 20, 0, 360, color);
            d.fillRect(x - 2, y - 2, 5, 14, color);
            d.fillCircle(x, y - 10, 3, color);
            break;
        case Icon::Stop: d.fillRoundRect(x - 16, y - 16, 32, 32, 6, color); break;
        case Icon::Close:
            thick(x - 14, y - 14, x + 14, y + 14, color);
            thick(x + 14, y - 14, x - 14, y + 14, color);
            break;
        case Icon::Back:
            thick(x + 8, y - 18, x - 10, y, color);
            thick(x - 10, y, x + 8, y + 18, color);
            break;
        case Icon::Plus: thick(x, y - 16, x, y + 16, color);  // falls through
        case Icon::Minus: thick(x - 16, y, x + 16, y, color); break;
    }
}

// A button is inset in whatever holds it; `on` marks a selected state.
void button(int x, int y, int w, int h, std::function<void()> act, bool on = false) {
    auto& d = M5.Display;
    d.fillRoundRect(x, y, w, h, 18, on ? p.accent : p.face);
    d.drawRoundRect(x, y, w, h, 18, p.edge);
    if (on && settings.night)
        for (int i = 1; i < 5; i++) d.drawRoundRect(x + i, y + i, w - 2 * i, h - 2 * i, 18 - i, p.ink);
    target(x, y, w, h, std::move(act));
}

void iconButton(int x, int y, int w, int h, Icon which, std::function<void()> act, bool on = false) {
    button(x, y, w, h, std::move(act), on);
    uint16_t behind = on ? p.accent : p.face;
    icon(which, x + w / 2, y + h / 2, on ? p.onAccent : p.ink, behind);
}

void searchGlass(int x, int y, uint16_t color) {
    M5.Display.fillArc(x - 5, y - 5, 17, 13, 0, 360, color);
    thick(x + 7, y + 7, x + 20, y + 20, color);
}

void go(Screen screen);

void iconKeyboard(int x, int y) {
    auto& d = M5.Display;
    button(x, y, 96, 88, [] { go(Screen::Typing); }, true);
    d.drawRoundRect(x + 18, y + 24, 60, 40, 6, p.onAccent);
    for (int i = 0; i < 4; i++) d.fillRect(x + 26 + i * 13, y + 34, 6, 6, p.onAccent);
    d.fillRect(x + 30, y + 50, 36, 6, p.onAccent);
}

void openNetworks();
void watchNetwork();
void animate();
bool cardShowing();
bool keyboardUp();
void wifiSymbol(int x, int y, int strength);

// Network names are hidden in screenshots taken by the test script.
const char* shownName(const char* ssid, int number) {
    static char masked[24];
    if (!state.maskNames || !*ssid) return ssid;
    snprintf(masked, sizeof masked, number ? "network %d" : "network", number);
    return masked;
}

void go(Screen screen) {
    if (state.screen == Screen::Align && screen != Screen::Align) state.alignOn = {};  // the sky moves on
    state.screen = screen;
    state.selected = {};
    dirty = true;
}

void select(const Selection& s) {
    state.selected = s;
    dirty = true;
}

// ---- status bar

struct Shown {
    int satellites, battery, wifi;
    bool fix, card, aligned, charging;
} shown;

Shown current() {
    Shown s{};
    s.satellites = state.satellites;
    s.fix = state.fix;
    s.card = state.card;
    s.wifi = net::strength();
    s.aligned = state.aligned;
    static uint32_t at = 0;
    static int level = 0;
    static bool charging = false;
    if (!at || millis() - at > 5000) {
        at = millis();
        xSemaphoreTake(i2cLock, portMAX_DELAY);
        level = M5.Power.getBatteryLevel();
        charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
        xSemaphoreGive(i2cLock);
    }
    s.battery = level;
    s.charging = charging;
    return s;
}

void wifiSymbol(int x, int y, int strength) {
    auto& d = M5.Display;
    uint16_t off = strength ? p.edge : p.dim;
    d.fillCircle(x, y - 2, 5, strength ? p.ink : off);
    d.fillArc(x, y, 24, 19, 230, 310, strength >= 2 ? p.ink : off);
    d.fillArc(x, y, 40, 35, 230, 310, strength >= 3 ? p.ink : off);
    if (!strength) thick(x - 24, y - 40, x + 24, y + 2, off);
}

void openNetworks() {
    netPage = 0;
    forgetAsk[0] = 0;
    go(Screen::Networks);
}

constexpr int kRightX = kW - 408;  // the clock, alignment and battery panel
time_t clockShown;

// Only the digits and zone are repainted each second, over their own background.
void drawClock() {
    auto& d = M5.Display;
    clockShown = (time_t)unixNow();
    struct tm local;
    localtime_r(&clockShown, &local);
    char t[12], zone[8];
    strftime(t, sizeof t, "%H:%M:%S", &local);
    strftime(zone, sizeof zone, "%Z", &local);
    d.setTextDatum(textdatum_t::top_center);
    d.setTextColor(p.ink, p.panel);
    d.setFont(&fonts::DejaVu40);
    d.setTextPadding(196);
    d.drawString(t, kRightX + 104, 10);
    d.setTextColor(p.dim, p.panel);
    d.setFont(&fonts::DejaVu18);
    d.drawString(zone, kRightX + 104, 56);
    d.setTextPadding(0);
    d.setTextDatum(textdatum_t::top_left);
}

// Heading tape over the crosshair: which way the back of the tablet faces, or its top
// edge when flat. Grey until aligned, since only alignment tells it where north is; asks
// to align again once drift has had time to add up.
constexpr int kTapeW = 360, kTapeH = 80, kTapeX = (kW - kTapeW) / 2;

void drawCompass(bool all) {
    static M5Canvas tape(&M5.Display);
    static float shownAz;
    static bool shownAligned, shownStale, ready;
    Camera cam = camera();
    float az, alt;
    sky::azAlt(sky::unit(cam.f + cam.u * -cam.f.z), az, alt);
    float delta = sky::turnNeeded(shownAz, az);
    if (!all && fabsf(delta) < 0.4f && state.aligned == shownAligned && alignmentStale() == shownStale)
        return;  // sensor noise
    // Glide towards the new heading; jump if it is far off.
    shownAz = sky::wrap360(shownAz + (all || fabsf(delta) > 30 ? delta : delta * 0.4f));
    shownAligned = state.aligned;
    shownStale = alignmentStale();
    if (!ready) {
        tape.setColorDepth(16);
        ready = tape.createSprite(kTapeW, kTapeH) != nullptr;
        if (!ready) return;
    }

    constexpr float kPerDegree = 2.8f;
    constexpr int mid = kTapeW / 2;
    static const char* points[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    bool on = state.aligned;
    tape.fillScreen(TFT_BLACK);
    tape.fillRoundRect(0, 0, kTapeW, kTapeH, 26, p.panel);
    tape.drawRoundRect(0, 0, kTapeW, kTapeH, 26, shownStale ? p.warn : p.edge);
    tape.setTextDatum(textdatum_t::middle_center);
    for (int mark = 0; mark < 360; mark += 15) {
        float from = sky::turnNeeded(shownAz, mark);
        int x = mid + lroundf(from * kPerDegree);
        if (x < 26 || x > kTapeW - 26) continue;
        bool point = mark % 45 == 0, cardinal = mark % 90 == 0;
        tape.drawFastVLine(x, 7, point ? 10 : 6, on ? p.edge : p.off);
        if (!point) continue;
        uint16_t color = !on ? p.off : !mark ? p.bad : cardinal ? p.ink : p.dim;
        tape.setTextColor(color);
        tape.setFont(cardinal ? &fonts::DejaVu40 : &fonts::DejaVu24);
        tape.drawString(points[mark / 45], x, 34);
    }
    tape.fillTriangle(mid - 9, 1, mid + 9, 1, mid, 16, on ? p.accent : p.off);
    tape.setFont(&fonts::DejaVu24);
    tape.setTextColor(on ? p.ink : p.off);
    char s[16];
    if (on) {
        snprintf(s, sizeof s, "%03d", (int)lroundf(shownAz) % 360);
        int x = shownStale ? 60 : mid;  // makes room for the request
        tape.drawString(s, x, 64);
        tape.drawCircle(x + tape.textWidth(s) / 2 + 6, 57, 3, p.ink);
        if (shownStale) {
            tape.setTextColor(p.warn);
            tape.drawString("align again", 225, 64);
        }
    } else {
        tape.drawString("not aligned", mid, 64);
    }
    tape.pushSprite(kTapeX, 4);
}

void bar(const Shown& s, bool barOnly = false) {
    auto& d = M5.Display;
    int keep = targetCount;
    d.fillRect(0, 0, kW, kBarH, TFT_BLACK);
    panel(8, 4, 300, 80, 26);
    panel(kRightX, 4, 400, 80, 26);

    uint16_t gps = s.fix ? p.ink : p.warn;  // GPS: crosshair, with the satellite count or struck out
    d.fillArc(52, 44, 16, 13, 0, 360, gps);
    thick(52, 22, 52, 34, gps), thick(52, 54, 52, 66, gps), thick(30, 44, 42, 44, gps), thick(62, 44, 74, 44, gps);
    if (s.fix) {
        char n[8];
        snprintf(n, sizeof n, "%d", s.satellites);
        words(n, 82, 32, p.ink);
    } else {
        thick(34, 26, 70, 62, gps);
    }
    wifiSymbol(164, 62, s.wifi);
    uint16_t card = s.card ? p.ink : p.bad;
    d.drawRect(238, 24, 30, 40, card), d.drawRect(239, 25, 28, 38, card);
    d.fillTriangle(256, 24, 268, 24, 268, 36, p.panel);
    thick(256, 24, 268, 36, card);
    if (!s.card) thick(243, 34, 263, 54, card), thick(263, 34, 243, 54, card);
    target(8, 4, 108, 80, [] { go(Screen::Status); });
    target(116, 4, 96, 80, [] { openNetworks(); });
    target(212, 4, 96, 80, [] { go(Screen::Status); });

    int x = kRightX;
    drawCompass(true);
    target(kTapeX, 4, kTapeW, kTapeH, [] { go(Screen::Align); });
    drawClock();
    int bx = x + 212;
    uint16_t batt = s.battery < 20 ? p.bad : p.ink;
    d.drawRoundRect(bx, 32, 48, 26, 5, batt), d.fillRect(bx + 49, 39, 5, 12, batt);
    d.fillRect(bx + 4, 36, 40 * constrain(s.battery, 0, 100) / 100, 18, batt);
    char t[8];
    snprintf(t, sizeof t, "%d%%", s.battery);
    words(t, bx + 62, 33, batt);
    if (s.charging) thick(bx + 150, 30, bx + 142, 46, p.warn), thick(bx + 142, 46, bx + 152, 44, p.warn), thick(bx + 152, 44, bx + 144, 60, p.warn);
    target(x, 4, 400, 80, [] { go(Screen::Status); });
    if (barOnly) targetCount = keep;
}

// ---- dock

void zoom(float factor) {
    state.fov = constrain(state.fov * factor, 30.0f, 110.0f);
    dirty = true;
}

void dock() {
    auto& d = M5.Display;
    int y = kH - kDockH;
    d.fillRect(0, y, kW, kDockH, TFT_BLACK);
    panel(8, y + 4, kW - 16, kDockH - 8, 28);
    int top = y + 12, h = 88;
    if (state.guide.kind != Kind::None) {  // guide words are filled in every frame
        iconButton(16, top, 180, h, Icon::Stop, [] { state.guide = {}, dirty = true; });
        iconButton(kW - 196, top, 180, h, Icon::Info, [] { select(state.guide); });
        return;
    }
    const int w = 172, gap = 8;
    int x = 16;
    button(x, top, w, h, [] { listPage = 0, go(Screen::Browse); });
    searchGlass(x + w / 2, top + h / 2, p.ink);
    x += w + gap;
    iconButton(x, top, w, h, Icon::Follow, [] { state.follow = !state.follow, dirty = true; }, state.follow);
    x += w + gap;
    iconButton(x, top, w, h, Icon::Align, [] { go(Screen::Align); });
    x += w + gap;
    iconButton(x, top, w, h, Icon::Night, [] { settings.night = !settings.night, saveSettings(), dirty = true; }, settings.night);
    x += w + gap;
    iconButton(x, top, w, h, Icon::Settings, [] { go(Screen::Settings); });
    x += w + gap;
    iconButton(x, top, 168, h, Icon::Minus, [] { zoom(1.25f); });
    x += 168 + gap;
    iconButton(x, top, 168, h, Icon::Plus, [] { zoom(0.8f); });
}

void guideWords() {
    Vec v;
    float ra, dec, mag;
    if (!objectData(state.guide, v, ra, dec, mag)) return;
    float az, alt, viewAz, viewAlt;
    sky::azAlt(horizonNow() * v, az, alt);
    sky::azAlt(camera().f, viewAz, viewAlt);
    float turn = sky::turnNeeded(viewAz, az), tilt = alt - viewAlt;
    char name[32], line[96];
    objectName(state.guide, name, sizeof name);
    if (fabsf(turn) < 1 && fabsf(tilt) < 1) snprintf(line, sizeof line, "%s: on target", name);
    else {
        int places = fabsf(turn) < 10 && fabsf(tilt) < 10 ? 1 : 0;  // finer for the last few degrees
        snprintf(line, sizeof line, "%s: %s %.*f, %s %.*f%s", name, turn >= 0 ? "right" : "left", places, fabsf(turn),
                 tilt >= 0 ? "up" : "down", places, fabsf(tilt), alt < 0 ? " (below horizon)" : "");
    }
    static char last[96];
    static uint32_t drawnAt = 0;
    // Tenths flicker with sensor noise, so repaint at most five times a second.
    if (millis() - drawnAt < (strcmp(line, last) ? 200u : 2000u)) return;
    strcpy(last, line);
    drawnAt = millis();
    M5.Display.fillRect(212, kH - kDockH + 14, kW - 424, 84, p.panel);
    words(line, kW / 2, kH - kDockH / 2, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
}

// ---- details sheet

// One line of changing text, painted over its old self so it does not flicker.
int live(const char* text, int x, int y, int padding, uint16_t color, const lgfx::IFont* font) {
    auto& d = M5.Display;
    d.setFont(font);
    d.setTextColor(color, p.panel);
    d.setTextPadding(padding);
    d.drawString(text, x, y);
    d.setTextPadding(0);
    return d.textWidth(text);
}

// Height, direction and time to rise or set, redrawn each second.
void sheetValues() {
    Vec v;
    float ra, dec, mag;
    if (!objectData(state.selected, v, ra, dec, mag)) return;
    auto& d = M5.Display;
    int x = kSheetX + 8 + 20, y = kBarH + 4;
    float az, alt;
    sky::azAlt(horizonNow() * v, az, alt);
    uint16_t color = alt < 0 ? p.warn : p.ink;

    // A number, a ring for the degree sign, then a word.
    static int heightEnd;
    char s[48];
    snprintf(s, sizeof s, "%.1f", fabsf(alt));
    int w = live(s, x, y + 112, 0, color, &fonts::DejaVu56);
    d.fillRect(x + w, y + 112, 24, 60, p.panel);
    d.drawCircle(x + w + 9, y + 120, 6, color);
    d.drawCircle(x + w + 9, y + 120, 5, color);
    int end = x + w + 24 + live(alt < 0 ? "below" : "up", x + w + 24, y + 112, 0, color, &fonts::DejaVu56);
    if (heightEnd > end) d.fillRect(end, y + 112, heightEnd - end, 60, p.panel);
    heightEnd = end;

    snprintf(s, sizeof s, "Azimuth %.1f", az);
    w = live(s, x, y + 186, 0, p.ink, &fonts::DejaVu24);
    d.fillRect(x + w, y + 186, 40, 28, p.panel);
    d.drawCircle(x + w + 8, y + 191, 4, p.ink);

    if (state.selected.kind == Kind::Satellite) {
        const sky::Look& l = sats::look(state.selected.index);
        snprintf(s, sizeof s, "%.0f km away, %s", l.range, l.sunlit ? "sunlit" : "in shadow");
        live(s, x, y + 222, 432, p.ink, &fonts::DejaVu24);
        const sats::Pass& pass = sats::nextPass(state.selected.index);
        if (!pass.found) {
            live("No pass above 10 in the next day", x, y + 258, 432, p.ink, &fonts::DejaVu24);
            live("", x, y + 298, 432, p.dim, &fonts::DejaVu24);
            return;
        }
        time_t when = (time_t)(pass.now ? pass.set : pass.rise);
        struct tm local;
        localtime_r(&when, &local);
        snprintf(s, sizeof s, "%s %02d:%02d:%02d", pass.now ? "Up now, until" : "Next pass", local.tm_hour, local.tm_min,
                 local.tm_sec);
        live(s, x, y + 258, 432, p.ink, &fonts::DejaVu24);
        static const char* sides[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        snprintf(s, sizeof s, "up to %.0f, from %s, %s", pass.highest, sides[(int)lroundf(pass.from / 45) % 8],
                 pass.visible ? "visible" : "not visible");
        live(s, x, y + 298, 432, pass.visible ? p.good : p.dim, &fonts::DejaVu24);
        return;
    }

    bool up;
    float seconds;
    auto track = riseSetOf(state.selected, up, seconds);
    if (track == sky::Track::AlwaysUp) snprintf(s, sizeof s, "Never sets here");
    else if (track == sky::Track::NeverUp) snprintf(s, sizeof s, "Never rises here");
    else {
        time_t when = (time_t)(unixNow() + seconds);
        struct tm local;
        localtime_r(&when, &local);
        int left = (int)seconds;
        snprintf(s, sizeof s, "%s %02d:%02d:%02d, in %d:%02d:%02d", up ? "Sets" : "Rises", local.tm_hour, local.tm_min,
                 local.tm_sec, left / 3600, left / 60 % 60, left % 60);
    }
    live(s, x, y + 258, 432, p.ink, &fonts::DejaVu24);
}

void sheet() {
    Vec v;
    float ra, dec, mag;
    if (!objectData(state.selected, v, ra, dec, mag)) return;
    int x = kSheetX + 8, y = kBarH + 4, w = kW - x - 8, h = kH - kDockH - y - 4;
    M5.Display.fillRect(kSheetX, kBarH, kW - kSheetX, kH - kDockH - kBarH, TFT_BLACK);
    panel(x, y, w, h, 28);
    static const char* types[] = {"Object", "Galaxy", "Open cluster", "Globular cluster", "Planetary nebula", "Nebula",
                                  "HII region", "Supernova remnant", "Reflection nebula", "Emission nebula",
                                  "Cluster with nebula", "Galaxy pair", "Galaxy triplet", "Galaxy group",
                                  "Association", "Star", "Double star", "Dark nebula", "Nova", "Object"};
    char name[32], s[64];
    objectName(state.selected, name, sizeof name);
    bool isBody = state.selected.kind == Kind::Body, isSun = isBody && state.selected.index == sky::kSun;
    bool isSatellite = state.selected.kind == Kind::Satellite;
    const char* kind = isSatellite ? "Satellite"
                       : isBody    ? (isSun ? "Star" : state.selected.index == sky::kMoon ? "Moon" : "Planet")
                       : state.selected.kind == Kind::Star
                           ? "Star"
                           : types[min<int>(catalog.deep[state.selected.index].type, 19)];
    words(kind, x + 20, y + 14, settings.night ? p.ink : p.accent);
    words(name, x + 20, y + 46, p.ink, &fonts::DejaVu40);
    iconButton(x + w - 100, y + 10, 90, 88, Icon::Close, [] { state.selected = {}, dirty = true; });

    if (isBody && state.selected.index == sky::kMoon)
        snprintf(s, sizeof s, "%.0f%% lit, %.0f km away", body(sky::kMoon).lit * 100,
                 body(sky::kMoon).distance() * sky::kAuKm);
    else if (isBody && !isSun)
        snprintf(s, sizeof s, "Magnitude %.1f, %.2f AU away", mag, body(state.selected.index).distance());
    else if (mag > 90) snprintf(s, sizeof s, "Magnitude -");
    else snprintf(s, sizeof s, "Magnitude %.1f", mag);
    if (!isSatellite) words(s, x + 20, y + 222, p.ink);
    sheetValues();
    int minutes = (int)lroundf(ra / 15 * 60) % 1440;
    snprintf(s, sizeof s, "RA %dh %02dm   Dec %+.1f", minutes / 60, minutes % 60, dec);
    if (!isSatellite) words(s, x + 20, y + 298, p.dim);
    else {
        float age = sats::ageDays(state.selected.index);
        snprintf(s, sizeof s, "Orbit data %.1f days old%s", age, age > 3 ? ", may be off" : "");
        words(s, x + 20, y + 338, age > 3 ? p.warn : p.dim);
    }

    if (isSun) {
        words("Never look at the Sun through", x + 20, y + 336, p.warn);
        words("binoculars or a telescope.", x + 20, y + 366, p.warn);
    }
    int bw = isSatellite ? w - 24 : (w - 36) / 2;  // nothing aligns on a moving satellite
    iconButton(x + 12, y + h - 100, bw, 88, Icon::Guide,
               [] { state.guide = state.selected, state.selected = {}, state.follow = true, dirty = true; }, true);
    if (!isSatellite)
        iconButton(x + 24 + bw, y + h - 100, bw, 88, Icon::Align, [] {
            state.alignOn = state.selected;
            go(Screen::Align);
        });
}

// ---- pages

void pageFrame(const char* title) {
    M5.Display.fillRect(0, kBarH, kW, kH - kBarH, p.back);
    iconButton(16, kBarH + 10, 96, 88, Icon::Back, [] { go(Screen::Sky); });
    words(title, 132, kBarH + 34, p.ink, &fonts::DejaVu40);
}

void toggleRow(int x, int y, const char* label, const char* value, std::function<void()> act) {
    panel(x, y, 616, 92, 24);
    words(label, x + 24, y + 34, p.ink);
    words(value, x + 592, y + 34, settings.night ? p.ink : p.accent, &fonts::DejaVu24,
          textdatum_t::top_right);
    target(x, y, 616, 92, std::move(act));
}

void settingsPage() {
    pageFrame("Settings");
    button(kW - 112, kBarH + 10, 96, 88, [] { go(Screen::Phone); }, true);  // setup from a phone
    M5.Display.drawRoundRect(kW - 82, kBarH + 22, 36, 62, 8, p.onAccent);
    M5.Display.drawRoundRect(kW - 81, kBarH + 23, 34, 60, 7, p.onAccent);
    M5.Display.fillRect(kW - 70, kBarH + 74, 12, 4, p.onAccent);
    auto changed = [] { saveSettings(), dirty = true; };
    int y = kBarH + 112;
    toggleRow(16, y, "Constellation lines", settings.lines ? "On" : "Off", [changed] { settings.lines = !settings.lines, changed(); });
    toggleRow(648, y, "Altitude and azimuth grid", settings.grid ? "On" : "Off", [changed] { settings.grid = !settings.grid, changed(); });
    toggleRow(16, y + 100, "Night (red) mode", settings.night ? "On" : "Off", [changed] { settings.night = !settings.night, changed(); });
    char s[16];
    snprintf(s, sizeof s, "mag %.1f", settings.magLimit);
    toggleRow(648, y + 100, "Faintest star", s, [changed] {
        settings.magLimit = settings.magLimit >= 6.4f ? 4.0f : settings.magLimit >= 5.9f ? 6.5f : settings.magLimit >= 4.9f ? 6.0f : 5.0f;
        changed();
    });
    snprintf(s, sizeof s, "%d%%", (settings.brightness * 100 + 127) / 255);
    toggleRow(16, y + 200, "Brightness", s, [changed] {
        settings.brightness = settings.brightness >= 255 ? 40 : settings.brightness >= 160 ? 255 : settings.brightness >= 90 ? 160 : 90;
        changed();
    });
    toggleRow(648, y + 200, "Relearn which way is up", state.learnedUp ? "Learned" : "Waiting", [] {
        state.learnedUp = false, go(Screen::Sky);
    });
    toggleRow(16, y + 300, "Time zone", kZones[settings.zone].name, [] { go(Screen::Zone); });
    toggleRow(648, y + 300, "Messier and deep-sky rings", settings.deepSky ? "On" : "Off",
              [changed] { settings.deepSky = !settings.deepSky, changed(); });
    toggleRow(16, y + 400, "Wi-Fi networks", net::strength() ? "Connected" : "Off line", openNetworks);
    toggleRow(648, y + 400, "Database updates", "", [] { go(Screen::Updates); });
}

void zonePage() {
    pageFrame("Time zone");
    for (int i = 0; i < kZoneCount; i++) {
        int x = 16 + (i % 3) * 420, y = kBarH + 112 + (i / 3) * 104;
        button(x, y, 408, 92, [i] {
            settings.zone = i;
            applyZone();
            saveSettings();
            go(Screen::Settings);
        }, settings.zone == i);
        words(kZones[i].name, x + 204, y + 46, settings.zone == i ? p.onAccent : p.ink, &fonts::DejaVu24,
              textdatum_t::middle_center);
    }
}

void statusPage() {
    pageFrame("Status");
    int y = kBarH + 112;
    auto row = [&](const char* title, const char* detail, uint16_t color) {
        panel(16, y, kW - 32, 84, 24);
        words(title, 40, y + 30, color);
        words(detail, 420, y + 30, p.ink);
        y += 92;
    };
    char s[96];
    if (state.fix) {
        snprintf(s, sizeof s, "%d satellites", state.satellites);
        row("GPS has a fix.", s, p.good);
    } else {
        row("No GPS fix.", "Using an example location until there is one.", p.warn);
    }
    if (state.card) {
        snprintf(s, sizeof s, "%d stars, %d deep-sky objects", catalog.starCount, catalog.deepCount);
        row("SD card read.", s, p.good);
    } else {
        row("No star files.", "Insert the card with /skymap and restart.", p.bad);
    }
    if (state.aligned) {
        unsigned long minutes = (millis() - state.alignedAt) / 60000;
        if (alignmentStale()) {
            snprintf(s, sizeof s, "%lu min ago, so the map may have drifted. Align again.", minutes);
            row("Alignment is old.", s, p.warn);
        } else {
            snprintf(s, sizeof s, "%lu min ago", minutes);
            row("Aligned.", s, p.good);
        }
    } else {
        row("Not aligned.", "Left and right may be wrong.", p.warn);
    }
    net::read(wifi);
    if (*wifi.connected) row("Wi-Fi connected.", shownName(wifi.connected, 0), p.good);
    else row("Wi-Fi off line.", "The sky map works without it.", p.dim);
}

// ---- search

int keysEnd;  // targets before this index belong to the keyboard

void choose(const Selection& what) {
    Vec v;
    float ra, dec, mag;
    if (!objectData(what, v, ra, dec, mag)) return;
    if (!state.follow) sky::azAlt(horizonNow() * v, state.viewAz, state.viewAlt);
    go(Screen::Sky);
    select(what);
}

void describe(const Selection& what, char* out, size_t size) {
    char name[32];
    objectName(what, name, sizeof name);
    const char* common = what.kind == Kind::Deep ? catalog.names + catalog.deep[what.index].name : "";
    if (*common) snprintf(out, size, "%s  %.32s", name, common);
    else snprintf(out, size, "%s", name);
}

void pageArrows(int& page, int top) {
    auto arrow = [&page](int y, int way) {
        button(kW - 152, y, 136, 140, [&page, way] { page += way, dirty = true; });
        int cx = kW - 84, cy = y + 70;
        M5.Display.fillTriangle(cx - 26, cy - 14 * way, cx + 26, cy - 14 * way, cx, cy + 18 * way, p.ink);
    };
    arrow(top, -1);
    arrow(top + 240, 1);
}

void browsePage() {
    pageFrame("Find an object");
    iconKeyboard(kW - 112, kBarH + 10);
    static const char* titles[] = {"Bright now", "Planets", "Satellites", "Messier", "Results"};
    for (int i = 0; i < (*query ? 5 : 4); i++) {
        int x = 16 + i * 236;
        button(x, kBarH + 110, 224, 88, [i] { list = (List)i, listPage = 0, dirty = true; }, list == (List)i);
        words(titles[i], x + 112, kBarH + 154, list == (List)i ? p.onAccent : p.ink, &fonts::DejaVu24,
              textdatum_t::middle_center);
    }
    static Selection items[128];
    int count = list == List::Bright ? brightUp(items, 60)
                : list == List::Planets ? planetList(items, 128)
                : list == List::Satellites ? satelliteList(items, 128)
                : list == List::Messier ? messierList(items, 128)
                                        : searchCatalog(query, items, 60);
    constexpr int kRows = 4;
    int pages = max(1, (count + kRows - 1) / kRows);
    listPage = constrain(listPage, 0, pages - 1);
    sky::Matrix m = horizonNow();
    int y = kBarH + 208;
    if (!count)
        words(list == List::Results      ? "No match. Try Vega or M31."
              : list == List::Satellites ? "No orbit data yet. Connect Wi-Fi, then Settings, Database updates."
                                         : "Nothing to list.",
              40, y + 30, p.ink);
    for (int i = listPage * kRows; i < min(count, (listPage + 1) * kRows); i++, y += 100) {
        Selection what = items[i];
        char label[72], where[24];
        describe(what, label, sizeof label);
        Vec v;
        float ra, dec, mag, az, alt;
        objectData(what, v, ra, dec, mag);
        sky::azAlt(m * v, az, alt);
        if (alt > 0) snprintf(where, sizeof where, "up %.0f", alt);
        else snprintf(where, sizeof where, "below horizon");
        panel(16, y, 1096, 92, 24);
        words(label, 44, y + 46, p.ink, &fonts::DejaVu40, textdatum_t::middle_left);
        words(where, 1086, y + 46, alt > 0 ? p.good : p.dim, &fonts::DejaVu24, textdatum_t::middle_right);
        target(16, y, 1096, 92, [what] { choose(what); });
    }
    char pageText[16];
    snprintf(pageText, sizeof pageText, "%d/%d", listPage + 1, pages);
    words(pageText, kW - 84, kBarH + 408, p.dim, &fonts::DejaVu24, textdatum_t::middle_center);
    pageArrows(listPage, kBarH + 208);
}

bool typingSecret() { return state.screen == Screen::Password; }

// The text field and what goes under it; redrawn on every key without touching the keys.
void typed() {
    auto& d = M5.Display;
    targetCount = keysEnd;
    d.startWrite();
    int width = typingSecret() ? 900 : 1020;
    d.fillRect(124, 10, width, 88, p.panel);
    d.drawRect(124, 10, width, 88, settings.night ? p.ink : p.accent);
    d.fillRect(0, 108, kW, 108, p.back);
    char line[80];
    if (typingSecret()) {
        size_t n = strlen(secret);
        if (showSecret) snprintf(line, sizeof line, "%s_", secret);
        else {
            memset(line, '*', n);
            strcpy(line + n, "_");
        }
        const lgfx::IFont* font = d.textWidth(line, &fonts::DejaVu40) > width - 56 ? &fonts::DejaVu18 : &fonts::DejaVu40;
        words(n ? line : "Password_", 152, 54, n ? p.ink : p.dim, font, textdatum_t::middle_left);
        if (fieldError) words(fieldError, kW / 2, 160, p.bad, &fonts::DejaVu24, textdatum_t::middle_center);
        else {
            snprintf(line, sizeof line, "Password for %s, 8 to 63 characters.", shownName(joinName, 0));
            words(line, kW / 2, 160, p.dim, &fonts::DejaVu24, textdatum_t::middle_center);
        }
    } else {
        snprintf(line, sizeof line, "%s_", query);
        words(*query ? line : "Name or number_", 152, 54, *query ? p.ink : p.dim, &fonts::DejaVu40, textdatum_t::middle_left);
        Selection best[4];
        int n = searchCatalog(query, best, 4);
        if (*query && !n) words("No match. Try Vega or M31.", kW / 2, 160, p.ink, &fonts::DejaVu24, textdatum_t::middle_center);
        for (int i = 0; i < n; i++) {
            Selection what = best[i];
            char name[32];
            objectName(what, name, sizeof name);
            button(16 + i * 314, 116, 306, 92, [what] { choose(what); });
            const char* common = what.kind == Kind::Deep ? catalog.names + catalog.deep[what.index].name : "";
            words(name, 169 + i * 314, *common ? 146 : 162, p.ink, &fonts::DejaVu24, textdatum_t::middle_center);
            if (*common) {
                char brief[22];
                snprintf(brief, sizeof brief, strlen(common) < sizeof brief ? "%s" : "%.18s...", common);
                words(brief, 169 + i * 314, 178, p.dim, &fonts::DejaVu18, textdatum_t::middle_center);
            }
        }
    }
    d.endWrite();
}

void press(char key) {
    char* text = typingSecret() ? secret : query;
    size_t size = typingSecret() ? sizeof secret : sizeof query, n = strlen(text);
    fieldError = nullptr;
    if (key == '\b') {
        if (n) text[n - 1] = 0;
    } else if (n + 1 < size) {
        text[n] = key, text[n + 1] = 0;
    }
    typed();
}

void submit() {
    if (!typingSecret()) {
        list = *query ? List::Results : List::Bright, listPage = 0, go(Screen::Browse);
        return;
    }
    if (strlen(secret) < 8) {
        fieldError = "That password is too short. It needs at least 8 characters.";
        typed();
        return;
    }
    net::join(joinName, secret);
    memset(secret, 0, sizeof secret);
    openNetworks();
}

void eye(int x, int y, uint16_t color, uint16_t behind) {
    auto& d = M5.Display;
    d.fillEllipse(x, y, 30, 18, color);
    d.fillEllipse(x, y, 24, 13, behind);
    d.fillCircle(x, y, 9, color);
}

void typingPage() {
    bool hidden = typingSecret();
    M5.Display.fillScreen(p.back);
    iconButton(16, 10, 96, 88, Icon::Back, [] {
        memset(secret, 0, sizeof secret);
        go(typingSecret() ? Screen::Networks : Screen::Browse);
    });
    iconButton(1156, 10, 108, 88, Icon::Close, [] {
        (typingSecret() ? secret : query)[0] = 0;
        fieldError = nullptr;
        typed();
    });
    if (hidden) {
        button(1036, 10, 108, 88, [] { showSecret = !showSecret, dirty = true; }, showSecret);
        eye(1090, 54, showSecret ? p.onAccent : p.ink, showSecret ? p.accent : p.face);
    }
    static const char* letters[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
    static const char* capitals[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    static const char* marks[] = {"!@#$%^&*()", "-_=+[]{};:", "'\",.<>/?~", "\\|`"};
    const char* const* rows = !hidden ? letters : symbols ? marks : shift ? capitals : letters;
    for (int r = 0; r < 4; r++) {
        int n = strlen(rows[r]), x = (kW - (n * 126 - 8)) / 2, y = 228 + r * 96;
        for (int i = 0; i < n; i++, x += 126) {
            char key = rows[r][i];
            button(x, y, 118, 88, [key] { press(key); });
            char label[2] = {key, 0};
            words(label, x + 59, y + 44, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
        }
    }
    // Passwords need capitals and punctuation; the search box does not.
    int spaceX = 230, spaceW = 440;
    if (hidden) {
        spaceX = 390, spaceW = 280;
        button(70, 612, 150, 88, [] { shift = !shift, symbols = false, dirty = true; }, shift && !symbols);
        uint16_t up = shift && !symbols ? p.onAccent : p.ink;
        M5.Display.fillTriangle(145, 632, 121, 660, 169, 660, up);
        M5.Display.fillRect(135, 660, 21, 20, up);
        button(230, 612, 150, 88, [] { symbols = !symbols, dirty = true; });
        words(symbols ? "abc" : "#+=", 305, 656, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
    }
    button(spaceX, 612, spaceW, 88, [] { press(' '); });
    int mid = spaceX + spaceW / 2;
    thick(mid - 60, 652, mid - 60, 670, p.ink), thick(mid - 60, 670, mid + 60, 670, p.ink), thick(mid + 60, 670, mid + 60, 652, p.ink);
    button(682, 612, 200, 88, [] { press('\b'); });  // backspace: a tag pointing left, with a cross
    thick(750, 656, 772, 634, p.ink), thick(772, 634, 822, 634, p.ink), thick(822, 634, 822, 678, p.ink);
    thick(822, 678, 772, 678, p.ink), thick(772, 678, 750, 656, p.ink);
    thick(785, 646, 805, 666, p.ink), thick(805, 646, 785, 666, p.ink);
    button(894, 612, 244, 88, submit, true);
    thick(988, 656, 1006, 674, p.onAccent), thick(1006, 674, 1044, 636, p.onAccent);
    keysEnd = targetCount;
    typed();
}

// ---- Wi-Fi

void networkRow(int y, const char* name, const char* state, uint16_t stateColor, int strength,
                std::function<void()> act, int width) {
    panel(16, y, width, 92, 24);
    if (strength >= 0) wifiSymbol(64, y + 66, strength);
    words(name, strength >= 0 ? 112 : 44, y + 46, p.ink, &fonts::DejaVu40, textdatum_t::middle_left);
    words(state, 16 + width - 28, y + 46, stateColor, &fonts::DejaVu24, textdatum_t::middle_right);
    target(16, y, width, 92, std::move(act));
}

void pageNumber(int count, int rows) {
    int pages = max(1, (count + rows - 1) / rows);
    netPage = constrain(netPage, 0, pages - 1);
    char s[16];
    snprintf(s, sizeof s, "%d/%d", netPage + 1, pages);
    words(s, kW - 84, kBarH + 372, p.dim, &fonts::DejaVu24, textdatum_t::middle_center);
}

void askPassword(const char* ssid) {
    strlcpy(joinName, ssid, sizeof joinName);
    memset(secret, 0, sizeof secret);
    showSecret = shift = symbols = false;
    fieldError = nullptr;
    go(Screen::Password);
}

// The last thing that happened, said plainly.
void eventLine(int y) {
    char s[120];
    const char* name = shownName(wifi.subject, 0);
    uint16_t color = p.ink;
    switch (wifi.event) {
        case net::Event::Joining:
        case net::Event::Joined: return;
        case net::Event::WrongPassword:
            snprintf(s, sizeof s, "Could not join %s. Tap here to type the password again.", name), color = p.bad;
            target(16, y - 16, 1096, 56, [ssid = String(wifi.subject)] { askPassword(ssid.c_str()); });
            break;
        case net::Event::NotInRange:
            snprintf(s, sizeof s, "Could not reach %s. Move closer and try again.", name), color = p.bad;
            break;
        case net::Event::Full:
            snprintf(s, sizeof s, "Connected, but not saved: 16 networks are saved. Forget one first."), color = p.warn;
            break;
        default:
            snprintf(s, sizeof s, *wifi.connected ? "Connected." : "Not connected. The sky map works without Wi-Fi.");
    }
    words(s, 24, y, color);
}

void networksPage() {
    net::read(wifi);
    pageFrame("Saved networks");
    button(kW - 112, kBarH + 10, 96, 88, [] { netPage = 0, net::scan(), go(Screen::Scan); }, true);
    searchGlass(kW - 64, kBarH + 54, p.onAccent);
    eventLine(kBarH + 120);
    constexpr int kRows = 4;
    pageNumber(wifi.saved.count, kRows);
    if (!wifi.saved.count)
        words("No saved networks. Press the magnifier to scan and add one.", 40, kBarH + 210, p.ink);
    int y = kBarH + 160;
    for (int i = netPage * kRows; i < min(wifi.saved.count, (netPage + 1) * kRows); i++, y += 100) {
        char ssid[33];
        strlcpy(ssid, wifi.saved.items[i].ssid, sizeof ssid);
        bool here = !strcmp(ssid, wifi.connected);
        networkRow(y, shownName(ssid, i + 1), here ? "Connected" : "Join", here ? p.good : p.dim, here ? wifi.strength : -1,
                   [ssid = String(ssid), here] {
                       if (!here) net::join(ssid.c_str(), nullptr);
                   },
                   984);
        iconButton(1012, y, 100, 92, Icon::Close, [ssid = String(ssid)] {
            strlcpy(forgetAsk, ssid.c_str(), sizeof forgetAsk);
            dirty = true;
        });
    }
    pageArrows(netPage, kBarH + 160);
    if (*forgetAsk) {  // only the two answers can be pressed
        targetCount = 0;
        panel(280, 250, 720, 300, 32);
        char s[64];
        snprintf(s, sizeof s, "Forget %s?", shownName(forgetAsk, 0));
        words(s, 320, 290, p.ink, &fonts::DejaVu40);
        words("The saved password is deleted. You will need", 320, 356, p.ink);
        words("to type it again to reconnect.", 320, 388, p.ink);
        button(320, 440, 300, 88, [] { forgetAsk[0] = 0, dirty = true; }, true);
        words("Keep", 470, 484, p.onAccent, &fonts::DejaVu40, textdatum_t::middle_center);
        button(660, 440, 300, 88, [] { net::forget(forgetAsk), forgetAsk[0] = 0, dirty = true; });
        words("Forget network", 810, 484, p.bad, &fonts::DejaVu24, textdatum_t::middle_center);
    }
}

void scanPage() {
    net::read(wifi);
    pageFrame("Networks in range");
    button(kW - 112, kBarH + 10, 96, 88, [] { netPage = 0, net::scan(); }, true);
    searchGlass(kW - 64, kBarH + 54, p.onAccent);
    words(wifi.scanning ? "Scanning..." : "2.4 GHz networks only. Tap one to join it.", 24, kBarH + 120, p.dim);
    constexpr int kRows = 4;
    pageNumber(wifi.foundCount, kRows);
    if (!wifi.foundCount && !wifi.scanning && wifi.scanned)
        words("No networks found. Move closer to the router and scan again.", 40, kBarH + 210, p.ink);
    int y = kBarH + 160;
    for (int i = netPage * kRows; i < min(wifi.foundCount, (netPage + 1) * kRows); i++, y += 100) {
        const net::Found& f = wifi.found[i];
        bool saved = wifi.saved.find(f.ssid) >= 0, open = f.open;
        networkRow(y, shownName(f.ssid, i + 1), saved ? "Saved" : open ? "Open" : "Password", saved ? p.good : p.dim,
                   f.strength,
                   [ssid = String(f.ssid), saved, open] {
                       if (saved || open) {
                           net::join(ssid.c_str(), saved ? nullptr : "");
                           openNetworks();
                           return;
                       }
                       askPassword(ssid.c_str());
                   },
                   1096);
    }
    pageArrows(netPage, kBarH + 160);
}

// ---- setup from a phone

void phonePage() {
    pageFrame("Set up from a phone");
    web::Info in = web::info();
    int y = kBarH + 112;
    panel(16, y, kW - 32, 396, 28);
    if (!in.running) {
        if (in.closed == web::Closed::No) {
            words("Starting...", 48, y + 40, p.ink, &fonts::DejaVu40);
            return;
        }
        words(in.closed == web::Closed::Idle ? "Setup closed after 10 minutes without use."
                                             : "Setup closed after 5 wrong PINs.",
              48, y + 40, p.warn, &fonts::DejaVu40);
        button(48, y + 130, 300, 92, [] { web::restart(); }, true);
        words("Start again", 198, y + 176, p.onAccent, &fonts::DejaVu40, textdatum_t::middle_center);
        return;
    }
    char s[96];
    int x = 420;
    if (*in.ownIp) {
        snprintf(s, sizeof s, "WIFI:T:WPA;S:%s;P:%s;;", in.name, in.password);
        M5.Display.fillRect(40, y + 24, 348, 348, TFT_WHITE);  // codes need a light border
        M5.Display.qrcode(s, 56, y + 40, 316, 3);
        snprintf(s, sizeof s, "1. Scan to join %s", in.name);
        words(s, x, y + 28, p.ink, &fonts::DejaVu40);
        snprintf(s, sizeof s, "or type the password %s", in.password);
        words(s, x, y + 82, p.dim);
        snprintf(s, sizeof s, "2. Open http://%s", in.ownIp);
        words(s, x, y + 128, p.ink, &fonts::DejaVu40);
    } else {
        x = 48;
        words("The tablet could not start its own network.", x, y + 28, p.warn, &fonts::DejaVu40);
    }
    words("3. Type this PIN", x, y + 186, p.ink, &fonts::DejaVu40);
    words(in.pin, x + 390, y + 176, settings.night ? p.ink : p.accent, &fonts::DejaVu72);
    if (*in.homeIp) {
        snprintf(s, sizeof s, "Phone already on your Wi-Fi? Open http://%s instead.", in.homeIp);
        words(s, x, y + 282, p.dim);
    }
    if (in.saved) words("Saved from the phone.", x, y + 320, p.good);
    words("Closes when you leave this screen, or after 10 minutes without use.", x, y + 356, p.dim, &fonts::DejaVu18);
}

// ---- battery

void backlight() {
    static int applied = -1;
    int wanted = settings.brightness;
    // A QR code is mostly white: keep it low at night.
    if (settings.night && state.screen == Screen::Phone) wanted = min(wanted, 40);
    if (dimmed) wanted = min(wanted, 20);
    if (wanted == applied) return;
    applied = wanted;
    M5.Display.setBrightness(wanted);
}

// Moving the tablet counts as use; so does following a guide. The threshold is well above
// what gyro drift adds in kDimAfterMs.
void watchStillness() {
    static Vec facing, top;
    Camera cam = camera();
    if (dot(cam.f, facing) < cosf(5 * sky::kRad) || dot(cam.u, top) < cosf(5 * sky::kRad)) {
        facing = cam.f, top = cam.u;
        activeAt = millis();
    }
    if (state.guide.kind != Kind::None || state.screen == Screen::Phone) activeAt = millis();
    dimmed = millis() - activeAt > kDimAfterMs;
}

// At rest the sky creeps: redraw it five times a second instead of sixty.
bool worthDrawing(const Camera& cam) {
    static Vec facing, right;
    static uint32_t at;
    bool moved = dot(cam.f, facing) < cosf(0.05f * sky::kRad) || dot(cam.r, right) < cosf(0.05f * sky::kRad);
    bool busy = state.guide.kind != Kind::None || millis() - activeAt < 500;  // guide text, fresh taps
    if (!moved && !busy && millis() - at < 200) return false;
    facing = cam.f, right = cam.r, at = millis();
    return true;
}

// ---- join animation

bool cardShowing() { return anim != Anim::None && state.screen == Screen::Networks && !*forgetAsk; }

void startAnim(Anim next, const char* name) {
    if (anim == next && next == Anim::Joining && !strcmp(name, animName)) return;
    bool wasShowing = cardShowing();
    anim = next;
    animAt = millis();
    animStep = 0;
    cardDrawn = false;
    strlcpy(animName, name, sizeof animName);
    if (next == Anim::None && wasShowing) dirty = true;
}

// Follows what the radio reports.
void watchNetwork() {
    static uint32_t seen = 0;
    static net::Event last = net::Event::None;
    if (net::revision() == seen) return;
    seen = net::revision();
    static net::Snapshot now;
    net::read(now);
    if (now.event != last || (now.event == net::Event::Joining && strcmp(now.subject, animName))) {
        last = now.event;
        switch (now.event) {
            case net::Event::Joining: startAnim(Anim::Joining, now.subject); break;
            case net::Event::Joined: startAnim(Anim::Success, now.subject); break;
            case net::Event::WrongPassword:
            case net::Event::NotInRange: startAnim(Anim::Failure, now.subject); break;
            case net::Event::Full: break;
            case net::Event::None: startAnim(Anim::None, ""); break;
        }
    }
    if (state.screen == Screen::Networks || state.screen == Screen::Scan) dirty = true;
}

// The part of a line from a to b that is `done` (0..1) drawn.
void stroke(int x0, int y0, int x1, int y1, float done, uint16_t color) {
    if (done <= 0) return;
    done = min(done, 1.0f);
    M5.Display.drawWideLine(x0, y0, x0 + (x1 - x0) * done, y0 + (y1 - y0) * done, 7.0f, color);
}

void sweep(int x, int y, int lit, int scale, uint16_t on, uint16_t off) {
    auto& d = M5.Display;
    d.fillCircle(x, y - 2 * scale, 5 * scale, lit >= 1 ? on : off);
    d.fillArc(x, y, 24 * scale, 19 * scale, 230, 310, lit >= 2 ? on : off);
    d.fillArc(x, y, 40 * scale, 35 * scale, 230, 310, lit >= 3 ? on : off);
}

// Draws over what is there without clearing first, so nothing flickers.
void animate() {
    if (anim == Anim::None) return;
    uint32_t age = millis() - animAt;
    bool finished = anim != Anim::Joining && age > kResultMs;
    bool bar = !keyboardUp();
    auto& d = M5.Display;
    int lit = 1 + (age / 260) % 3;
    uint16_t result = anim == Anim::Success ? p.good : p.bad;

    d.startWrite();
    // Status bar symbol, on every screen that has one.
    uint32_t step = anim == Anim::Joining ? age / 260 + 1 : 1;
    if (finished) {
        anim = Anim::None;
        if (bar) {
            d.fillRect(132, 14, 66, 60, p.panel);
            wifiSymbol(164, 62, net::strength());
        }
        if (state.screen == Screen::Networks) dirty = true;
        d.endWrite();
        return;
    }
    if (bar && step != animStep) {
        d.fillRect(132, 14, 66, 60, p.panel);
        if (anim == Anim::Joining) sweep(164, 62, lit, 1, p.accent, p.edge);
        else sweep(164, 62, 3, 1, result, p.edge);
    }

    if (cardShowing()) {
        int cx = kCardX + kCardW / 2, cy = kCardY + 140;
        if (!cardDrawn) {
            panel(kCardX, kCardY, kCardW, kCardH, 32);
            const char* title = anim == Anim::Joining ? "Joining" : anim == Anim::Success ? "Connected" : "Not joined";
            words(title, cx, kCardY + 272, anim == Anim::Joining ? p.ink : result, &fonts::DejaVu40, textdatum_t::middle_center);
            words(shownName(animName, 0), cx, kCardY + 314, p.dim, &fonts::DejaVu24, textdatum_t::middle_center);
            cardDrawn = true;
            animStep = 0;
        }
        if (anim == Anim::Joining) {
            if (step != animStep) sweep(cx, cy + 58, lit, 3, p.accent, p.face);
        } else {  // ring 0-450 ms, then the tick or cross by 900 ms
            float ring = min(age / 450.0f, 1.0f);
            d.fillArc(cx, cy, 92, 80, 270, 270 + 360 * ring, result);
            float draw = (age > 450 ? age - 450 : 0) / 450.0f;
            if (anim == Anim::Success) {
                stroke(cx - 42, cy + 4, cx - 12, cy + 34, draw * 2, result);
                stroke(cx - 12, cy + 34, cx + 44, cy - 28, draw * 2 - 1, result);
            } else {
                stroke(cx - 32, cy - 32, cx + 32, cy + 32, draw * 2, result);
                stroke(cx + 32, cy - 32, cx - 32, cy + 32, draw * 2 - 1, result);
            }
        }
    }
    animStep = step;
    d.endWrite();
}

void updatesPage() {
    pageFrame("Database updates");
    sats::Status st = sats::status();
    int y = kBarH + 112, known = 0;
    for (int i = 0; i < sats::kCount; i++) known += sats::known(i);
    panel(16, y, kW - 32, 190, 28);
    words("Satellite orbits", 44, y + 22, p.ink, &fonts::DejaVu40);
    char s[96];
    if (st.updatedAt > 0) {
        int minutes = (int)((unixNow() - st.updatedAt) / 60);
        snprintf(s, sizeof s, "%d of %d satellites. Updated %d %s ago from %s.", known, sats::kCount,
                 minutes < 120 ? minutes : minutes / 60, minutes < 120 ? "min" : "hours", st.source);
    } else {
        snprintf(s, sizeof s, "%d of %d satellites. Never updated.", known, sats::kCount);
    }
    words(s, 44, y + 86, p.ink);
    const char* note = st.state == sats::State::Fetching  ? "Updating..."
                       : st.state == sats::State::Done    ? "Updated."
                       : st.state == sats::State::TooSoon ? "Already current. The sources allow one update every 2 hours."
                       : st.state == sats::State::NoWifi  ? "No Wi-Fi. Connect, then try again."
                       : st.state == sats::State::Failed  ? "Could not get new orbits. The old ones are kept."
                                                          : "Updates by itself once a day when Wi-Fi is on.";
    uint16_t color = st.state == sats::State::Done     ? p.good
                     : st.state == sats::State::Failed ? p.bad
                     : st.state == sats::State::NoWifi ? p.warn
                                                       : p.dim;
    words(note, 44, y + 132, color);
    button(kW - 300, y + 50, 260, 92, [] { sats::requestUpdate(); }, true);
    words("Update now", kW - 170, y + 96, p.onAccent, &fonts::DejaVu24, textdatum_t::middle_center);

    panel(16, y + 206, kW - 32, 190, 28);
    words("Stars and deep-sky objects", 44, y + 228, p.ink, &fonts::DejaVu40);
    snprintf(s, sizeof s, "%d stars, %d deep-sky objects in use.", catalog.starCount, catalog.deepCount);
    words(s, 44, y + 292, p.ink);
    starfiles::Status files = starfiles::status();
    using F = starfiles::State;
    char busy[32];
    snprintf(busy, sizeof busy, "Downloading... %d%%", files.percent);
    const char* told = files.state == F::Working     ? (files.percent ? busy : "Checking...")
                       : files.state == F::Current   ? "Already up to date."
                       : files.state == F::Installed ? "Downloaded. Restart to use them, then align again."
                       : files.state == F::NoWifi    ? "No Wi-Fi. Connect, then try again."
                       : files.state == F::NoCard    ? "Could not write to the SD card. Check the card."
                       : files.state == F::Failed    ? "Could not download. The old files are kept."
                       : files.state == F::Damaged   ? "The download did not pass its check. The old files are kept."
                                                     : "These change rarely. Checked only when you ask.";
    uint16_t tone = files.state == F::Current || files.state == F::Installed ? p.good
                    : files.state == F::NoWifi                               ? p.warn
                    : files.state >= F::NoCard                               ? p.bad
                                                                             : p.dim;
    words(told, 44, y + 338, tone);
    bool installed = files.state == F::Installed;
    button(kW - 300, y + 256, 260, 92, [installed] {
        if (installed) ESP.restart();
        else if (starfiles::status().state != F::Working) starfiles::requestUpdate();
    }, true);
    words(installed ? "Restart" : "Check now", kW - 170, y + 302, p.onAccent, &fonts::DejaVu24, textdatum_t::middle_center);
}

// Align: tablet flat, top edge at a known object, then confirm.
bool isSunSelection(const Selection& s) { return s.kind == Kind::Body && s.index == sky::kSun; }

// What to offer, easiest to find first: the Sun by day; after dark the Moon, then the
// brighter planets, then stars. Anything near the zenith is hard to face, and a faint
// thing near the horizon is hard to find; the Sun and Moon are easy to find low down.
constexpr int kAlignChoices = 8;

int alignChoices(Selection (&out)[kAlignChoices]) {
    sky::Matrix m = horizonNow();
    auto altitude = [&](const Vec& v) {
        float az, alt;
        sky::azAlt(m * v, az, alt);
        return alt;
    };
    auto handy = [&](const Vec& v) { float alt = altitude(v); return alt > 10 && alt < 60; };
    auto bigAndUp = [&](int i) { float alt = altitude(body(i).direction()); return alt > 3 && alt < 75; };
    float sun = altitude(body(sky::kSun).direction());
    bool day = sun > 3;
    int n = 0;
    if (bigAndUp(sky::kSun)) out[n++] = {Kind::Body, sky::kSun};
    // A new Moon cannot be seen.
    if (bigAndUp(sky::kMoon) && body(sky::kMoon).lit > 0.05f) out[n++] = {Kind::Body, sky::kMoon};
    if (day && n) return n;  // planets and stars are not there to be seen
    int planets[] = {sky::kVenus, sky::kJupiter, sky::kMars, sky::kSaturn};
    std::sort(planets, planets + 4, [](int i, int j) { return body(i).mag < body(j).mag; });
    for (int i : planets)
        if (handy(body(i).direction())) out[n++] = {Kind::Body, i};
    for (int i = 0; i < catalog.starCount && n < kAlignChoices; i++)  // brightest first
        if (handy(catalog.stars[i].v)) out[n++] = {Kind::Star, i};
    return n;
}

// The choice after the one showing, or the first.
void nextAlignChoice() {
    Selection choices[kAlignChoices];
    int n = alignChoices(choices), at = -1;
    for (int i = 0; i < n; i++)
        if (choices[i].kind == state.alignOn.kind && choices[i].index == state.alignOn.index) at = i;
    state.alignOn = n ? choices[(at + 1) % n] : Selection{};
    dirty = true;
}

void setHeading() {
    Vec v;
    float ra, dec, mag, az, alt, topAz, topAlt;
    if (!objectData(state.alignOn, v, ra, dec, mag)) return;
    sky::azAlt(horizonNow() * v, az, alt);
    sky::Attitude att = attitude();
    Vec back = att.toWorld({0, 0, 1}), top = att.toWorld(state.screenUp);
    sky::azAlt(sky::unit(back + top * -back.z), topAz, topAlt);
    state.yaw = sky::wrap360(az - topAz);
    state.aligned = true;
    state.alignedAt = millis();
    state.follow = true;
    state.alignOn = {};
    go(Screen::Sky);
}

void alignPage() {
    pageFrame("Align the map");
    if (state.alignOn.kind == Kind::None) nextAlignChoice();
    Vec v;
    float ra, dec, mag, az = 0, alt = 0;
    int y = kBarH + 112;
    panel(16, y, kW - 32, 300, 28);
    if (!objectData(state.alignOn, v, ra, dec, mag)) {
        words("Nothing handy to align on. Tap an object on the map instead.", 48, y + 40, p.warn);
        return;
    }
    sky::azAlt(horizonNow() * v, az, alt);
    static const char* sides[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    char name[32], s[96];
    objectName(state.alignOn, name, sizeof name);
    bool sun = isSunSelection(state.alignOn);
    if (sun) snprintf(s, sizeof s, "1. Stand facing the Sun.");
    else
        snprintf(s, sizeof s, "1. Stand facing %s%s, %s in the %s.",
                 state.alignOn.kind == Kind::Body && state.alignOn.index == sky::kMoon ? "the " : "", name, alt < 25 ? "low" : alt < 60 ? "half way up" : "high",
                 sides[(int)lroundf(az / 45) % 8]);
    words(s, 48, y + 34, p.ink, &fonts::DejaVu40);
    words("2. Hold the tablet flat, or upright.", 48, y + 94, p.ink, &fonts::DejaVu40);
    words("3. Point the top edge, or the back, at it.", 48, y + 154, p.ink, &fonts::DejaVu40);
    words("4. Hold still and press Set heading.", 48, y + 214, p.ink, &fonts::DejaVu40);
    words(sun ? "Do not stare at the Sun. Facing its direction is enough."
              : "Or tap any object on the map, then its compass button.",
          24, y + 322, sun ? p.warn : p.dim);
    button(kW - 376, kH - 108, 360, 92, setHeading, true);
    words("Set heading", kW - 196, kH - 62, p.onAccent, &fonts::DejaVu40, textdatum_t::middle_center);
    Selection choices[kAlignChoices];
    int count = alignChoices(choices);
    if (count > 1 || (count && (choices[0].kind != state.alignOn.kind || choices[0].index != state.alignOn.index))) {
        button(16, kH - 108, 360, 92, nextAlignChoice);
        words("Try another", 196, kH - 62, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
    }
}

bool keyboardUp() { return state.screen == Screen::Typing || state.screen == Screen::Password; }

void redraw() {
    loadPalette();
    cardDrawn = false;
    animStep = 0;
    targetCount = 0;
    shown = current();
    auto& d = M5.Display;
    if (state.screen == Screen::Sky) {
        d.fillRect(0, kBarH, kW, kH - kBarH - kDockH, TFT_BLACK);
        skyCleared = true;
    }
    if (!keyboardUp()) bar(shown);  // the keyboard takes the whole panel
    switch (state.screen) {
        case Screen::Sky:
            dock();
            sheet();
            break;
        case Screen::Settings: settingsPage(); break;
        case Screen::Status: statusPage(); break;
        case Screen::Zone: zonePage(); break;
        case Screen::Browse: browsePage(); break;
        case Screen::Typing:
        case Screen::Password: typingPage(); break;
        case Screen::Networks: networksPage(); break;
        case Screen::Scan: scanPage(); break;
        case Screen::Updates: updatesPage(); break;
        case Screen::Phone: phonePage(); break;
        case Screen::Align: alignPage(); break;
    }
}

}  // namespace

void applyZone() {
    setenv("TZ", kZones[settings.zone].rule, 1);
    tzset();
}

void saveSettings() {
    Preferences prefs;
    if (!prefs.begin("sky", false)) return;
    prefs.putBool("lines", settings.lines);
    prefs.putBool("grid", settings.grid);
    prefs.putBool("night", settings.night);
    prefs.putBool("deep", settings.deepSky);
    prefs.putUChar("bright", settings.brightness);
    prefs.putFloat("mag", settings.magLimit);
    prefs.putUChar("zone", settings.zone);
    prefs.end();
}

void uiBegin() {
    Preferences prefs;
    if (prefs.begin("sky", true)) {
        settings.lines = prefs.getBool("lines", settings.lines);
        settings.grid = prefs.getBool("grid", settings.grid);
        settings.night = prefs.getBool("night", settings.night);
        settings.deepSky = prefs.getBool("deep", settings.deepSky);
        settings.brightness = prefs.getUChar("bright", settings.brightness);
        settings.magLimit = prefs.getFloat("mag", settings.magLimit);
        settings.zone = prefs.getUChar("zone", settings.zone);
        if (prefs.isKey("lat")) state.lat = prefs.getFloat("lat"), state.lon = prefs.getFloat("lon");
        if (settings.zone >= kZoneCount) settings.zone = 0;
        prefs.end();
    }
    M5.Display.setBrightness(settings.brightness);
    applyZone();
}

void uiRefresh() { dirty = true; }

void uiFrame() {
    watchStillness();
    backlight();
    updateBodies();
    web::want(state.screen == Screen::Phone);
    static uint32_t webSeen = 0;
    if (web::revision() != webSeen) {
        webSeen = web::revision();
        if (state.screen == Screen::Phone) dirty = true;
    }
    sats::update();
    static uint32_t satsSeen = 0;
    static uint32_t starsSeen = 0;
    if (starfiles::revision() != starsSeen) {
        starsSeen = starfiles::revision();
        if (state.screen == Screen::Updates) dirty = true;
    }
    if (sats::revision() != satsSeen) {
        satsSeen = sats::revision();
        if (state.screen == Screen::Updates) dirty = true;
    }
    watchNetwork();
    Shown now = current();
    bool barChanged = memcmp(&now, &shown, sizeof now) != 0;
    if (dirty) {
        dirty = false;
        redraw();
    } else if (barChanged && !keyboardUp()) {
        shown = now;
        M5.Display.startWrite();
        bar(now, true);  // its touch areas are already recorded
        animStep = 0;    // and the animated symbol goes back on top
        M5.Display.endWrite();
    }
    if (!keyboardUp() && (time_t)unixNow() != clockShown) {
        M5.Display.startWrite();
        drawClock();
        if (state.screen == Screen::Sky && state.selected.kind != Kind::None) sheetValues();
        M5.Display.endWrite();
    }
    static uint32_t compassAt = 0;
    if (!keyboardUp() && millis() - compassAt > 50) {
        compassAt = millis();
        M5.Display.startWrite();
        drawCompass(false);
        M5.Display.endWrite();
    }
    animate();
    if (state.screen != Screen::Sky) return;
    Camera cam = camera();
    if (worthDrawing(cam) || skyCleared) {
        drawSky(cam, skyCleared);
        skyCleared = false;
    }
    if (state.guide.kind != Kind::None) guideWords();
}

void uiTouch(int x, int y, int dx, int dy, bool pressed, bool clicked) {
    static bool waking = false;
    static uint32_t touchedAt;
    if (dimmed) waking = true;
    else if (millis() - touchedAt > 100) waking = false;  // a waking drag ends without a click
    touchedAt = activeAt = millis(), dimmed = false;
    if (waking) {
        if (clicked) waking = false;
        return;
    }
    static bool dragged = false, down = false;
    static int startX, startY;
    if (pressed && !down) dragged = false, startX = x, startY = y;  // a drag does not end in a click
    down = pressed;
    bool onSky = state.screen == Screen::Sky && y > kBarH && y < kH - kDockH &&
                 (state.selected.kind == Kind::None || x < kSheetX);
    if (pressed && onSky && (dragged || abs(x - startX) + abs(y - startY) > 14) && (dx || dy)) {
        dragged = true;
        float perPixel = state.fov / kW;
        if (state.follow) {
            state.yaw = sky::wrap360(state.yaw - dx * perPixel);  // fine-tunes the heading
        } else {
            state.viewAz = sky::wrap360(state.viewAz - dx * perPixel);
            state.viewAlt = constrain(state.viewAlt + dy * perPixel, -20.0f, 85.0f);
        }
    }
    if (!clicked) return;
    if (cardShowing() && x >= kCardX && x < kCardX + kCardW && y >= kCardY && y < kCardY + kCardH) return;
    if (dragged) {
        dragged = false;
        return;
    }
    // The newest target wins, so a button drawn over another is the one pressed.
    for (int i = targetCount - 1; i >= 0; i--) {
        const Target& t = targets[i];
        if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) {
            auto act = t.act;
            act();
            return;
        }
    }
    Selection s;
    if (onSky && pickObject(x, y, s)) select(s);
    else if (onSky && state.selected.kind != Kind::None) select({});
}

}  // namespace app
