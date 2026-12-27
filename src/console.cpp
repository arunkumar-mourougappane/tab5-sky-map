// Serial console for testing without hands:  SHOT | TAP x y | DRAG x0 y0 x1 y1 | STATS
// SHOT replies "SHOT 640 360\n" and then raw little-endian-swapped RGB565, half size.
// Built only in the "console" environment; the normal application ignores the port.
#include <SD_MMC.h>

#include "app.h"
#include "net.h"
#include "sats.h"
#include "starfiles.h"
#include "web.h"
#include "wifi_seed.h"

namespace app {

#ifndef SKY_CONSOLE
void consolePoll() {}
#else

static void screenshot() {
    auto* row = (uint16_t*)heap_caps_malloc(kW * 2, MALLOC_CAP_SPIRAM);
    auto* half = (uint16_t*)heap_caps_malloc(kW, MALLOC_CAP_SPIRAM);
    if (row && half) {
        Serial.setTxTimeoutMs(2000);  // someone is reading
        Serial.printf("SHOT %d %d\n", kW / 2, kH / 2);
        for (int y = 0; y < kH; y += 2) {
            M5.Display.readRect(0, y, kW, 1, row);
            for (int x = 0; x < kW / 2; x++) half[x] = row[2 * x];
            const uint8_t* data = (const uint8_t*)half;
            for (size_t left = kW, n; left; left -= n, data += n)
                if (!(n = Serial.write(data, left))) break;
        }
        Serial.println("END");
        Serial.setTxTimeoutMs(0);
    }
    free(row);
    free(half);
}

void consolePoll() {
    static char line[64];
    static size_t length = 0;
    while (Serial.available()) {
        char ch = Serial.read();
        if (ch != '\n') {
            if (length < sizeof line - 1) line[length++] = ch;
            continue;
        }
        line[length] = 0;
        length = 0;
        int a, b, c, d;
        if (!strcmp(line, "SHOT")) {
            screenshot();
        } else if (sscanf(line, "TAP %d %d", &a, &b) == 2) {
            uiTouch(a, b, 0, 0, false, true);
        } else if (sscanf(line, "DRAG %d %d %d %d", &a, &b, &c, &d) == 4) {
            uiTouch(a, b, 0, 0, true, false);
            uiTouch(c, d, c - a, d - b, true, false);
            uiTouch(c, d, 0, 0, false, true);
        } else if (!strcmp(line, "MASK")) {
            state.maskNames = true;
            uiRefresh();
        } else if (!strcmp(line, "FAILJOIN away")) {  // a network that does not exist
            net::join("skymap-no-such-network", "not-a-password");
        } else if (!strcmp(line, "FAILJOIN password") && kWifiSeedCount) {  // the first .env network, wrongly
            net::join(kWifiSeeds[0].ssid, "not-the-password");
        } else if (!strcmp(line, "SATS")) {
            for (int i = 0; i < sats::kCount; i++)
                if (sats::known(i))
                    Serial.printf("SAT %s alt=%.1f az=%.1f range=%.0f lit=%d age=%.2f\n", sats::name(i), sats::look(i).altitude,
                                  sats::look(i).azimuth, sats::look(i).range, sats::look(i).sunlit, sats::ageDays(i));
            Serial.println("SATSEND");
        } else if (!strcmp(line, "WEB")) {  // for the test script: it needs the PIN shown on screen
            web::Info in = web::info();
            Serial.printf("WEB running=%d closed=%d pin=%s own=%s home=%s\n", in.running, (int)in.closed, in.pin, in.ownIp, in.homeIp);
        } else if (!strcmp(line, "FORGETTEST")) {
            web::forgetTestData();
        } else if (!strcmp(line, "DROPSTARS")) {  // missing files for the updater to fetch
            for (const char* file : {"/skymap/stars.bin", "/skymap/dso.bin", "/skymap/lines.bin", "/skymap/names.bin"})
                SD_MMC.remove(file);
        } else if (!strcmp(line, "HALFSWAP")) {  // as if power failed during an install
            bool moved = SD_MMC.rename("/skymap/lines.bin", "/skymap/lines.bin.new");
            File marker = SD_MMC.open("/skymap/update.ready", FILE_WRITE);
            if (marker) marker.print("ready\n");
            Serial.printf("HALFSWAP moved=%d marker=%d\n", moved, (bool)marker);
        } else if (!strcmp(line, "SPOIL")) {
            starfiles::spoilNextCheck();
        } else if (!strcmp(line, "AGE")) {  // as if aligned ten minutes earlier
            state.alignedAt -= 10 * 60 * 1000;
        } else if (!strcmp(line, "STATS")) {
            Serial.printf("backlight=%u\n", M5.Display.getBrightness());
            Serial.printf("STATS unix=%.3f screen=%d selected=%d guide=%d aligned=%d follow=%d fov=%.0f az=%.0f alt=%.0f internal=%u psram=%u\n",
                          unixNow(), (int)state.screen, (int)state.selected.kind, (int)state.guide.kind, state.aligned, state.follow,
                          state.fov, state.viewAz, state.viewAlt, heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ESP.getFreePsram());
        }
    }
}

#endif  // SKY_CONSOLE

}  // namespace app
