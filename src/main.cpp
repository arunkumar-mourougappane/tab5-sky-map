// Sky renderer: follows the tablet's tilt and turns, stars and lines from the SD catalog.
// Only what moved is erased and redrawn, straight into the panel: a full repaint costs 80 ms.
#include <Arduino.h>
#include <M5Unified.h>
#include <SD_MMC.h>
#include <TinyGPSPlus.h>
#include <freertos/semphr.h>
#include <skymath.h>
#include <time.h>

using namespace sky;

static constexpr int kTop = 56, kW = 1280, kH = 720;
static constexpr float kFovDeg = 80, kStarLimit = 6.0f;
static constexpr uint32_t kSweepMs = 10000;  // scripted motion after boot, for timing without hands

struct Star {
    Vec v;
    int16_t x, y;
    int8_t radius;  // 0 = not on screen
    uint16_t color;
    uint32_t name;
    bool labelled;
};
struct Segment {
    Vec a, b;
    int16_t x0, y0, x1, y1;
    bool shown;
};
struct Mark {
    int16_t x, y;
    bool shown;
};

static Star* g_stars;
static Segment* g_segments;
static char* g_names;
static int g_starCount, g_segmentCount;

static SemaphoreHandle_t g_i2c;  // IMU and touch share the bus
static portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
static Attitude g_attitude;
static volatile uint32_t g_imuSamples;

static void imuTask(void*) {
    Attitude att;
    Vec bias{0, 0, 0};
    bool first = true;
    uint32_t last = micros(), stillSince = millis();
    for (;;) {
        xSemaphoreTake(g_i2c, portMAX_DELAY);
        bool fresh = M5.Imu.update();
        auto d = M5.Imu.getImuData();
        xSemaphoreGive(g_i2c);
        if (!fresh) {
            vTaskDelay(1);
            continue;
        }
        Vec accel{d.accel.x, d.accel.y, d.accel.z};
        Vec gyro{d.gyro.x * kRad, d.gyro.y * kRad, d.gyro.z * kRad};
        uint32_t now = micros();
        float dt = (now - last) * 1e-6f;
        last = now;
        if (first) {
            att.reset(accel);
            bias = gyro;  // corrected below whenever the tablet rests
            if (length(bias) > 1.0f * kRad) bias = {0, 0, 0};
            first = false;
        }
        // At rest for a second: what the gyro reads is bias.
        if (length(gyro - bias) > 0.8f * kRad) stillSince = millis();
        else if (millis() - stillSince > 1000) bias = bias + (gyro - bias) * 0.005f;
        att.update(gyro - bias, accel, dt);
        portENTER_CRITICAL(&g_lock);
        g_attitude = att;
        portEXIT_CRITICAL(&g_lock);
        g_imuSamples++;
        vTaskDelay(pdMS_TO_TICKS(4));
    }
}

static uint8_t* readFile(const char* path, size_t* size) {
    File file = SD_MMC.open(path);
    if (!file) return nullptr;
    *size = file.size();
    uint8_t* data = (uint8_t*)heap_caps_malloc(*size + 1, MALLOC_CAP_SPIRAM);
    if (data && file.read(data, *size) == (int)*size) {
        data[*size] = 0;
        return data;
    }
    free(data);
    return nullptr;
}

template <typename T>
static T at(const uint8_t* p) {
    T value;
    memcpy(&value, p, sizeof value);
    return value;
}

