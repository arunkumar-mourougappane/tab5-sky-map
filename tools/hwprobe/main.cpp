// Hardware probe. Prints no SSIDs and no coordinates.
#include <Arduino.h>
#include <HTTPClient.h>
#include <M5Unified.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <WiFi.h>
#include <driver/ppa.h>
#include <esp_cache.h>
#include <esp_rom_crc.h>
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include <math.h>
#include <time.h>

#include "wifi_seed.h"

#define P(...) Serial.printf(__VA_ARGS__)

static void heap(const char* tag) {
    P("[heap] %s internal=%u largest=%u psram=%u\n", tag, heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
      heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), ESP.getFreePsram());
}

static void board() {
    P("[board] chip=%s rev=%u display=%dx%d board_id=%d imu_type=%d\n", ESP.getChipModel(), ESP.getChipRevision(),
      M5.Display.width(), M5.Display.height(), (int)M5.getBoard(), (int)M5.Imu.getType());
}

static void power() {
    P("[power] level=%d%% mv=%d charging=%d ma=%d\n", (int)M5.Power.getBatteryLevel(),
      (int)M5.Power.getBatteryVoltage(), (int)M5.Power.isCharging(), (int)M5.Power.getBatteryCurrent());
}

static void imu() {
    auto window = [](uint32_t ms, const float* bias, float* gyroMean, float* gyroInt, float* acc) {
        float sum[3] = {0}, a[3] = {0};
        uint32_t n = 0, last = micros(), start = millis();
        while (millis() - start < ms) {
            if (!M5.Imu.update()) continue;
            auto d = M5.Imu.getImuData();
            uint32_t now = micros();
            float dt = (now - last) * 1e-6f;
            last = now;
            float g[3] = {d.gyro.x, d.gyro.y, d.gyro.z};
            for (int i = 0; i < 3; i++) {
                sum[i] += g[i];
                if (gyroInt) gyroInt[i] += (g[i] - bias[i]) * dt;
            }
            a[0] += d.accel.x, a[1] += d.accel.y, a[2] += d.accel.z;
            n++;
        }
        for (int i = 0; i < 3; i++) gyroMean[i] = sum[i] / n, acc[i] = a[i] / n;
        return n;
    };
    float zero[3] = {0}, bias[3], mean[3], acc[3], drift[3] = {0};
    uint32_t n = window(5000, zero, bias, nullptr, acc);
    P("[imu] samples/s=%u bias_dps=%.3f,%.3f,%.3f accel_g=%.3f,%.3f,%.3f\n", n / 5, bias[0], bias[1], bias[2],
      acc[0], acc[1], acc[2]);
    window(60000, bias, mean, drift, acc);
    P("[imu] drift_after_bias_removal_60s_deg=%.3f,%.3f,%.3f\n", drift[0], drift[1], drift[2]);
}

static void gps() {
    Serial1.setRxBufferSize(4096);
    Serial1.begin(115200, SERIAL_8N1, 54, 53);
    uint32_t start = millis(), bytes = 0, gga = 0, rmc = 0, gsv = 0, gsa = 0, other = 0;
    int quality = -1, used = -1;
    String line;
    while (millis() - start < 10000) {
        if (!Serial1.available()) continue;
        char c = Serial1.read();
        bytes++;
        if (c != '\n') {
            if (line.length() < 100) line += c;
            continue;
        }
        String type = line.substring(3, 6);
        if (type == "GGA") {
            gga++;
            int comma = 0;
            for (unsigned i = 0; i < line.length(); i++) {
                if (line[i] != ',') continue;
                comma++;
                if (comma == 6) quality = line.substring(i + 1).toInt();
                if (comma == 7) used = line.substring(i + 1).toInt();
            }
        } else if (type == "RMC") rmc++;
        else if (type == "GSV") gsv++;
        else if (type == "GSA") gsa++;
        else other++;
        line = "";
    }
    P("[gps] bytes=%u gga=%u rmc=%u gsv=%u gsa=%u other=%u fix_quality=%d sats_used=%d\n", bytes, gga, rmc, gsv,
      gsa, other, quality, used);
}

static void sdcard() {
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    SD_MMC.setPowerChannel(4);
    if (!SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT)) {
        P("[sd] mount failed (no card?)\n");
        return;
    }
    P("[sd] type=%d size_mb=%llu used_mb=%llu\n", SD_MMC.cardType(), SD_MMC.cardSize() >> 20,
      SD_MMC.usedBytes() >> 20);
}

