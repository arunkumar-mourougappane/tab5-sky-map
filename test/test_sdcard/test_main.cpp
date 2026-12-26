// On-device SD card assessment.
//   pio test -e m5stack-tab5 -f test_sdcard            keeps the card's files
//   SD_WIPE=1 pio test -e m5stack-tab5 -f test_sdcard  FORMATS THE CARD first
// Without the wipe it writes only inside /skymap_test and removes it afterwards.
#include <Arduino.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <esp_rom_crc.h>
#include <ff.h>
#include <unity.h>

#ifndef SD_WIPE
#define SD_WIPE 0
#endif

static const char* kDir = "/skymap_test";
static constexpr size_t kChunk = 32 * 1024;
static uint8_t* g_psram = nullptr;
static uint8_t* g_internal = nullptr;

static bool mountCard() {
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);  // CLK, CMD, D0-D3
    SD_MMC.setPowerChannel(4);
    return SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT);
}

static void report(const char* format, ...) {
    char line[160];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    TEST_MESSAGE(line);
}

static void listTree(const char* path, int depth, int& files, uint64_t& bytes) {
    File dir = SD_MMC.open(path);
    for (File entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
        if (entry.isDirectory()) {
            if (depth < 2) report("%s/", entry.path());
            listTree(entry.path(), depth + 1, files, bytes);
        } else {
            if (files < 60) report("%s  %u B", entry.path(), (unsigned)entry.size());
            files++;
            bytes += entry.size();
        }
    }
}

// Deterministic content, so a file can be checked without keeping a copy.
static void fill(uint8_t* buffer, size_t length, uint32_t seed) {
    uint32_t x = seed * 2654435761u + 1;
    for (size_t i = 0; i < length; i++) {
        x ^= x << 13, x ^= x >> 17, x ^= x << 5;
        buffer[i] = x;
    }
}

static uint32_t writeFile(const char* path, size_t total, uint8_t* buffer, float* mbps, uint32_t* worstMs) {
    File file = SD_MMC.open(path, FILE_WRITE);
    TEST_ASSERT_TRUE_MESSAGE(file, path);
    uint32_t crc = 0, spent = 0, worst = 0;
    for (size_t done = 0, i = 0; done < total; i++) {
        size_t n = min(kChunk, total - done);
        fill(buffer, n, i);
        crc = esp_rom_crc32_le(crc, buffer, n);
        uint32_t t0 = micros();
        TEST_ASSERT_EQUAL_UINT32(n, file.write(buffer, n));
        uint32_t t = micros() - t0;
        spent += t;
        worst = max(worst, t);
        done += n;
    }
    uint32_t t0 = micros();
    file.close();
    spent += micros() - t0;
    if (mbps) *mbps = total / (float)spent;
    if (worstMs) *worstMs = worst / 1000;
    return crc;
}

static uint32_t readFile(const char* path, uint8_t* buffer, float* mbps) {
    File file = SD_MMC.open(path);
    TEST_ASSERT_TRUE_MESSAGE(file, path);
    uint32_t crc = 0, spent = 0;
    size_t total = 0;
    while (true) {
        uint32_t t0 = micros();
        int n = file.read(buffer, kChunk);
        spent += micros() - t0;
        if (n <= 0) break;
        crc = esp_rom_crc32_le(crc, buffer, n);
        total += n;
    }
    if (mbps) *mbps = total / (float)spent;
    return crc;
}

static void test_mounts_and_reports() {
    TEST_ASSERT_TRUE_MESSAGE(mountCard(), "no card, or it is not FAT");
    TEST_ASSERT_NOT_EQUAL(CARD_NONE, SD_MMC.cardType());
    report("type=%d card_mb=%llu volume_mb=%llu used_mb=%llu", (int)SD_MMC.cardType(), SD_MMC.cardSize() >> 20,
           SD_MMC.totalBytes() >> 20, SD_MMC.usedBytes() >> 20);
}

static void test_lists_existing_files() {
    int files = 0;
    uint64_t bytes = 0;
    listTree("/", 0, files, bytes);
    report("existing: %d files, %llu bytes (first 60 listed)", files, bytes);
}

