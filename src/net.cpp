#include "net.h"

#include <Preferences.h>
#include <WiFi.h>
#include <freertos/semphr.h>

#include <algorithm>

#include "wifi_seed.h"

// Names and passwords are never logged.
namespace net {
namespace {

SemaphoreHandle_t mutex;
Snapshot shared;
volatile uint32_t changes;
volatile uint8_t dropReason;

// Requests from the screens, guarded by the mutex.
bool wantScan, wantJoin, wantForget, joinSaved;
Network joinTarget;
char forgetName[33];
bool wantAp, apChanged;
volatile bool apUp;
char apName[33], apPassword[17];

struct Guard {
    Guard() { xSemaphoreTake(mutex, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(mutex); }
};

int8_t bars(int rssi) { return rssi > -60 ? 3 : rssi > -72 ? 2 : 1; }

void announce(Event event, const char* subject) {
    Guard guard;
    shared.event = event;
    strlcpy(shared.subject, subject, sizeof shared.subject);
    changes++;
}

void store() {
    Preferences prefs;
    if (!prefs.begin("net", false)) return;
    SavedList copy;
    {
        Guard guard;
        copy = shared.saved;
    }
    prefs.putBytes("list", copy.items, sizeof(Network) * kMaxSaved);
    prefs.putInt("count", copy.count);
    prefs.end();
}

// Load the list, then add the .env networks if that set changed since last time,
// so a network forgotten on the tablet does not come back at every start.
void load() {
    Preferences prefs;
    if (!prefs.begin("net", false)) return;
    SavedList& list = shared.saved;
    int count = prefs.getInt("count", 0);
    if (count > 0 && count <= kMaxSaved && prefs.getBytes("list", list.items, sizeof list.items) == sizeof list.items) {
        list.count = count;
        for (Network& n : list.items) n.ssid[32] = 0, n.password[63] = 0;
    }
    uint32_t hash = 2166136261u;
    for (int i = 0; i < kWifiSeedCount; i++) hash = hashText(hashText(hash, kWifiSeeds[i].ssid), kWifiSeeds[i].password);
    bool changed = kWifiSeedCount && prefs.getUInt("seed", 0) != hash;
    if (changed) {
        for (int i = 0; i < kWifiSeedCount; i++) list.put(kWifiSeeds[i].ssid, kWifiSeeds[i].password);
        prefs.putUInt("seed", hash);
    }
    prefs.end();
    if (changed) store();
}

bool waiting() {
    Guard guard;
    return wantScan || wantJoin || wantForget || apChanged;
}

void runScan() {
    {
        Guard guard;
        shared.scanning = true;
        changes++;
    }
    int n = WiFi.scanNetworks();
    Found found[kMaxFound];
    int count = 0;
    // The driver lists the strongest first; keep one entry per name.
    for (int i = 0; i < n && count < kMaxFound; i++) {
        String name = WiFi.SSID(i);
        if (!name.length() || name.length() > 32) continue;
        bool seen = false;
        for (int j = 0; j < count; j++) seen |= name == found[j].ssid;
        if (seen) continue;
        strlcpy(found[count].ssid, name.c_str(), sizeof found[count].ssid);
        found[count].strength = bars(WiFi.RSSI(i));
        found[count].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
        count++;
    }
    WiFi.scanDelete();
    std::stable_sort(found, found + count, [](const Found& a, const Found& b) { return a.strength > b.strength; });
    Guard guard;
    memcpy(shared.found, found, sizeof found);
    shared.foundCount = count;
    shared.scanning = false;
    shared.scanned = true;
    changes++;
    Serial.printf("[net] scan found=%d\n", count);
}

// Tries one network for up to 15 s. A user request cuts it short unless it is the user's own.
Event attempt(const Network& target, bool automatic) {
    WiFi.disconnect();
    vTaskDelay(pdMS_TO_TICKS(300));
    dropReason = 0;
    {
        Guard guard;
        shared.connected[0] = 0;
        shared.strength = 0;
    }
    announce(Event::Joining, target.ssid);
    WiFi.begin(target.ssid, target.password[0] ? target.password : nullptr);
    uint32_t began = millis();
    while (millis() - began < 15000) {
        if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[net] joined ms=%lu internal_free=%u\n", millis() - began,
                          heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            return Event::Joined;
        }
        uint8_t reason = dropReason;
        if (reason == WIFI_REASON_NO_AP_FOUND) return Event::NotInRange;
        if (reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
            reason == WIFI_REASON_HANDSHAKE_TIMEOUT)
            return Event::WrongPassword;
        if (automatic && waiting()) break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    Serial.printf("[net] join failed reason=%u\n", dropReason);
    WiFi.disconnect();
    return Event::NotInRange;
}

void settle(Event event, const char* ssid) {
    {
        Guard guard;
        bool up = event == Event::Joined;
        strlcpy(shared.connected, up ? ssid : "", sizeof shared.connected);
        shared.strength = up ? bars(WiFi.RSSI()) : 0;
    }
    announce(event, ssid);
}

void task(void*) {
    WiFi.persistent(false);  // the only copy of a password is in our own list
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
        if (info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE) dropReason = info.wifi_sta_disconnected.reason;
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

    uint32_t nextTry = 0, backoff = 30000, polled = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        bool scanNow, joinNow, forgetNow, useSaved;
        Network target;
        char gone[33];
        {
            Guard guard;
            scanNow = wantScan, joinNow = wantJoin, forgetNow = wantForget, useSaved = joinSaved;
            target = joinTarget;
            strlcpy(gone, forgetName, sizeof gone);
            wantScan = wantJoin = wantForget = false;
            memset(&joinTarget, 0, sizeof joinTarget);
        }
        bool apNow, apOn;
        {
            Guard guard;
            apNow = apChanged, apOn = wantAp;
            apChanged = false;
        }
        if (apNow) {
            if (apOn) {
                WiFi.mode(WIFI_AP_STA);
                apUp = WiFi.softAP(apName, apPassword, 1, 0, 2);
            } else {
                WiFi.softAPdisconnect(true);
                WiFi.mode(WIFI_STA);
                apUp = false;
                nextTry = millis();  // pick up anything added from the phone
            }
            Serial.printf("[net] access_point=%d internal_free=%u\n", apUp, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        }
        if (forgetNow) {
            bool current;
            {
                Guard guard;
                shared.saved.remove(gone);
                current = !strcmp(shared.connected, gone);
            }
            store();
            if (current) WiFi.disconnect(), settle(Event::None, "");
            else announce(Event::None, "");
        }
        if (scanNow) runScan();
        if (joinNow) {
            if (useSaved) {
                Guard guard;
                int i = shared.saved.find(target.ssid);
                if (i >= 0) target = shared.saved.items[i];
            }
            Event result = attempt(target, false);
            if (result == Event::Joined) {
                bool kept;
                {
                    Guard guard;
                    kept = shared.saved.put(target.ssid, target.password);
                }
                if (kept) store();
                settle(Event::Joined, target.ssid);
                if (!kept) announce(Event::Full, target.ssid);
                backoff = 30000;
            } else {
                settle(result, target.ssid);
                nextTry = millis() + backoff;  // leave the message up before trying others
            }
        }

        bool up = WiFi.status() == WL_CONNECTED;
        bool recorded;
        {
            Guard guard;
            recorded = shared.connected[0] != 0;
        }
        if (recorded && !up) {  // the connection dropped
            settle(Event::None, "");
            nextTry = millis() + 5000;
        }
        if (up && millis() - polled > 10000) {  // each query goes to the radio chip
            polled = millis();
            int8_t now = bars(WiFi.RSSI());
            Guard guard;
            if (now != shared.strength) shared.strength = now, changes++;
        }

        // Join by itself: the strongest saved network in range, then the next.
        if (up || apUp || (int32_t)(millis() - nextTry) < 0 || waiting()) continue;
        SavedList saved;
        {
            Guard guard;
            saved = shared.saved;
        }
        if (saved.count) {
            runScan();
            Found found[kMaxFound];
            int count;
            {
                Guard guard;
                memcpy(found, shared.found, sizeof found);
                count = shared.foundCount;
            }
            for (int i = 0; i < count && !waiting(); i++) {
                int at = saved.find(found[i].ssid);
                if (at < 0) continue;
                Event result = attempt(saved.items[at], true);
                if (result == Event::Joined) {
                    settle(result, found[i].ssid);
                    backoff = 30000;
                    break;
                }
                settle(Event::None, "");
            }
        }
        if (WiFi.status() != WL_CONNECTED) {
            nextTry = millis() + backoff;
            backoff = std::min<uint32_t>(backoff * 2, 300000);
        }
    }
}

}  // namespace

void start() {
    mutex = xSemaphoreCreateMutex();
    load();
    Serial.printf("[net] seeds=%d saved=%d\n", kWifiSeedCount, shared.saved.count);
    xTaskCreatePinnedToCore(task, "net", 12288, nullptr, 1, nullptr, 0);
}

uint32_t revision() { return changes; }

void read(Snapshot& out) {
    Guard guard;
    out = shared;
}

int strength() {
    Guard guard;
    return shared.strength;
}

void scan() {
    Guard guard;
    wantScan = true;
    shared.scanning = true;  // so the screen says so before the task gets to it
    changes++;
}

void join(const char* ssid, const char* password) {
    Guard guard;
    wantJoin = true;
    joinSaved = !password;
    strlcpy(joinTarget.ssid, ssid, sizeof joinTarget.ssid);
    strlcpy(joinTarget.password, password ? password : "", sizeof joinTarget.password);
    shared.event = Event::Joining;
    strlcpy(shared.subject, ssid, sizeof shared.subject);
    changes++;
}

void forget(const char* ssid) {
    Guard guard;
    wantForget = true;
    strlcpy(forgetName, ssid, sizeof forgetName);
}

bool add(const char* ssid, const char* password) {
    bool kept;
    {
        Guard guard;
        kept = shared.saved.put(ssid, password);
        changes++;
    }
    if (kept) store();
    return kept;
}

void accessPoint(const char* name, const char* password) {
    Guard guard;
    wantAp = name != nullptr;
    apChanged = true;
    if (name) {
        strlcpy(apName, name, sizeof apName);
        strlcpy(apPassword, password, sizeof apPassword);
    }
}

bool accessPointUp() { return apUp; }

}  // namespace net