// Checksums of catalog/ as built on the host (tools/build_catalog.py).
static void catalog() {
    struct File_ {
        const char* name;
        size_t size;
        uint32_t crc;
    };
    static const File_ kFiles[] = {
        {"dso.bin", 42904, 0x40E22502u},      {"lines.bin", 7460, 0x971F231Cu}, {"manifest.json", 697, 0x19EB9358u},
        {"names.bin", 44588, 0x038A0EACu},    {"stars.bin", 142736, 0x6B30B619u}};
    uint8_t* buf = (uint8_t*)ps_malloc(16384);
    for (const auto& want : kFiles) {
        String path = String("/skymap/") + want.name;
        File f = SD_MMC.open(path);
        uint32_t crc = 0, size = 0;
        while (f && f.available()) {
            int n = f.read(buf, 16384);
            if (n <= 0) break;
            crc = esp_rom_crc32_le(crc, buf, n);
            size += n;
        }
        P("[catalog] %s present=%d bytes=%lu match=%d\n", want.name, (bool)f, (unsigned long)size,
          size == want.size && crc == want.crc);
    }
    free(buf);
}

static void rtc() {
    if (!M5.Rtc.isEnabled()) {
        P("[rtc] not found\n");
        return;
    }
    auto a = M5.Rtc.getDateTime();
    delay(2100);
    auto b = M5.Rtc.getDateTime();
    int step = (b.time.seconds - a.time.seconds + 60) % 60;
    P("[rtc] year=%d advanced_s=%d voltage_low=%d\n", b.date.year, step, (int)M5.Rtc.getVoltLow());
}

static void nvs() {
    Preferences prefs;
    bool ok = prefs.begin("probe", false) && prefs.putUInt("k", 0x5A5A1234u) == 4 && prefs.getUInt("k", 0) == 0x5A5A1234u;
    prefs.clear();
    prefs.end();
    P("[nvs] write_read=%d\n", ok);
}

static float level(int16_t* buf, size_t n) {
    double mean = 0, power = 0;
    for (size_t i = 0; i < n; i++) mean += buf[i];
    mean /= n;
    for (size_t i = 0; i < n; i++) power += (buf[i] - mean) * (buf[i] - mean);
    return sqrt(power / n);
}

// Strength of one frequency in the recording (Goertzel).
static float at_hz(int16_t* buf, size_t n, float hz, float rate) {
    float k = 2 * cosf(2 * PI * hz / rate), a = 0, b = 0;
    for (size_t i = 0; i < n; i++) {
        float v = buf[i] + k * a - b;
        b = a, a = v;
    }
    return sqrtf(a * a + b * b - k * a * b) / n;
}

// The mic records silence, then tries to record while the speaker plays a tone.
static void audio() {
    constexpr size_t N = 16000;
    constexpr uint32_t RATE = 16000;
    int16_t* buf = (int16_t*)ps_malloc(N * sizeof(int16_t));
    auto record = [&]() {
        memset(buf, 0, N * sizeof(int16_t));
        bool ok = M5.Mic.record(buf, N, RATE);
        while (M5.Mic.isRecording()) delay(10);
        return ok;
    };
    M5.Speaker.end();
    bool began = M5.Mic.begin();
    record();
    bool ok = record();
    float quiet = level(buf, N), quietTone = at_hz(buf, N, 1000, RATE);
    P("[mic] begin=%d record=%d ambient_rms=%.1f\n", began, ok, quiet);
    bool speaker = M5.Speaker.begin();
    M5.Speaker.setVolume(160);
    bool tone = M5.Speaker.tone(1000, 2500);
    delay(300);
    bool during = M5.Mic.isEnabled() && record();
    P("[speaker] begin=%d tone=%d  loopback: recorded=%d rms=%.1f tone_bin=%.1f quiet_tone_bin=%.1f\n", speaker, tone,
      during, level(buf, N), at_hz(buf, N, 1000, RATE), quietTone);
    delay(1500);
    M5.Speaker.end();
    M5.Mic.end();
    free(buf);
}

// Needs a finger: five targets, 40 s. Not touching is reported as not tested.
static void touch() {
    auto& d = M5.Display;
    const int tx[5] = {100, 1180, 640, 100, 1180}, ty[5] = {100, 100, 360, 620, 620};
    bool hit[5] = {false};
    d.fillScreen(TFT_BLACK);
    d.setTextSize(3);
    d.drawString("Tap the five circles (40 s)", 380, 220);
    for (int i = 0; i < 5; i++) d.fillCircle(tx[i], ty[i], 50, TFT_BLUE);
    uint32_t start = millis(), taps = 0;
    int hits = 0;
    while (millis() - start < 40000 && hits < 5) {
        M5.update();
        auto t = M5.Touch.getDetail();
        if (t.wasPressed()) {
            taps++;
            for (int i = 0; i < 5; i++) {
                if (hit[i] || abs(t.x - tx[i]) > 70 || abs(t.y - ty[i]) > 70) continue;
                hit[i] = true;
                hits++;
                d.fillCircle(tx[i], ty[i], 50, TFT_GREEN);
            }
        }
        delay(10);
    }
    P("[touch] taps=%lu targets_hit=%d/5 controller=%d\n", (unsigned long)taps, hits, (int)M5.Touch.isEnabled());
    d.fillScreen(TFT_BLACK);
}

