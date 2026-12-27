#include "sats.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <WiFi.h>

#include "app.h"

namespace sats {
namespace {

struct Slot {
    int number;
    const char* name;
    sky::Orbit orbit;
    char one[72], two[72];
    sky::Look look;
    Pass pass;
    double passFrom;  // when `pass` was worked out, 0 = not yet
};
Slot slots[kCount] = {{25544, "ISS"},     {48274, "Tiangong"}, {25994, "Terra"},      {27424, "Aqua"},
                      {39766, "ALOS-2"},  {33591, "NOAA 19"},  {59588, "Solar Sail"}, {53807, "BlueWalker 3"}};

constexpr double kMinGap = 2 * 3600;  // the sources ask not to be polled more often
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Status current{State::Idle, 0, 0, ""};
volatile uint32_t changes;
volatile bool wanted, reload;
float passLat, passLon;

// The updater replaces orbits while the map is using them.
SemaphoreHandle_t orbits;
struct Guard {
    Guard() { xSemaphoreTake(orbits, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(orbits); }
};

void publish(State state) {
    portENTER_CRITICAL(&lock);
    current.state = state;
    portEXIT_CRITICAL(&lock);
    changes++;
}

// Takes a pair of element lines if they are sound and belong to a satellite on the list.
int accept(const char* one, const char* two) {
    sky::Orbit orbit;
    if (!sky::parseOrbit(one, two, orbit)) return -1;
    Guard guard;
    for (int i = 0; i < kCount; i++)
        if (slots[i].number == orbit.number) {
            if (slots[i].orbit.valid && orbit.epoch < slots[i].orbit.epoch) return -1;  // older than ours
            slots[i].orbit = orbit;
            strlcpy(slots[i].one, one, sizeof slots[i].one);
            strlcpy(slots[i].two, two, sizeof slots[i].two);
            slots[i].passFrom = 0;
            return i;
        }
    return -1;
}

// Element lines in order, among any other lines.
int readElements(Stream& in) {
    String previous;
    int taken = 0;
    while (in.available()) {
        String line = in.readStringUntil('\n');
        line.trim();
        if (line.startsWith("2 ") && previous.startsWith("1 ")) taken += accept(previous.c_str(), line.c_str()) >= 0;
        previous = line;
    }
    return taken;
}

void load() {
    // The old copy is what is left if power went during a replacement.
    File file = SD_MMC.open("/skymap/sats.txt");
    if (!file) file = SD_MMC.open("/skymap/sats.old");
    if (file) readElements(file);
}

bool save() {
    File file = SD_MMC.open("/skymap/sats.new", FILE_WRITE);
    if (!file) return false;
    size_t expected = 0, written = 0;
    for (const Slot& s : slots) {
        if (!s.orbit.valid) continue;
        written += file.printf("%s\n%s\n", s.one, s.two);
        expected += strlen(s.one) + strlen(s.two) + 2;
    }
    file.close();
    if (!expected || written != expected) return false;
    SD_MMC.remove("/skymap/sats.old");
    SD_MMC.rename("/skymap/sats.txt", "/skymap/sats.old");
    return SD_MMC.rename("/skymap/sats.new", "/skymap/sats.txt");
}

// The reply as text, empty if anything went wrong. Certificates are checked.
String get(const char* url) {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(8000);
    if (!http.begin(client, url)) return "";
    int code = http.GET();
    String body = code == 200 ? http.getString() : String();
    http.end();
    Serial.printf("[sats] GET %d bytes=%u\n", code, body.length());
    return body;
}

String between(const String& text, const char* before) {
    int at = text.indexOf(before);
    if (at < 0) return "";
    at += strlen(before);
    int end = text.indexOf('"', at);
    return end < 0 ? String() : text.substring(at, end);
}

struct Text : Stream {
    const String& s;
    size_t at = 0;
    explicit Text(const String& text) : s(text) { setTimeout(0); }
    int available() override { return s.length() - at; }
    int read() override { return at < s.length() ? s[at++] : -1; }
    int peek() override { return at < s.length() ? s[at] : -1; }
    size_t write(uint8_t) override { return 0; }
};

// CelesTrak first; where it cannot be reached, SatNOGS, then AMSAT for what is missing.
void fetch() {
    publish(State::Fetching);
    bool got[kCount] = {};
    int count = 0;
    const char* source = "CelesTrak";
    bool celestrak = true;
    char url[120];
    for (int i = 0; i < kCount && celestrak; i++) {
        snprintf(url, sizeof url, "https://celestrak.org/NORAD/elements/gp.php?CATNR=%d&FORMAT=tle", slots[i].number);
        String body = get(url);
        if (!body.length()) {
            celestrak = false;
            break;
        }
        Text text(body);
        if (readElements(text)) got[i] = true, count++;
    }
    for (int i = 0; i < kCount; i++) {
        if (got[i]) continue;
        snprintf(url, sizeof url, "https://db.satnogs.org/api/tle/?format=json&norad_cat_id=%d", slots[i].number);
        String body = get(url);
        String one = between(body, "\"tle1\":\""), two = between(body, "\"tle2\":\"");
        if (accept(one.c_str(), two.c_str()) == i) got[i] = true, count++, source = "SatNOGS";
    }
    if (!got[0]) {  // the station matters most
        String body = get("https://www.amsat.org/tle/current/nasabare.txt");
        Text text(body);
        int taken = readElements(text);
        if (taken) count += taken, source = "AMSAT";
    }
    bool ok = count && save();
    portENTER_CRITICAL(&lock);
    if (ok) {
        current.fetched = count;
        current.updatedAt = app::unixNow();
        strlcpy(current.source, source, sizeof current.source);
    }
    portEXIT_CRITICAL(&lock);
    if (ok) {
        Preferences prefs;
        if (prefs.begin("sats", false)) {
            prefs.putDouble("at", current.updatedAt);
            prefs.putString("source", source);
            prefs.end();
        }
    }
    Serial.printf("[sats] updated=%d ok=%d internal_free=%u\n", count, ok, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    publish(ok ? State::Done : State::Failed);
}

void task(void*) {
    uint32_t triedAt = 0;  // the last update it started by itself
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        bool connected = WiFi.status() == WL_CONNECTED;
        // When online and what we have is a day old; after a failure, again in 6 hours.
        bool due = connected && millis() > 15000 && app::unixNow() - current.updatedAt > 86400 &&
                   (!triedAt || millis() - triedAt > 6 * 3600 * 1000UL);
        if (!wanted && !due) continue;
        bool asked = wanted;
        wanted = false;
        if (due) triedAt = millis();
        if (!connected) publish(State::NoWifi);
        else if (app::unixNow() - current.updatedAt < kMinGap) {
            if (asked) publish(State::TooSoon);
        } else fetch();
    }
}

sky::Look lookAt(int i, double when, bool& ok) {
    double r[3];
    ok = sky::propagate(slots[i].orbit, (when - slots[i].orbit.epoch) / 60, r);
    if (!ok) return {};
    sky::Body all[sky::kBodies];
    sky::bodies(when, all);
    sky::Vec s = sky::precession(when) * all[sky::kSun].direction();
    double sun[3] = {s.x, s.y, s.z};
    return sky::look(r, app::state.lat, sky::siderealDeg(when, app::state.lon), sun);
}

// Height only, for the pass search: no Sun needed.
float heightAt(int i, double when) {
    double r[3], sun[3] = {1, 0, 0};
    if (!sky::propagate(slots[i].orbit, (when - slots[i].orbit.epoch) / 60, r)) return -90;
    return sky::look(r, app::state.lat, sky::siderealDeg(when, app::state.lon), sun).altitude;
}

float sunHeight(double when) {
    sky::Body all[sky::kBodies];
    sky::bodies(when, all);
    sky::Vec v = sky::horizon(app::state.lat, sky::siderealDeg(when, app::state.lon)) *
                 (sky::precession(when) * all[sky::kSun].direction());
    return asinf(v.z) / sky::kRad;
}

}  // namespace

void begin() {
    orbits = xSemaphoreCreateMutex();
    Preferences prefs;
    if (prefs.begin("sats", true)) {
        current.updatedAt = prefs.getDouble("at", 0);
        strlcpy(current.source, prefs.getString("source", "").c_str(), sizeof current.source);
        prefs.end();
    }
    load();
    xTaskCreatePinnedToCore(task, "sats", 12288, nullptr, 1, nullptr, 0);
}

void update() {
    static uint32_t at = 0;
    if (millis() - at < 250) return;
    at = millis();
    Guard guard;
    double now = app::unixNow();
    for (int i = 0; i < kCount; i++) {
        if (!slots[i].orbit.valid) continue;
        double r[3];
        if (!sky::propagate(slots[i].orbit, (now - slots[i].orbit.epoch) / 60, r)) {
            slots[i].look.altitude = -90;
            continue;
        }
        // The Sun barely moves: work it out once a minute.
        static double sun[3], sunAt = -1e9;
        if (fabs(now - sunAt) > 60) {
            sky::Body all[sky::kBodies];
            sky::bodies(now, all);
            sky::Vec s = sky::precession(now) * all[sky::kSun].direction();
            sun[0] = s.x, sun[1] = s.y, sun[2] = s.z, sunAt = now;
        }
        slots[i].look = sky::look(r, app::state.lat, sky::siderealDeg(now, app::state.lon), sun);
    }
}

bool known(int i) { return slots[i].orbit.valid; }
const char* name(int i) { return slots[i].name; }
const sky::Look& look(int i) { return slots[i].look; }
float ageDays(int i) { return (app::unixNow() - slots[i].orbit.epoch) / 86400; }

sky::Vec direction(int i) {
    float a = slots[i].look.azimuth * sky::kRad, h = slots[i].look.altitude * sky::kRad;
    sky::Vec local{sinf(a) * cosf(h), cosf(a) * cosf(h), sinf(h)};
    sky::Matrix m = app::horizonNow();  // turn it back into J2000: the transpose
    return m.a * local.x + m.b * local.y + m.c * local.z;
}

const Pass& nextPass(int i) {
    Guard guard;
    Slot& s = slots[i];
    double now = app::unixNow();
    bool moved = fabsf(app::state.lat - passLat) > 0.5f || fabsf(app::state.lon - passLon) > 0.5f;
    if (moved)
        for (Slot& other : slots) other.passFrom = 0;
    bool over = s.pass.found ? now > s.pass.set : now - s.passFrom > 3600;
    if (s.passFrom && !over) return s.pass;
    passLat = app::state.lat, passLon = app::state.lon;
    s.passFrom = now;
    s.pass = {};
    uint32_t began = millis();
    double t = now;
    while (t < now + 86400 && heightAt(i, t) <= 10) t += 60;
    if (t < now + 86400) {
        s.pass.found = true;
        s.pass.now = t == now;
        while (t - 5 > now && heightAt(i, t - 5) > 10) t -= 5;
        s.pass.rise = t;
        bool ok;
        s.pass.from = lookAt(i, t, ok).azimuth;
        float h;
        for (; (h = heightAt(i, t)) > 10 && t < s.pass.rise + 3600; t += 10) {
            s.pass.highest = max(s.pass.highest, h);
            if (!s.pass.visible && sunHeight(t) < -6) s.pass.visible = lookAt(i, t, ok).sunlit;
        }
        s.pass.set = t;
    }
    Serial.printf("[sats] pass search ms=%lu found=%d\n", millis() - began, s.pass.found);
    return s.pass;
}

void requestUpdate() { wanted = true; }

Status status() {
    portENTER_CRITICAL(&lock);
    Status copy = current;
    portEXIT_CRITICAL(&lock);
    return copy;
}

uint32_t revision() { return changes; }

}  // namespace sats
