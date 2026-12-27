// Loads the SKY1 files built by tools/build_catalog.py from the SD card into PSRAM.
#include <SD_MMC.h>

#include "app.h"
#include "sats.h"
#include "starfiles.h"

namespace app {

Catalog catalog;

static uint8_t* readFile(const char* path, size_t& size) {
    File file = SD_MMC.open(path);
    if (!file) return nullptr;
    size = file.size();
    uint8_t* data = (uint8_t*)heap_caps_malloc(size + 1, MALLOC_CAP_SPIRAM);
    if (data && file.read(data, size) == (int)size) {
        data[size] = 0;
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

// Record count of a file with fixed records, or -1 if the header does not fit the file.
static int records(const uint8_t* data, size_t size, size_t recordSize) {
    if (!data || size < 16 || memcmp(data, "SKY1", 4)) return -1;
    uint32_t count = at<uint32_t>(data + 8);
    return count <= (size - 16) / recordSize ? (int)count : -1;
}

template <typename T>
static T* table(size_t count) {
    return (T*)heap_caps_calloc(count ? count : 1, sizeof(T), MALLOC_CAP_SPIRAM);
}

bool loadCatalog() {
    SD_MMC.setPins(43, 44, 39, 40, 41, 42);
    SD_MMC.setPowerChannel(4);
    if (!SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT)) return false;
    starfiles::finishInstall();

    size_t starBytes = 0, deepBytes = 0, lineBytes = 0, nameBytes = 0;
    uint8_t* stars = readFile("/skymap/stars.bin", starBytes);
    uint8_t* deep = readFile("/skymap/dso.bin", deepBytes);
    uint8_t* lines = readFile("/skymap/lines.bin", lineBytes);
    catalog.names = (char*)readFile("/skymap/names.bin", nameBytes);
    int starCount = records(stars, starBytes, 16), deepCount = records(deep, deepBytes, 24);
    bool ok = starCount >= 0 && deepCount >= 0 && catalog.names && nameBytes && lines && lineBytes >= 16 &&
              !memcmp(lines, "SKY1", 4);
    auto name = [&](uint32_t offset) { return offset < nameBytes ? offset : 0u; };

    if (ok) {
        catalog.stars = table<Star>(starCount);
        catalog.deep = table<Deep>(deepCount);
        catalog.lines = table<Segment>(lineBytes / 8);
        ok = catalog.stars && catalog.deep && catalog.lines;
    }
    if (ok) {
        for (int i = 0; i < starCount; i++) {
            const uint8_t* r = stars + 16 + 16 * i;
            Star& s = catalog.stars[i];
            s.ra = at<float>(r), s.dec = at<float>(r + 4);
            s.mag = at<int16_t>(r + 8) / 100.0f, s.bv = at<int16_t>(r + 10) / 100.0f;
            s.name = name(at<uint32_t>(r + 12));
            s.v = sky::equatorial(s.ra, s.dec);
        }
        catalog.starCount = starCount;
        for (int i = 0; i < deepCount; i++) {
            const uint8_t* r = deep + 16 + 24 * i;
            Deep& d = catalog.deep[i];
            d.ra = at<float>(r), d.dec = at<float>(r + 4);
            d.mag = at<int16_t>(r + 8) / 100.0f;
            d.type = r[12], d.messier = r[13];
            d.name = name(at<uint32_t>(r + 16)), d.id = name(at<uint32_t>(r + 20));
            d.v = sky::equatorial(d.ra, d.dec);
        }
        catalog.deepCount = deepCount;
        uint32_t polylines = at<uint32_t>(lines + 8);
        size_t offset = 16;
        for (uint32_t i = 0; i < polylines && offset + 2 <= lineBytes; i++) {
            uint16_t points = at<uint16_t>(lines + offset);
            offset += 2;
            if (offset + points * 8u > lineBytes) break;
            for (uint16_t p = 1; p < points; p++) {
                const uint8_t* a = lines + offset + 8 * (p - 1);
                catalog.lines[catalog.lineCount++] = {sky::equatorial(at<float>(a), at<float>(a + 4)),
                                                      sky::equatorial(at<float>(a + 8), at<float>(a + 12))};
            }
            offset += points * 8;
        }
    }
    free(stars);
    free(deep);
    free(lines);
    return ok;
}

const char* objectName(const Selection& s, char* buffer, size_t size) {
    buffer[0] = 0;
    if (s.kind == Kind::Star) {
        const Star& star = catalog.stars[s.index];
        if (star.name) snprintf(buffer, size, "%s", catalog.names + star.name);
        else snprintf(buffer, size, "Star mag %.1f", star.mag);
    } else if (s.kind == Kind::Deep) {
        const Deep& d = catalog.deep[s.index];
        if (d.messier) snprintf(buffer, size, "M%u", d.messier);
        else snprintf(buffer, size, "%s", catalog.names + d.id);
    } else if (s.kind == Kind::Body) {
        snprintf(buffer, size, "%s", bodyName(s.index));
    } else if (s.kind == Kind::Satellite) {
        snprintf(buffer, size, "%s", sats::name(s.index));
    }
    return buffer;
}

bool objectData(const Selection& s, sky::Vec& v, float& ra, float& dec, float& mag) {
    if (s.kind == Kind::Star) {
        const Star& o = catalog.stars[s.index];
        v = o.v, ra = o.ra, dec = o.dec, mag = o.mag;
    } else if (s.kind == Kind::Deep) {
        const Deep& o = catalog.deep[s.index];
        v = o.v, ra = o.ra, dec = o.dec, mag = o.mag;
    } else if (s.kind == Kind::Body) {
        v = body(s.index).direction();
        ra = sky::wrap360(atan2f(v.y, v.x) / sky::kRad), dec = asinf(v.z) / sky::kRad, mag = body(s.index).mag;
    } else if (s.kind == Kind::Satellite && sats::known(s.index)) {
        v = sats::direction(s.index);
        ra = sky::wrap360(atan2f(v.y, v.x) / sky::kRad), dec = asinf(constrain(v.z, -1.0f, 1.0f)) / sky::kRad, mag = 99;
    } else {
        return false;
    }
    return true;
}

}  // namespace app