// Red, green, blue, white bars and a 1 px frame, to be checked by eye.
static void colourBars() {
    auto& d = M5.Display;
    const uint16_t c[4] = {TFT_RED, TFT_GREEN, TFT_BLUE, TFT_WHITE};
    for (int i = 0; i < 4; i++) d.fillRect(i * d.width() / 4, 0, d.width() / 4, d.height(), c[i]);
    d.drawRect(0, 0, d.width(), d.height(), TFT_YELLOW);
    for (int b : {20, 128, 255}) {
        d.setBrightness(b);
        delay(1200);
    }
    d.setBrightness(128);
    P("[display] bars_drawn=1 brightness_stepped=1 (check by eye)\n");
    d.fillScreen(TFT_BLACK);
}

// The places the on-tablet update downloads from, with certificate checking.
static void sources() {
    if (WiFi.status() != WL_CONNECTED) {
        P("[source] skipped, no Wi-Fi\n");
        return;
    }
    const char* urls[][2] = {
        {"hyg", "https://codeberg.org/astronexus/hyg/media/branch/main/data/hyg/CURRENT/hyg_v44.csv.gz"},
        {"openngc", "https://raw.githubusercontent.com/mattiaverga/OpenNGC/master/database_files/NGC.csv"},
        {"openngc-addendum", "https://raw.githubusercontent.com/mattiaverga/OpenNGC/master/database_files/addendum.csv"},
        {"lines", "https://raw.githubusercontent.com/ofrohn/d3-celestial/master/data/constellations.lines.json"},
        {"celestrak", "https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=csv"}};
    for (auto& u : urls) {
        NetworkClientSecure client;
        client.useBuiltinCACertBundle();
        HTTPClient http;
        http.setConnectTimeout(15000);
        http.setTimeout(20000);
        http.setUserAgent("sky-map-probe");
        uint32_t t0 = millis();
        int code = -1, size = 0;
        if (http.begin(client, u[1])) {
            code = http.sendRequest("HEAD");
            size = http.getSize();
            http.end();
        }
        P("[source] %s http=%d bytes=%d ms=%lu\n", u[0], code, size, millis() - t0);
    }
}

// Frame budget: rotate and project a catalog of unit vectors, then draw the visible ones.
static void bench() {
    constexpr int N = 9000;
    float* v = (float*)ps_malloc(N * 3 * sizeof(float));
    for (int i = 0; i < N; i++) {
        float z = 1 - 2 * (i + 0.5f) / N, r = sqrtf(1 - z * z), t = i * 2.399963f;
        v[3 * i] = r * cosf(t), v[3 * i + 1] = r * sinf(t), v[3 * i + 2] = z;
    }
    float m[9] = {0.36f, 0.48f, -0.8f, -0.8f, 0.6f, 0.0f, 0.48f, 0.64f, 0.6f};
    M5Canvas canvas(&M5.Display);
    canvas.setPsram(true);
    canvas.setColorDepth(16);
    if (!canvas.createSprite(M5.Display.width(), M5.Display.height())) {
        P("[bench] no sprite\n");
        return;
    }
    uint32_t t0 = micros();
    canvas.fillScreen(TFT_BLACK);
    uint32_t t1 = micros();
    int drawn = 0;
    for (int i = 0; i < N; i++) {
        const float* s = v + 3 * i;
        float x = m[0] * s[0] + m[1] * s[1] + m[2] * s[2];
        float y = m[3] * s[0] + m[4] * s[1] + m[5] * s[2];
        float z = m[6] * s[0] + m[7] * s[1] + m[8] * s[2];
        if (z < 0.5f) continue;
        float k = 1200.0f / (1 + z);
        int px = 640 + (int)(x * k), py = 360 + (int)(y * k);
        if (px < 0 || py < 0 || px >= 1280 || py >= 720) continue;
        canvas.fillCircle(px, py, 1 + (i % 17 == 0) * 3, TFT_WHITE);
        drawn++;
    }
    uint32_t t2 = micros();
    canvas.pushSprite(0, 0);
    M5.Display.waitDisplay();
    uint32_t t3 = micros();
    P("[bench] stars=%d drawn=%d clear_ms=%.1f project_draw_ms=%.1f push_ms=%.1f\n", N, drawn, (t1 - t0) / 1000.0f,
      (t2 - t1) / 1000.0f, (t3 - t2) / 1000.0f);
    canvas.deleteSprite();
    free(v);
}

