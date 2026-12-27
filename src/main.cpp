// Tab5 sky map.
#include "app.h"
#include "net.h"
#include "sats.h"
#include "starfiles.h"
#include "web.h"

using namespace app;

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);  // never wait for a reader: the log may be dropped, frames may not
    M5.Display.setRotation(3);
    M5.Display.fillScreen(TFT_BLACK);
    state.card = loadCatalog();
    startSensors();
    uiBegin();
    net::start();
    sats::begin();
    starfiles::begin();
    web::begin();
    Serial.printf("[sky] card=%d stars=%d deep=%d lines=%d psram_free=%u internal_free=%u\n", state.card,
                  catalog.starCount, catalog.deepCount, catalog.lineCount, ESP.getFreePsram(),
                  heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void loop() {
    static uint32_t report = millis(), frames = 0, busy = 0, worst = 0;
    uint32_t start = micros();

    readGps();
    consolePoll();
    xSemaphoreTake(i2cLock, portMAX_DELAY);
    M5.update();
    auto touch = M5.Touch.getDetail();
    xSemaphoreGive(i2cLock);
    if (touch.isPressed() || touch.wasClicked())
        uiTouch(touch.x, touch.y, touch.deltaX(), touch.deltaY(), touch.isPressed(), touch.wasClicked());
    uiFrame();

    uint32_t took = micros() - start;
    busy += took;
    worst = max(worst, took);
    frames++;
    if (millis() - report >= 5000) {
        Serial.printf("[sky] fps=%lu frame_ms_avg=%.1f max=%.1f screen=%d fix=%d learned=%d internal=%u psram=%u up=%lu\n",
                      (unsigned long)(frames / 5), busy / 1000.0f / frames, worst / 1000.0f, (int)state.screen, state.fix,
                      state.learnedUp, heap_caps_get_free_size(MALLOC_CAP_INTERNAL), ESP.getFreePsram(),
                      (unsigned long)(millis() / 1000));
        frames = busy = worst = 0;
        report = millis();
    }
    if (took < 16000) delayMicroseconds(16000 - took);  // the panel refreshes no faster
}
