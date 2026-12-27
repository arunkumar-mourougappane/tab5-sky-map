// Files are downloaded beside the old ones and checked. Only when all of them are good is
// a marker written and they are swapped in; if power fails during the swap, the next
// start finishes it. The map keeps what it has loaded until the tablet restarts.
#include "starfiles.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <SD_MMC.h>
#include <WiFi.h>
#include <manifest.h>
#include <mbedtls/sha256.h>

namespace starfiles {
namespace {

// The tag names the file format, so an older build is never handed files it cannot read.
constexpr const char* kRelease = "https://github.com/arunkumar-mourougappane/tab5-sky-map/releases/download/catalog-v1/";
constexpr const char* kMarker = "/skymap/update.ready";

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Status current{State::Idle, 0};
volatile uint32_t changes;
volatile bool wanted, spoil;

void publish(State state, int percent = 0) {
    portENTER_CRITICAL(&lock);
    current = {state, percent};
    portEXIT_CRITICAL(&lock);
    changes++;
}

String path(int i, const char* suffix = "") { return String("/skymap/") + kNames[i] + suffix; }

// Hashes what passes through and, when given a file, writes it there.
struct Sink : Stream {
    mbedtls_sha256_context hash;
    File* file;
    uint32_t bytes = 0, limit, total, *done;
    bool failed = false;

    Sink(File* to, uint32_t most, uint32_t* sum = nullptr, uint32_t of = 0) : file(to), limit(most), total(of), done(sum) {
        mbedtls_sha256_init(&hash);
        mbedtls_sha256_starts(&hash, 0);
    }
    ~Sink() { mbedtls_sha256_free(&hash); }
    size_t write(const uint8_t* data, size_t n) override {
        if (bytes + n > limit || (file && file->write(data, n) != n)) {
            failed = true;
            return 0;
        }
        mbedtls_sha256_update(&hash, data, n);
        bytes += n;
        if (done) {
            int before = *done * 100 / total;
            *done += n;
            int after = *done * 100 / total;
            if (after != before) publish(State::Working, after);
        }
        return n;
    }
    size_t write(uint8_t b) override { return write(&b, 1); }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    bool matches(const Entry& e) {
        uint8_t digest[32];
        mbedtls_sha256_finish(&hash, digest);
        char text[65];
        for (int i = 0; i < 32; i++) snprintf(text + 2 * i, 3, "%02x", digest[i]);
        return !failed && bytes == e.bytes && !strcmp(text, e.sha256);
    }
};

// Reads back from the card, so a bad write is caught too.
bool onCard(int i, const Entry& e, const char* suffix = "") {
    File file = SD_MMC.open(path(i, suffix));
    if (!file || file.size() != e.bytes) return false;
    Sink sink(nullptr, e.bytes);
    uint8_t chunk[512];
    int n;
    while ((n = file.read(chunk, sizeof chunk)) > 0) sink.write(chunk, n);
    return sink.matches(e);
}

// Certificates are checked. GitHub answers with a redirect to where the file is kept.
bool get(const String& url, Stream& into) {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(8000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(client, url)) return false;
    int code = http.GET();
    int written = code == 200 ? http.writeToStream(&into) : -1;
    http.end();
    Serial.printf("[stars] GET %d bytes=%d\n", code, written);
    return written >= 0;
}

struct TextSink : Stream {
    String text;
    size_t write(uint8_t b) override { return write(&b, 1); }
    size_t write(const uint8_t* data, size_t n) override {
        if (text.length() + n > 4096 || !text.concat((const char*)data, n)) return 0;
        return n;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
};

State fetch() {
    if (SD_MMC.cardType() == CARD_NONE) return State::NoCard;
    SD_MMC.mkdir("/skymap");
    TextSink manifest;
    if (!get(String(kRelease) + "manifest.json", manifest)) return State::Failed;
    Entry want[kFiles];
    if (!parseManifest(manifest.text.c_str(), want)) return State::Damaged;
    if (spoil) {
        spoil = false;
        want[2].sha256[0] = want[2].sha256[0] == '0' ? '1' : '0';
    }
    bool need[kFiles];
    uint32_t total = 0, done = 0;
    for (int i = 0; i < kFiles; i++) {
        need[i] = !onCard(i, want[i]);
        if (need[i]) total += want[i].bytes;
    }
    if (!total) return State::Current;

    State result = State::Installed;
    for (int i = 0; i < kFiles && result == State::Installed; i++) {
        if (!need[i]) continue;
        File file = SD_MMC.open(path(i, ".new"), FILE_WRITE);
        if (!file) return State::NoCard;
        Sink sink(&file, want[i].bytes, &done, total);
        bool arrived = get(String(kRelease) + kNames[i], sink);
        file.close();
        if (!arrived) result = State::Failed;
        else if (!sink.matches(want[i]) || !onCard(i, want[i], ".new")) result = State::Damaged;
    }
    if (result != State::Installed) {
        for (int i = 0; i < kFiles; i++) SD_MMC.remove(path(i, ".new"));
        return result;
    }
    File marker = SD_MMC.open(kMarker, FILE_WRITE);
    if (!marker || !marker.print("ready\n")) return State::NoCard;
    marker.close();
    finishInstall();
    return State::Installed;
}

void task(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(300));
        if (!wanted) continue;
        wanted = false;
        publish(State::Working);
        State result = WiFi.status() == WL_CONNECTED ? fetch() : State::NoWifi;
        Serial.printf("[stars] result=%d internal_free=%u\n", (int)result, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        publish(result);
    }
}

}  // namespace

void finishInstall() {
    bool ready = SD_MMC.exists(kMarker);
    for (int i = 0; i < kFiles; i++) {
        String fresh = path(i, ".new");
        if (!SD_MMC.exists(fresh)) continue;
        if (ready) {
            SD_MMC.remove(path(i));
            SD_MMC.rename(fresh, path(i));
        } else {
            SD_MMC.remove(fresh);  // an unfinished download
        }
    }
    if (ready) SD_MMC.remove(kMarker);
}

void begin() { xTaskCreatePinnedToCore(task, "stars", 12288, nullptr, 1, nullptr, 0); }
void requestUpdate() {
    publish(State::Working);
    wanted = true;
}

Status status() {
    portENTER_CRITICAL(&lock);
    Status copy = current;
    portEXIT_CRITICAL(&lock);
    return copy;
}

uint32_t revision() { return changes; }
#ifdef SKY_CONSOLE
void spoilNextCheck() { spoil = true; }
#endif

}  // namespace starfiles
