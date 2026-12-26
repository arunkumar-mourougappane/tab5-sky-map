#include <Arduino.h>
#include <M5Unified.h>

void setup() {
    M5.begin(M5.config());
    Serial.begin(115200);

    M5.Display.setRotation(3);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextDatum(middle_center);
    M5.Display.setTextSize(4);
    M5.Display.drawString("Tab5 Sky Map", M5.Display.width() / 2, M5.Display.height() / 2);

    Serial.printf("display %dx%d, PSRAM %u bytes\n",
                  M5.Display.width(), M5.Display.height(), ESP.getPsramSize());
}

void loop() {
    M5.update();
    delay(10);
}
