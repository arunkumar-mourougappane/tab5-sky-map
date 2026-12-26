// Status bar, dock, details sheet and pages. Symbols where they are clear, words otherwise.
// Each redraw lays out the screen again and records what can be tapped.
#include <Preferences.h>
#include <SD_MMC.h>

#include <functional>

#include "app.h"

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
enum class List { Bright, Messier, Results };
List list = List::Bright;
int listPage;
char query[24];
bool dirty = true;       // chrome and sky must be repainted
bool skyCleared = true;  // the map forgets what it had drawn

struct Palette {
    uint16_t back, panel, face, edge, ink, dim, accent, onAccent, good, warn, bad;
};
Palette p;

uint16_t c(uint8_t r, uint8_t g, uint8_t b) { return M5.Display.color565(r, g, b); }

void loadPalette() {
    if (settings.night)
        p = {c(6, 0, 0),    c(26, 0, 0),   c(42, 2, 0),   c(110, 20, 14), c(255, 80, 66), c(225, 68, 56),
             c(84, 8, 4),   c(255, 80, 66), c(255, 80, 66), c(255, 80, 66), c(255, 80, 66)};
    else
        p = {c(5, 7, 13),     c(24, 33, 58),   c(42, 57, 92),   c(90, 112, 160),  c(238, 242, 251), c(174, 187, 214),
             c(124, 188, 255), c(4, 16, 31),    c(98, 217, 154), c(255, 198, 92),  c(255, 138, 138)};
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

void degreesText(float value, const char* suffix, int x, int y, uint16_t color, const lgfx::IFont* font) {
    char s[24];
    snprintf(s, sizeof s, "%.0f", value);
    words(s, x, y, color, font);
    int w = M5.Display.textWidth(s, font);
    M5.Display.drawCircle(x + w + 7, y + 6, 5, color);
    words(suffix, x + w + 16, y, color, font);
}

void go(Screen screen) {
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
    int satellites, battery, minute, wifi;
    bool fix, card, aligned, charging;
} shown;

Shown current() {
    Shown s{};
    s.satellites = state.satellites;
    s.fix = state.fix;
    s.card = state.card;
    s.aligned = state.aligned;
    s.minute = (int)(unixNow() / 60);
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

void bar(const Shown& s, bool barOnly = false) {
    auto& d = M5.Display;
    int keep = targetCount;
    d.fillRect(0, 0, kW, kBarH, TFT_BLACK);
    panel(8, 4, 300, 80, 26);
    panel(kW - 408, 4, 400, 80, 26);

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
    uint16_t wifi = p.dim;  // Wi-Fi is not managed yet: shown as off
    d.fillArc(164, 62, 40, 35, 230, 310, wifi);
    d.fillArc(164, 62, 24, 19, 230, 310, wifi);
    d.fillCircle(164, 60, 5, wifi);
    thick(140, 22, 188, 64, wifi);
    uint16_t card = s.card ? p.ink : p.bad;
    d.drawRect(238, 24, 30, 40, card), d.drawRect(239, 25, 28, 38, card);
    d.fillTriangle(256, 24, 268, 24, 268, 36, p.panel);
    thick(256, 24, 268, 36, card);
    if (!s.card) thick(243, 34, 263, 54, card), thick(263, 34, 243, 54, card);
    target(8, 4, 300, 80, [] { go(Screen::Status); });

    int x = kW - 408;
    uint16_t align = s.aligned ? p.good : p.warn;
    icon(Icon::Align, x + 48, 44, align, p.panel);
    words(s.aligned ? "" : "!", x + 82, 24, align, &fonts::DejaVu40);
    target(x, 4, 110, 80, [] { go(Screen::Align); });
    char t[12], zone[8];
    time_t at = (time_t)s.minute * 60;
    struct tm local;
    localtime_r(&at, &local);
    strftime(t, sizeof t, "%H:%M", &local);
    strftime(zone, sizeof zone, "%Z", &local);
    words(t, x + 158, 20, p.ink, &fonts::DejaVu24, textdatum_t::top_center);
    words(zone, x + 158, 50, p.dim, &fonts::DejaVu18, textdatum_t::top_center);
    int bx = x + 228;
    uint16_t batt = s.battery < 20 ? p.bad : p.ink;
    d.drawRoundRect(bx, 32, 48, 26, 5, batt), d.fillRect(bx + 49, 39, 5, 12, batt);
    d.fillRect(bx + 4, 36, 40 * constrain(s.battery, 0, 100) / 100, 18, batt);
    snprintf(t, sizeof t, "%d%%", s.battery);
    words(t, bx + 62, 33, batt);
    if (s.charging) thick(bx + 150, 30, bx + 142, 46, p.warn), thick(bx + 142, 46, bx + 152, 44, p.warn), thick(bx + 152, 44, bx + 144, 60, p.warn);
    target(x + 110, 4, 290, 80, [] { go(Screen::Status); });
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
    sky::azAlt(sky::horizon(state.lat, lstNow()) * v, az, alt);
    sky::azAlt(camera().f, viewAz, viewAlt);
    float turn = sky::turnNeeded(viewAz, az), tilt = alt - viewAlt;
    char name[32], line[96];
    objectName(state.guide, name, sizeof name);
    if (fabsf(turn) < 3 && fabsf(tilt) < 3) snprintf(line, sizeof line, "%s: on target", name);
    else
        snprintf(line, sizeof line, "%s: %s %.0f, %s %.0f%s", name, turn >= 0 ? "right" : "left", fabsf(turn),
                 tilt >= 0 ? "up" : "down", fabsf(tilt), alt < 0 ? " (below horizon)" : "");
    static char last[96];
    static uint32_t drawnAt = 0;
    if (!strcmp(line, last) && millis() - drawnAt < 2000) return;
    strcpy(last, line);
    drawnAt = millis();
    M5.Display.fillRect(212, kH - kDockH + 14, kW - 424, 84, p.panel);
    words(line, kW / 2, kH - kDockH / 2, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
}

// ---- details sheet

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
    const char* kind = state.selected.kind == Kind::Star
                           ? "Star"
                           : types[min<int>(catalog.deep[state.selected.index].type, 19)];
    words(kind, x + 20, y + 14, settings.night ? p.ink : p.accent);
    words(name, x + 20, y + 46, p.ink, &fonts::DejaVu40);
    iconButton(x + w - 100, y + 10, 90, 88, Icon::Close, [] { state.selected = {}, dirty = true; });

    float az, alt;
    sky::azAlt(sky::horizon(state.lat, lstNow()) * v, az, alt);
    degreesText(fabsf(alt), alt < 0 ? "below" : "up", x + 20, y + 112, alt < 0 ? p.warn : p.ink, &fonts::DejaVu56);
    words("azimuth", x + 310, y + 112, p.dim);
    degreesText(az, "", x + 310, y + 142, p.ink, &fonts::DejaVu24);

    if (mag > 90) snprintf(s, sizeof s, "Magnitude -");
    else snprintf(s, sizeof s, "Magnitude %.1f", mag);
    words(s, x + 20, y + 190, p.ink);
    bool up;
    float seconds;
    auto track = sky::riseSet(ra, dec, state.lat, lstNow(), up, seconds);
    if (track == sky::Track::AlwaysUp) snprintf(s, sizeof s, "Never sets here");
    else if (track == sky::Track::NeverUp) snprintf(s, sizeof s, "Never rises here");
    else {
        time_t when = (time_t)(unixNow() + seconds);
        struct tm local;
        localtime_r(&when, &local);
        snprintf(s, sizeof s, "%s %02d:%02d, in %d h %02d min", up ? "Sets" : "Rises", local.tm_hour, local.tm_min,
                 (int)(seconds / 3600), (int)(seconds / 60) % 60);
    }
    words(s, x + 20, y + 226, p.ink);
    int minutes = (int)lroundf(ra / 15 * 60) % 1440;
    snprintf(s, sizeof s, "RA %dh %02dm   Dec %+.1f", minutes / 60, minutes % 60, dec);
    words(s, x + 20, y + 262, p.dim);

    int bw = (w - 36) / 2;
    iconButton(x + 12, y + h - 100, bw, 88, Icon::Guide,
               [] { state.guide = state.selected, state.selected = {}, state.follow = true, dirty = true; }, true);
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
        M5.Display.setBrightness(settings.brightness);
        changed();
    });
    toggleRow(648, y + 200, "Relearn which way is up", state.learnedUp ? "Learned" : "Waiting", [] {
        state.learnedUp = false, go(Screen::Sky);
    });
    toggleRow(16, y + 300, "Time zone", kZones[settings.zone].name, [] { go(Screen::Zone); });
    toggleRow(648, y + 300, "Messier and deep-sky rings", settings.deepSky ? "On" : "Off",
              [changed] { settings.deepSky = !settings.deepSky, changed(); });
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
        snprintf(s, sizeof s, "%lu min ago", (unsigned long)((millis() - state.alignedAt) / 60000));
        row("Aligned.", s, p.good);
    } else {
        row("Not aligned.", "Left and right may be wrong.", p.warn);
    }
    row("Wi-Fi.", "Not available in this build yet.", p.dim);
}

