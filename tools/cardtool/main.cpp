// SD card tool, driven over USB serial by tools/cardtool.py. Not the application.
//   LIST                      -> "F <size> <path>" per file, then "END"
//   GET <offset> <len> <path> -> "DATA <size>", raw bytes, "CRC <hex>"
//   PUT <size> <path>         -> "GO", one "ACK" per 4096 bytes, "CRC <hex>"
//   FETCH <url> <path>        -> HTTPS download (certificate checked), "OK <size> <hex> <ms>"
// Errors are "ERR <reason>". Files are written to <path>.new and renamed when complete.
#include <Arduino.h>
#include <HTTPClient.h>
#include <M5Unified.h>
#include <NetworkClientSecure.h>
#include <SD_MMC.h>
#include <WiFi.h>
#include <esp_rom_crc.h>

#include "wifi_seed.h"

static constexpr size_t kChunk = 4096;
static uint8_t* g_buffer = nullptr;  // PSRAM

static bool sendAll(const uint8_t* data, size_t length) {
    uint32_t last = millis();
    while (length) {
        size_t n = Serial.write(data, length);
        data += n, length -= n;
        if (n) last = millis();
        else if (millis() - last > 5000) return false;
    }
    return true;
}

static void list(const String& path) {
    File dir = SD_MMC.open(path);
    for (File entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
        if (entry.isDirectory()) list(entry.path());
        else Serial.printf("F %u %s\n", (unsigned)entry.size(), entry.path());
    }
}

static void get(size_t offset, size_t length, const String& path) {
    File file = SD_MMC.open(path);
    if (!file || file.isDirectory() || offset > file.size() || !file.seek(offset)) return (void)Serial.println("ERR open");
    size_t left = min(length, (size_t)file.size() - offset);
    uint32_t crc = 0;
    Serial.printf("DATA %u\n", (unsigned)left);
    while (left) {
        int n = file.read(g_buffer, min(kChunk, left));
        if (n <= 0 || !sendAll(g_buffer, n)) return (void)Serial.println("ERR read");
        crc = esp_rom_crc32_le(crc, g_buffer, n);
        left -= n;
    }
    Serial.printf("CRC %08x\n", (unsigned)crc);
}

static void makeParents(const String& path) {
    for (int slash = path.indexOf('/', 1); slash > 0; slash = path.indexOf('/', slash + 1))
        SD_MMC.mkdir(path.substring(0, slash));
}

// Replaces path with path.new, keeping the previous version as path.old.
static bool promote(const String& path) {
    if (SD_MMC.exists(path)) {
        SD_MMC.remove(path + ".old");
        if (!SD_MMC.rename(path, path + ".old")) return false;
    }
    return SD_MMC.rename(path + ".new", path);
}

static void put(size_t size, const String& path) {
    makeParents(path);
    File file = SD_MMC.open(path + ".new", FILE_WRITE);
    if (!file) return (void)Serial.println("ERR open");
    uint32_t crc = 0;
    Serial.println("GO");
    for (size_t done = 0; done < size;) {
        size_t want = min(kChunk, size - done);
        if (Serial.readBytes(g_buffer, want) != want) return (void)Serial.println("ERR serial timeout");
        if (file.write(g_buffer, want) != want) return (void)Serial.println("ERR write");
        crc = esp_rom_crc32_le(crc, g_buffer, want);
        done += want;
        Serial.println("ACK");
    }
    file.close();
    if (!promote(path)) return (void)Serial.println("ERR rename");
    Serial.printf("CRC %08x\n", (unsigned)crc);
}

static bool connectWifi() {
    if (WiFi.status() == WL_CONNECTED) return true;
    WiFi.mode(WIFI_STA);
    for (int s = 0; s < kWifiSeedCount; s++) {
        WiFi.begin(kWifiSeeds[s].ssid, kWifiSeeds[s].password);
        for (uint32_t t0 = millis(); WiFi.status() != WL_CONNECTED && millis() - t0 < 15000;) delay(100);
        if (WiFi.status() == WL_CONNECTED) {
            configTime(0, 0, "pool.ntp.org");  // certificate dates need the clock
            struct tm tm;
            return getLocalTime(&tm, 10000);
        }
    }
    return false;
}

static void fetch(const String& url, const String& path) {
    if (!connectWifi()) return (void)Serial.println("ERR no network");
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    HTTPClient http;
    http.setConnectTimeout(20000);
    http.setTimeout(20000);
    http.setUserAgent("sky-map-catalog");
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    uint32_t t0 = millis();
    if (!http.begin(client, url)) return (void)Serial.println("ERR url");
    int code = http.GET();
    if (code != 200) return (void)Serial.printf("ERR http %d\n", code);
    makeParents(path);
    File file = SD_MMC.open(path + ".new", FILE_WRITE);
    if (!file) return (void)Serial.println("ERR open");
    // writeToStream decodes chunked replies; the checksum is taken from the card afterwards.
    int written = http.writeToStream(&file);
    file.close();
    http.end();
    if (written < 0) return (void)Serial.printf("ERR download %d\n", written);
    File check = SD_MMC.open(path + ".new");
    uint32_t crc = 0;
    size_t size = 0;
    for (int n; (n = check.read(g_buffer, kChunk)) > 0; size += n) crc = esp_rom_crc32_le(crc, g_buffer, n);
    check.close();
    if (size != (size_t)written || !promote(path)) return (void)Serial.println("ERR save");
    Serial.printf("OK %u %08x %lu\n", (unsigned)size, (unsigned)crc, millis() - t0);
}

void setup() {
    M5.begin(M5.config());
    Serial.setRxBufferSize(16384);
    Serial.begin(115200);
    Serial.setTimeout(10000);
    M5.Display.setRotation(3);
    M5.Display.setTextSize(3);
    g_buffer = (uint8_t*)heap_caps_aligned_alloc(64, kChunk, MALLOC_CAP_SPIRAM);
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    SD_MMC.setPowerChannel(4);
    bool card = SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT);
    M5.Display.println(card ? "Card tool ready." : "Card tool: no SD card.");
}

void loop() {
    if (!Serial.available()) return (void)delay(5);
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line == "PING") Serial.println(SD_MMC.cardType() != CARD_NONE ? "PONG" : "ERR no card");
    else if (line == "LIST") {
        list("/");
        Serial.println("END");
    } else if (line.startsWith("GET ")) {
        int first = line.indexOf(' ', 4), second = line.indexOf(' ', first + 1);
        get(line.substring(4, first).toInt(), line.substring(first + 1, second).toInt(), line.substring(second + 1));
    }
    else if (line.startsWith("PUT ")) {
        int space = line.indexOf(' ', 4);
        put(line.substring(4, space).toInt(), line.substring(space + 1));
    } else if (line.startsWith("FETCH ")) {
        int space = line.indexOf(' ', 6);
        fetch(line.substring(6, space), line.substring(space + 1));
    }
}