// File layouts: see tools/build_catalog.py.
static bool loadCatalog() {
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    SD_MMC.setPowerChannel(4);
    if (!SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT)) return false;
    size_t starBytes, lineBytes, nameBytes;
    uint8_t* stars = readFile("/skymap/stars.bin", &starBytes);
    uint8_t* lines = readFile("/skymap/lines.bin", &lineBytes);
    g_names = (char*)readFile("/skymap/names.bin", &nameBytes);
    if (!stars || !lines || !g_names || starBytes < 16 || lineBytes < 16 || memcmp(stars, "SKY1", 4) ||
        memcmp(lines, "SKY1", 4))
        return false;

    uint32_t count = at<uint32_t>(stars + 8);
    if (16 + count * 16 > starBytes) return false;
    g_stars = (Star*)heap_caps_calloc(count, sizeof(Star), MALLOC_CAP_SPIRAM);
    if (!g_stars) return false;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* r = stars + 16 + 16 * i;
        float mag = at<int16_t>(r + 8) / 100.0f, bv = at<int16_t>(r + 10) / 100.0f;
        if (mag > kStarLimit) break;  // brightest first
        Star& s = g_stars[g_starCount++];
        s.v = equatorial(at<float>(r), at<float>(r + 4));
        s.name = mag < 1.6f ? at<uint32_t>(r + 12) : 0;
        if (s.name >= nameBytes) s.name = 0;
        float level = constrain((6.5f - mag) / 4.0f, 0.35f, 1.0f);
        uint8_t red = bv < 0 ? 175 : bv < 0.6f ? 240 : 255, green = bv < 0 ? 200 : bv < 0.6f ? 244 : bv < 1.2f ? 232 : 192;
        uint8_t blue = bv < 0.6f ? 255 : bv < 1.2f ? 185 : 140;
        s.color = M5.Display.color565(red * level, green * level, blue * level);
    }

    uint32_t polylines = at<uint32_t>(lines + 8);
    g_segments = (Segment*)heap_caps_calloc(lineBytes / 8, sizeof(Segment), MALLOC_CAP_SPIRAM);
    if (!g_segments) return false;
    size_t offset = 16;
    for (uint32_t i = 0; i < polylines && offset + 2 <= lineBytes; i++) {
        uint16_t points = at<uint16_t>(lines + offset);
        offset += 2;
        if (offset + points * 8u > lineBytes) return false;
        for (uint16_t p = 1; p < points; p++) {
            const uint8_t* a = lines + offset + 8 * (p - 1);
            g_segments[g_segmentCount++] = {equatorial(at<float>(a), at<float>(a + 4)),
                                            equatorial(at<float>(a + 8), at<float>(a + 12))};
        }
        offset += points * 8;
    }
    free(stars);
    free(lines);
    return true;
}

static float g_scale;
static bool g_grid = true;  // altitude and azimuth grid; tap the right half of the top bar

static inline bool project(Vec s, int16_t& x, int16_t& y) {
    if (s.z < 0.5f) return false;
    float k = g_scale / (1 + s.z);
    float px = kW / 2 + s.x * k, py = kH / 2 - s.y * k;
    if (px < -200 || px > kW + 200 || py < -200 || py > kH + 200) return false;
    x = lroundf(px);
    y = lroundf(py);
    return true;
}

static void drawSegment(Segment& s, bool visible, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
    auto& d = M5.Display;
    if (s.shown && (!visible || x0 != s.x0 || y0 != s.y0 || x1 != s.x1 || y1 != s.y1))
        d.drawLine(s.x0, s.y0, s.x1, s.y1, TFT_BLACK);
    if (visible) d.drawLine(x0, y0, x1, y1, color);
    s.shown = visible;
    s.x0 = x0, s.y0 = y0, s.x1 = x1, s.y1 = y1;
}