static void test_wipe() {
    if (!SD_WIPE) TEST_IGNORE_MESSAGE("card kept; set SD_WIPE=1 to format it");
    // A reset (opening the serial port causes one) must not format again: once per build.
    const char* build = __DATE__ " " __TIME__;
    Preferences prefs;
    TEST_ASSERT_TRUE(prefs.begin("sdtest", false));
    if (prefs.getString("wiped") == build) {
        report("this build already formatted the card; not again");
        return;
    }
    void* work = heap_caps_malloc(32 * 1024, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    TEST_ASSERT_NOT_NULL(work);
    const MKFS_PARM options = {FM_FAT32, 0, 0, 0, 0};
    uint32_t t0 = millis();
    FRESULT result = f_mkfs("0:", &options, work, 32 * 1024);
    free(work);
    TEST_ASSERT_EQUAL_INT_MESSAGE(FR_OK, result, "format failed");
    prefs.putString("wiped", build);
    SD_MMC.end();
    TEST_ASSERT_TRUE(mountCard());
    File root = SD_MMC.open("/");
    TEST_ASSERT_FALSE_MESSAGE(root.openNextFile(), "card not empty after format");
    report("formatted FAT32 in %lu ms, volume_mb=%llu", millis() - t0, SD_MMC.totalBytes() >> 20);
}

static void test_directories() {
    SD_MMC.mkdir(kDir);
    TEST_ASSERT_TRUE(SD_MMC.exists(kDir));
    TEST_ASSERT_TRUE(SD_MMC.mkdir("/skymap_test/sats"));
    TEST_ASSERT_TRUE(SD_MMC.exists("/skymap_test/sats"));
}

static void roundTrip(const char* label, size_t size, uint8_t* buffer) {
    float wr = 0, rd = 0;
    uint32_t worst = 0;
    uint32_t wrote = writeFile("/skymap_test/rt.bin", size, buffer, &wr, &worst);
    TEST_ASSERT_EQUAL_HEX32(wrote, readFile("/skymap_test/rt.bin", buffer, &rd));
    report("%s %u KB: write %.2f MB/s (worst chunk %u ms), read %.2f MB/s", label, (unsigned)(size >> 10), wr,
           (unsigned)worst, rd);
    TEST_ASSERT_TRUE(SD_MMC.remove("/skymap_test/rt.bin"));
}

static void test_round_trip_internal_buffer() { roundTrip("internal", 4 << 20, g_internal); }
static void test_round_trip_psram_buffer() { roundTrip("psram", 4 << 20, g_psram); }
static void test_round_trip_large_file() { roundTrip("psram", 64 << 20, g_psram); }

static void test_catalog_loads_into_psram() {
    const size_t size = 143 * 1024;  // 8,921 stars at 16 bytes
    uint32_t wrote = writeFile("/skymap_test/stars.bin", size, g_psram, nullptr, nullptr);
    uint8_t* whole = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    TEST_ASSERT_NOT_NULL(whole);
    File file = SD_MMC.open("/skymap_test/stars.bin");
    uint32_t t0 = micros();
    TEST_ASSERT_EQUAL_UINT32(size, file.read(whole, size));
    uint32_t took = micros() - t0;
    file.close();
    TEST_ASSERT_EQUAL_HEX32(wrote, esp_rom_crc32_le(0, whole, size));
    free(whole);
    report("143 KB catalog into PSRAM in %.1f ms", took / 1000.0f);
}

// The updater depends on this: FatFS will not rename onto an existing name.
static void test_update_swap() {
    const char *live = "/skymap_test/dso.bin", *fresh = "/skymap_test/dso.bin.new", *old = "/skymap_test/dso.bin.old";
    uint32_t v1 = writeFile(live, 56 * 1024, g_psram, nullptr, nullptr);
    uint32_t v2 = writeFile(fresh, 60 * 1024, g_psram, nullptr, nullptr);
    TEST_ASSERT_FALSE_MESSAGE(SD_MMC.rename(fresh, live), "rename replaced a file; the updater assumes it cannot");
    TEST_ASSERT_TRUE(SD_MMC.rename(live, old));
    TEST_ASSERT_TRUE(SD_MMC.rename(fresh, live));
    TEST_ASSERT_EQUAL_HEX32(v2, readFile(live, g_psram, nullptr));
    TEST_ASSERT_EQUAL_HEX32(v1, readFile(old, g_psram, nullptr));
}

static void test_many_small_files() {
    char path[64];
    uint32_t t0 = millis();
    for (int i = 0; i < 200; i++) {
        snprintf(path, sizeof path, "/skymap_test/sats/object-with-a-long-name-%03d.csv", i);
        File file = SD_MMC.open(path, FILE_WRITE);
        TEST_ASSERT_TRUE(file);
        TEST_ASSERT_EQUAL_UINT32(3, file.print(100 + i));
        file.close();
    }
    uint32_t created = millis() - t0;
    for (int i = 0; i < 200; i++) {
        snprintf(path, sizeof path, "/skymap_test/sats/object-with-a-long-name-%03d.csv", i);
        File file = SD_MMC.open(path);
        TEST_ASSERT_EQUAL_INT(100 + i, file.parseInt());
        file.close();
        TEST_ASSERT_TRUE(SD_MMC.remove(path));
    }
    report("200 long-named files created in %lu ms", created);
}

static void test_survives_remount() {
    uint32_t wrote = writeFile("/skymap_test/keep.bin", 256 * 1024, g_psram, nullptr, nullptr);
    for (int i = 0; i < 10; i++) {
        SD_MMC.end();
        delay(50);
        TEST_ASSERT_TRUE_MESSAGE(mountCard(), "remount failed");
        TEST_ASSERT_EQUAL_HEX32(wrote, readFile("/skymap_test/keep.bin", g_psram, nullptr));
    }
}

static void test_cleanup() {
    for (const char* name : {"/skymap_test/stars.bin", "/skymap_test/dso.bin", "/skymap_test/dso.bin.old",
                             "/skymap_test/keep.bin"})
        SD_MMC.remove(name);
    TEST_ASSERT_TRUE(SD_MMC.rmdir("/skymap_test/sats"));
    TEST_ASSERT_TRUE(SD_MMC.rmdir(kDir));
}

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);
    delay(3000);
    g_psram = (uint8_t*)heap_caps_aligned_alloc(64, kChunk, MALLOC_CAP_SPIRAM);
    g_internal = (uint8_t*)heap_caps_aligned_alloc(64, kChunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    UNITY_BEGIN();
    RUN_TEST(test_mounts_and_reports);
    // Nothing else is meaningful, and nothing may be touched, without a mounted card.
    if (SD_MMC.cardType() != CARD_NONE && g_psram && g_internal) {
        RUN_TEST(test_lists_existing_files);
        RUN_TEST(test_wipe);
        RUN_TEST(test_directories);
        RUN_TEST(test_round_trip_internal_buffer);
        RUN_TEST(test_round_trip_psram_buffer);
        RUN_TEST(test_round_trip_large_file);
        RUN_TEST(test_catalog_loads_into_psram);
        RUN_TEST(test_update_swap);
        RUN_TEST(test_many_small_files);
        RUN_TEST(test_survives_remount);
        RUN_TEST(test_cleanup);
    }
    UNITY_END();
}

void loop() {}
