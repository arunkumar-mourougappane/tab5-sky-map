// Motion sensor task and GPS.
#include <TinyGPSPlus.h>
#include <freertos/semphr.h>
#include <time.h>

#include "app.h"

namespace app {

SemaphoreHandle_t i2cLock;  // the motion sensor, touch and power chips share one bus
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static sky::Attitude latest;
static TinyGPSPlus gps;

static void imuTask(void*) {
    using sky::Vec;
    sky::Attitude att;
    Vec bias{0, 0, 0};
    bool first = true;
    uint32_t last = micros(), stillSince = millis();
    for (;;) {
        xSemaphoreTake(i2cLock, portMAX_DELAY);
        bool fresh = M5.Imu.update();
        auto d = M5.Imu.getImuData();
        xSemaphoreGive(i2cLock);
        if (!fresh) {
            vTaskDelay(1);
            continue;
        }
        Vec accel{d.accel.x, d.accel.y, d.accel.z};
        Vec gyro{d.gyro.x * sky::kRad, d.gyro.y * sky::kRad, d.gyro.z * sky::kRad};
        uint32_t now = micros();
        float dt = (now - last) * 1e-6f;
        last = now;
        if (first) {
            att.reset(accel);
            if (length(gyro) < 1.0f * sky::kRad) bias = gyro;
            first = false;
        }
        // At rest for a second: what the gyro reads is bias.
        if (length(gyro - bias) > 0.8f * sky::kRad) stillSince = millis();
        else if (millis() - stillSince > 1000) bias = bias + (gyro - bias) * 0.005f;
        att.update(gyro - bias, accel, dt);
        portENTER_CRITICAL(&lock);
        latest = att;
        portEXIT_CRITICAL(&lock);
        vTaskDelay(pdMS_TO_TICKS(4));
    }
}

void startSensors() {
    i2cLock = xSemaphoreCreateMutex();
    Serial1.setRxBufferSize(2048);
    Serial1.begin(115200, SERIAL_8N1, 54, 53);
    state.unixAt = time(nullptr);  // from the clock chip, until GPS time arrives
    state.timeAt = millis();
    xTaskCreatePinnedToCore(imuTask, "imu", 4096, nullptr, 3, nullptr, 0);
}

sky::Attitude attitude() {
    portENTER_CRITICAL(&lock);
    sky::Attitude copy = latest;
    portEXIT_CRITICAL(&lock);
    return copy;
}

void readGps() {
    while (Serial1.available()) gps.encode(Serial1.read());
    if (gps.location.isUpdated() && gps.location.isValid()) state.lat = gps.location.lat(), state.lon = gps.location.lng();
    state.fix = gps.location.isValid() && gps.location.age() < 5000;
    if (gps.satellites.isValid()) state.satellites = gps.satellites.value();
    if (gps.time.isUpdated() && gps.date.isValid() && gps.date.year() >= 2026) {
        struct tm t = {};
        t.tm_year = gps.date.year() - 1900, t.tm_mon = gps.date.month() - 1, t.tm_mday = gps.date.day();
        t.tm_hour = gps.time.hour(), t.tm_min = gps.time.minute(), t.tm_sec = gps.time.second();
        state.unixAt = mktime(&t);  // TZ is unset, so this is UT
        state.timeAt = millis();
    }
}

}  // namespace app