// cam: equatorial to camera. world: east-north-up to camera.
static int drawSky(const Matrix& cam, const Matrix& world) {
    auto& d = M5.Display;
    const uint16_t lineColor = d.color565(58, 80, 130), horizonColor = d.color565(70, 150, 100);
    d.startWrite();
    d.setClipRect(0, kTop, kW, kH - kTop);

    // Altitude rings at 30 and 60 degrees and azimuth spokes every 45, in 5 degree pieces.
    // Under everything else. The spokes stop at 80 so they do not knot together overhead.
    constexpr int kRings = 2 * 72, kGrid = kRings + 8 * 16;
    static Segment grid[kGrid];
    static bool built = false;
    if (!built) {
        auto at = [](float az, float alt) {
            return Vec{sinf(az * kRad) * cosf(alt * kRad), cosf(az * kRad) * cosf(alt * kRad), sinf(alt * kRad)};
        };
        for (int i = 0; i < 72; i++)
            for (int ring = 0; ring < 2; ring++)
                grid[ring * 72 + i] = {at(i * 5, 30 * (ring + 1)), at(i * 5 + 5, 30 * (ring + 1))};
        for (int spoke = 0; spoke < 8; spoke++)
            for (int i = 0; i < 16; i++) grid[kRings + spoke * 16 + i] = {at(spoke * 45, i * 5), at(spoke * 45, i * 5 + 5)};
        built = true;
    }
    const uint16_t gridColor = d.color565(44, 58, 66);
    for (Segment& s : grid) {
        int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool visible = g_grid && project(world * s.a, x0, y0) && project(world * s.b, x1, y1);
        drawSegment(s, visible, x0, y0, x1, y1, gridColor);
    }

    for (int i = 0; i < g_segmentCount; i++) {
        Segment& s = g_segments[i];
        int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool visible = project(cam * s.a, x0, y0) && project(cam * s.b, x1, y1);
        drawSegment(s, visible, x0, y0, x1, y1, lineColor);
    }
    static Segment horizonLine[72];
    for (int i = 0; i < 72; i++) {
        float a = i * 5 * kRad, b = (i + 1) * 5 * kRad;
        int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool visible = project(world * Vec{sinf(a), cosf(a), 0}, x0, y0) && project(world * Vec{sinf(b), cosf(b), 0}, x1, y1);
        drawSegment(horizonLine[i], visible, x0, y0, x1, y1, horizonColor);
    }

    static Mark compass[4];
    const char* letters[4] = {"N", "E", "S", "W"};
    const Vec directions[4] = {{0, 1, 0}, {1, 0, 0}, {0, -1, 0}, {-1, 0, 0}};
    d.setFont(&fonts::DejaVu24);
    for (int i = 0; i < 4; i++) {
        int16_t x = 0, y = 0;
        bool visible = project(world * directions[i], x, y);
        if (compass[i].shown && (!visible || x != compass[i].x || y != compass[i].y)) {
            d.setTextColor(TFT_BLACK);
            d.drawString(letters[i], compass[i].x - 8, compass[i].y + 8);
        }
        if (visible) {
            d.setTextColor(horizonColor);
            d.drawString(letters[i], x - 8, y + 8);
        }
        compass[i] = {x, y, visible};
    }

    static Mark heights[9];  // "30" and "60" on the four cardinal spokes, and the point overhead
    for (int i = 0; i < 9; i++) {
        float alt = i < 4 ? 30 : i < 8 ? 60 : 90, az = i * 90;
        Vec w{sinf(az * kRad) * cosf(alt * kRad), cosf(az * kRad) * cosf(alt * kRad), sinf(alt * kRad)};
        const char* text = i < 4 ? "30" : i < 8 ? "60" : "+";
        int16_t x = 0, y = 0;
        bool visible = g_grid && project(world * w, x, y);
        if (heights[i].shown && (!visible || x != heights[i].x || y != heights[i].y)) {
            d.setTextColor(TFT_BLACK);
            d.drawString(text, heights[i].x + 6, heights[i].y - 12);
        }
        if (visible) {
            d.setTextColor(d.color565(110, 140, 150));
            d.drawString(text, x + 6, y - 12);
        }
        heights[i] = {x, y, visible};
    }

    int drawn = 0;
    for (int i = 0; i < g_starCount; i++) {
        Star& s = g_stars[i];
        int16_t x = 0, y = 0;
        bool visible = project(cam * s.v, x, y) && x > -8 && x < kW + 8 && y > kTop - 8 && y < kH + 8;
        int8_t radius = visible ? (i < 25 ? 6 : i < 150 ? 4 : i < 900 ? 2 : 1) : 0;
        bool moved = x != s.x || y != s.y || !visible;
        if (s.radius && moved) d.fillCircle(s.x, s.y, s.radius, TFT_BLACK);
        if (s.labelled && moved) {
            d.setTextColor(TFT_BLACK);
            d.drawString(g_names + s.name, s.x + 10, s.y - 26);
            s.labelled = false;
        }
        if (visible) {
            d.fillCircle(x, y, radius, s.color);
            if (s.name) {
                d.setTextColor(d.color565(170, 185, 220));
                d.drawString(g_names + s.name, x + 10, y - 26);
                s.labelled = true;
            }
            drawn++;
        }
        s.x = x, s.y = y, s.radius = radius;
    }

    d.drawCircle(kW / 2, kH / 2, 40, d.color565(200, 210, 235));
    d.clearClipRect();
    d.endWrite();
    return drawn;
}

static TinyGPSPlus g_gps;
static float g_lat = 40, g_lon = -90;  // used until the GPS has a fix
static double g_unix;                  // UT seconds at g_unixAt
static uint32_t g_unixAt;