// ---- search

int keysEnd;  // targets before this index belong to the keyboard

void choose(const Selection& what) {
    Vec v;
    float ra, dec, mag;
    if (!objectData(what, v, ra, dec, mag)) return;
    if (!state.follow) sky::azAlt(sky::horizon(state.lat, lstNow()) * v, state.viewAz, state.viewAlt);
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

void browsePage() {
    pageFrame("Find an object");
    iconKeyboard(kW - 112, kBarH + 10);
    static const char* titles[] = {"Bright now", "Messier", "Results"};
    for (int i = 0; i < (*query ? 3 : 2); i++) {
        int x = 16 + i * 236;
        button(x, kBarH + 110, 224, 88, [i] { list = (List)i, listPage = 0, dirty = true; }, list == (List)i);
        words(titles[i], x + 112, kBarH + 154, list == (List)i ? p.onAccent : p.ink, &fonts::DejaVu24,
              textdatum_t::middle_center);
    }
    static Selection items[128];
    int count = list == List::Bright ? brightUp(items, 60)
                : list == List::Messier ? messierList(items, 128)
                                        : searchCatalog(query, items, 60);
    constexpr int kRows = 4;
    int pages = max(1, (count + kRows - 1) / kRows);
    listPage = constrain(listPage, 0, pages - 1);
    sky::Matrix m = sky::horizon(state.lat, lstNow());
    int y = kBarH + 208;
    if (!count) words(list == List::Results ? "No match. Try Vega or M31." : "Nothing to list.", 40, y + 30, p.ink);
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
    words(pageText, kW - 80, kBarH + 408, p.dim, &fonts::DejaVu24, textdatum_t::middle_center);
    auto arrowButton = [](int y, int way) {
        button(kW - 152, y, 136, 140, [way] { listPage += way, dirty = true; });
        int cx = kW - 84, cy = y + 70;
        M5.Display.fillTriangle(cx - 26, cy + 14 * way * -1, cx + 26, cy - 14 * way, cx, cy + 18 * way, p.ink);
    };
    arrowButton(kBarH + 208, -1);
    arrowButton(kBarH + 448, 1);
}

// The text field and the best matches; redrawn on every key without touching the keys.
void typed() {
    auto& d = M5.Display;
    targetCount = keysEnd;
    d.startWrite();
    d.fillRect(124, 10, 1020, 88, p.panel);
    d.drawRect(124, 10, 1020, 88, settings.night ? p.ink : p.accent);
    char shownText[32];
    snprintf(shownText, sizeof shownText, "%s_", query);
    words(*query ? shownText : "Name or number_", 152, 54, *query ? p.ink : p.dim, &fonts::DejaVu40, textdatum_t::middle_left);
    d.fillRect(0, 108, kW, 108, p.back);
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
    d.endWrite();
}

void press(char key) {
    size_t n = strlen(query);
    if (key == '\b') {
        if (n) query[n - 1] = 0;
    } else if (n + 1 < sizeof query) {
        query[n] = key, query[n + 1] = 0;
    }
    typed();
}

void typingPage() {
    M5.Display.fillScreen(p.back);
    iconButton(16, 10, 96, 88, Icon::Back, [] { go(Screen::Browse); });
    iconButton(1156, 10, 108, 88, Icon::Close, [] { query[0] = 0, typed(); });
    static const char* rows[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
    for (int r = 0; r < 4; r++) {
        int n = strlen(rows[r]), x = (kW - (n * 126 - 8)) / 2, y = 228 + r * 96;
        for (int i = 0; i < n; i++, x += 126) {
            char key = rows[r][i];
            button(x, y, 118, 88, [key] { press(key); });
            char label[2] = {key, 0};
            words(label, x + 59, y + 44, p.ink, &fonts::DejaVu40, textdatum_t::middle_center);
        }
    }
    button(230, 612, 440, 88, [] { press(' '); });
    thick(390, 652, 390, 670, p.ink), thick(390, 670, 510, 670, p.ink), thick(510, 670, 510, 652, p.ink);
    button(682, 612, 200, 88, [] { press('\b'); });  // backspace: a tag pointing left, with a cross
    thick(750, 656, 772, 634, p.ink), thick(772, 634, 822, 634, p.ink), thick(822, 634, 822, 678, p.ink);
    thick(822, 678, 772, 678, p.ink), thick(772, 678, 750, 656, p.ink);
    thick(785, 646, 805, 666, p.ink), thick(805, 646, 785, 666, p.ink);
    button(894, 612, 244, 88, [] { list = *query ? List::Results : List::Bright, listPage = 0, go(Screen::Browse); }, true);
    thick(988, 656, 1006, 674, p.onAccent), thick(1006, 674, 1044, 636, p.onAccent);
    keysEnd = targetCount;
    typed();
}

// Align: tablet flat, top edge at a known object, then confirm.
Selection brightestUp() {
    sky::Matrix m = sky::horizon(state.lat, lstNow());
    for (int i = 0; i < catalog.starCount; i++) {
        float az, alt;
        sky::azAlt(m * catalog.stars[i].v, az, alt);
        if (alt > 10 && alt < 60) return {Kind::Star, i};  // brightest first
    }
    return {};
}

void setHeading() {
    Vec v;
    float ra, dec, mag, az, alt, topAz, topAlt;
    if (!objectData(state.alignOn, v, ra, dec, mag)) return;
    sky::azAlt(sky::horizon(state.lat, lstNow()) * v, az, alt);
    sky::azAlt(attitude().toWorld(state.screenUp), topAz, topAlt);
    state.yaw = sky::wrap360(az - topAz);
    state.aligned = true;
    state.alignedAt = millis();
    state.follow = true;
    state.alignOn = {};
    go(Screen::Sky);
}

void alignPage() {
    pageFrame("Align the map");
    if (state.alignOn.kind == Kind::None) state.alignOn = brightestUp();
    Vec v;
    float ra, dec, mag, az = 0, alt = 0;
    int y = kBarH + 112;
    panel(16, y, kW - 32, 300, 28);
    if (!objectData(state.alignOn, v, ra, dec, mag)) {
        words("No star to align on. The star files are needed.", 48, y + 40, p.warn);
        return;
    }
    sky::azAlt(sky::horizon(state.lat, lstNow()) * v, az, alt);
    static const char* sides[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    char name[32], s[96];
    objectName(state.alignOn, name, sizeof name);
    snprintf(s, sizeof s, "1. Find %s, %s in the %s.", name, alt < 25 ? "low" : alt < 60 ? "half way up" : "high",
             sides[(int)lroundf(az / 45) % 8]);
    words(s, 48, y + 34, p.ink, &fonts::DejaVu40);
    words("2. Hold the tablet flat, screen up.", 48, y + 94, p.ink, &fonts::DejaVu40);
    words("3. Point the top edge at it.", 48, y + 154, p.ink, &fonts::DejaVu40);
    words("4. Hold still and press Set heading.", 48, y + 214, p.ink, &fonts::DejaVu40);
    words("Or tap any star on the map, then its compass button. Never align on the Sun.", 24, y + 322, p.dim);
    button(kW - 376, kH - 108, 360, 92, setHeading, true);
    words("Set heading", kW - 196, kH - 62, p.onAccent, &fonts::DejaVu40, textdatum_t::middle_center);
}

void redraw() {
    loadPalette();
    targetCount = 0;
    shown = current();
    auto& d = M5.Display;
    if (state.screen == Screen::Sky) {
        d.fillRect(0, kBarH, kW, kH - kBarH - kDockH, TFT_BLACK);
        skyCleared = true;
    }
    if (state.screen != Screen::Typing) bar(shown);  // the keyboard takes the whole panel
    switch (state.screen) {
        case Screen::Sky:
            dock();
            sheet();
            break;
        case Screen::Settings: settingsPage(); break;
        case Screen::Status: statusPage(); break;
        case Screen::Zone: zonePage(); break;
        case Screen::Browse: browsePage(); break;
        case Screen::Typing: typingPage(); break;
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
        if (settings.zone >= kZoneCount) settings.zone = 0;
        prefs.end();
    }
    M5.Display.setBrightness(settings.brightness);
    applyZone();
}

void uiFrame() {
    Shown now = current();
    bool barChanged = memcmp(&now, &shown, sizeof now) != 0;
    static uint32_t sheetAt = 0;
    if (dirty) {
        dirty = false;
        redraw();
        sheetAt = millis();
    } else if (barChanged && state.screen != Screen::Typing) {
        shown = now;
        M5.Display.startWrite();
        bar(now, true);  // its touch areas are already recorded
        M5.Display.endWrite();
    }
    if (state.screen != Screen::Sky) return;
    if (state.selected.kind != Kind::None && millis() - sheetAt > 5000) {  // live altitude
        sheetAt = millis();
        int keep = targetCount;
        M5.Display.startWrite();
        sheet();
        M5.Display.endWrite();
        targetCount = keep;
    }
    drawSky(camera(), skyCleared);
    skyCleared = false;
    if (state.guide.kind != Kind::None) guideWords();
}

void uiTouch(int x, int y, int dx, int dy, bool pressed, bool clicked) {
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