// Full-frame ways of getting a landscape picture onto the portrait panel.
static void flushBench() {
    constexpr int PW = 720, PH = 1280;
    constexpr size_t BYTES = PW * PH * 2;
    auto* panel = static_cast<lgfx::Panel_DSI*>(M5.Display.getPanel());
    void* fb = panel->config_detail().buffer;
    uint16_t* src = (uint16_t*)heap_caps_aligned_alloc(128, BYTES, MALLOC_CAP_SPIRAM);
    ppa_client_handle_t ppa = nullptr;
    ppa_client_config_t cc = {};
    cc.oper_type = PPA_OPERATION_SRM;
    if (!fb || !src || ppa_register_client(&cc, &ppa) != ESP_OK) {
        P("[flush] setup failed\n");
        return;
    }
    memset(src, 0x18, BYTES);
    ppa_srm_oper_config_t c = {};
    c.in.buffer = src;
    c.in.pic_w = c.in.block_w = PH;  // landscape source
    c.in.pic_h = c.in.block_h = PW;
    c.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    c.out.buffer = fb;
    c.out.buffer_size = BYTES;
    c.out.pic_w = PW;
    c.out.pic_h = PH;
    c.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    c.rotation_angle = PPA_SRM_ROTATION_ANGLE_270;
    c.scale_x = c.scale_y = 1.0f;
    c.mode = PPA_TRANS_MODE_BLOCKING;
    uint32_t t0 = micros();
    esp_err_t err = ppa_do_scale_rotate_mirror(ppa, &c);
    uint32_t t1 = micros();
    P("[flush] ppa_rotate_full_frame err=%d ms=%.1f\n", (int)err, (t1 - t0) / 1000.0f);
    // Portrait-native: clear and draw straight into the frame buffer's orientation, then copy.
    t0 = micros();
    memset(src, 0, BYTES);
    t1 = micros();
    memcpy(fb, src, BYTES);
    esp_cache_msync(fb, BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_TYPE_DATA);
    uint32_t t2 = micros();
    P("[flush] portrait memset_ms=%.1f memcpy_and_writeback_ms=%.1f\n", (t1 - t0) / 1000.0f, (t2 - t1) / 1000.0f);
    ppa_unregister_client(ppa);
    free(src);
}

static void wifi() {
    // The Tab5 variant already knows the SDIO pins of the ESP32-C6.
    WiFi.mode(WIFI_STA);
    uint32_t t0 = millis();
    int n = WiFi.scanNetworks();
    P("[wifi] scan_result=%d ms=%lu\n", n, millis() - t0);
    for (int i = 0; i < n && i < 5; i++) P("[wifi]   #%d rssi=%d ch=%d auth=%d\n", i, (int)WiFi.RSSI(i), (int)WiFi.channel(i), (int)WiFi.encryptionType(i));
    heap("after_scan");
    P("[wifi] seeds=%d\n", kWifiSeedCount);
    for (int s = 0; s < kWifiSeedCount && WiFi.status() != WL_CONNECTED; s++) {
        t0 = millis();
        WiFi.begin(kWifiSeeds[s].ssid, kWifiSeeds[s].password);
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(100);
        P("[wifi] seed #%d connected=%d ms=%lu\n", s, WiFi.status() == WL_CONNECTED, millis() - t0);
    }
    if (WiFi.status() != WL_CONNECTED) return;
    configTime(0, 0, "pool.ntp.org");
    struct tm tm;
    P("[ntp] synced=%d\n", getLocalTime(&tm, 10000));
    heap("before_tls");
    sources();
    heap("after_tls");
}

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);
    delay(3000);
    M5.Display.setRotation(3);
    M5.Display.setTextSize(3);
    M5.Display.println("Sky map hardware probe.\nLeave the tablet still for 90 s.");
    P("[probe] start\n");
    heap("boot");
    board();
    power();
    gps();
    sdcard();
    catalog();
    rtc();
    nvs();
    audio();
    colourBars();
    bench();
    flushBench();
    wifi();
    imu();
    power();
    touch();
    P("[probe] done\n");
    M5.Display.println("Done.");
}

void loop() { delay(1000); }