static void readGps() {
    while (Serial1.available()) g_gps.encode(Serial1.read());
    if (g_gps.location.isUpdated() && g_gps.location.isValid()) g_lat = g_gps.location.lat(), g_lon = g_gps.location.lng();
    if (g_gps.time.isUpdated() && g_gps.date.isValid() && g_gps.date.year() >= 2026) {
        struct tm t = {};
        t.tm_year = g_gps.date.year() - 1900, t.tm_mon = g_gps.date.month() - 1, t.tm_mday = g_gps.date.day();
        t.tm_hour = g_gps.time.hour(), t.tm_min = g_gps.time.minute(), t.tm_sec = g_gps.time.second();
        g_unix = mktime(&t);  // TZ is unset, so this is UT
        g_unixAt = millis();
    }
}

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);  // never wait for a reader: the log may be dropped, frames may not
    M5.Display.setRotation(3);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setFont(&fonts::DejaVu24);
    if (!loadCatalog()) {
        M5.Display.drawString("No catalog on the SD card (/skymap).", 40, 340);
        while (true) delay(1000);
    }
    Serial1.setRxBufferSize(2048);
    Serial1.begin(115200, SERIAL_8N1, 54, 53);
    g_unix = time(nullptr);  // from the clock chip, until GPS time arrives
    g_unixAt = millis();
    g_scale = 2 * (kW / 2) / (2 * tanf(kFovDeg * kRad / 4));
    g_i2c = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(imuTask, "imu", 4096, nullptr, 3, nullptr, 0);
    Serial.printf("[sky] stars=%d segments=%d psram_free=%u internal_free=%u\n", g_starCount, g_segmentCount,
                  ESP.getFreePsram(), heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void loop() {
    static uint32_t started = millis(), report = millis(), frames = 0, busy = 0, worst = 0, samples = 0;
    static float yaw = 135 * kRad;
    static Vec screenUp{1, 0, 0};  // which sensor axis points up the screen; learned from how it is held
    static bool learned = false;
    static int drawn = 0;
    uint32_t frameStart = micros();

    readGps();
    xSemaphoreTake(g_i2c, portMAX_DELAY);
    M5.update();
    xSemaphoreGive(g_i2c);
    auto touch = M5.Touch.getDetail();
    if (touch.isPressed()) yaw -= touch.deltaX() * kFovDeg / kW * kRad;  // drag turns the sky: manual align
    if (touch.wasClicked() && touch.y < kTop) {
        if (touch.x < kW / 2) learned = false;
        else g_grid = !g_grid;
    }

    portENTER_CRITICAL(&g_lock);
    Attitude att = g_attitude;
    portEXIT_CRITICAL(&g_lock);
    if (!learned && (fabsf(att.up.x) > 0.8f || fabsf(att.up.y) > 0.8f)) {
        screenUp = fabsf(att.up.x) > fabsf(att.up.y) ? Vec{att.up.x > 0 ? 1.f : -1.f, 0, 0}
                                                     : Vec{0, att.up.y > 0 ? 1.f : -1.f, 0};
        learned = true;
    }

    // Camera axes in world terms: right, up the screen, and out of the back of the tablet.
    Vec r, u, f;
    bool sweeping = millis() - started < kSweepMs;
    if (sweeping) {
        float t = (millis() - started) / 1000.0f, az = (90 + 30 * t) * kRad, alt = (35 + 12 * sinf(t * 2)) * kRad;
        f = {cosf(alt) * sinf(az), cosf(alt) * cosf(az), sinf(alt)};
        r = {cosf(az), -sinf(az), 0};
        u = cross(r, f);
    } else {
        const Vec outOfScreen{0, 0, -1};  // measured: lying face up, the accelerometer reads z = -1
        Vec right = cross(screenUp, outOfScreen);
        float c = cosf(yaw), s = sinf(yaw);
        auto turned = [&](Vec sensor) {
            Vec w = att.toWorld(sensor);
            return Vec{w.x * c + w.y * s, -w.x * s + w.y * c, w.z};
        };
        r = turned(right);
        u = turned(screenUp);
        f = turned(outOfScreen * -1);
    }
    double now = g_unix + (millis() - g_unixAt) / 1000.0;
    Matrix m = horizon(g_lat, siderealDeg(now, g_lon));
    auto back = [&](Vec w) { return m.a * w.x + m.b * w.y + m.c * w.z; };  // world row to equatorial
    drawn = drawSky({back(r), back(u), back(f)}, {r, u, f});

    uint32_t took = micros() - frameStart;
    busy += took;
    worst = max(worst, took);
    frames++;
    if (millis() - report >= 1000) {
        uint32_t n = g_imuSamples;
        char line[120];
        snprintf(line, sizeof line, "%s  %lu fps  %d stars  %s", sweeping ? "Timing sweep" : learned ? "Following" : "Hold it upright",
                 (unsigned long)frames, drawn, g_gps.location.isValid() ? "GPS" : "no GPS fix");
        M5.Display.fillRect(0, 0, kW, kTop, M5.Display.color565(18, 26, 43));
        M5.Display.setTextColor(TFT_WHITE);
        M5.Display.drawString(line, 24, 16);
        Serial.printf("[sky] %s fps=%lu frame_ms_avg=%.1f max=%.1f stars=%d imu_hz=%lu learned=%d up=%.0f,%.0f\n",
                      sweeping ? "sweep" : "live", (unsigned long)frames, busy / 1000.0f / frames, worst / 1000.0f, drawn,
                      (unsigned long)(n - samples), learned, screenUp.x, screenUp.y);
        samples = n;
        frames = busy = worst = 0;
        report = millis();
    }
    // Nothing to gain beyond the panel's refresh rate.
    uint32_t spent = micros() - frameStart;
    if (spent < 16000) delayMicroseconds(16000 - spent);
}
