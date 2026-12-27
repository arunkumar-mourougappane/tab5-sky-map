#include "web.h"

#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <websetup.h>

#include "app.h"
#include "net.h"

// Passwords are accepted here but never sent back, and nothing typed is logged.
namespace web {
namespace {

constexpr uint32_t kIdleMs = 10 * 60 * 1000;
WebServer server(80);
Gate gate;
Info shared{};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t changes;
volatile bool wanted, again;
char token[33];  // handed to the phone once the PIN is right
uint32_t usedAt;

String escape(const char* text) {
    String out;
    for (; *text; text++) {
        if (*text == '&') out += "&amp;";
        else if (*text == '<') out += "&lt;";
        else if (*text == '>') out += "&gt;";
        else if (*text == '"') out += "&quot;";
        else if (*text == '\'') out += "&#39;";
        else out += *text;
    }
    return out;
}

void reply(int code, const String& body) {
    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'");
    server.sendHeader("X-Frame-Options", "DENY");
    server.send(code, "text/html; charset=utf-8",
                "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
                "<title>Sky Map setup</title><style>body{font:18px system-ui;margin:24px;max-width:28em}"
                "input,button{font:inherit;width:100%;box-sizing:border-box;padding:10px;margin:4px 0 12px}"
                "[role=status]{font-weight:600}</style><h1>Sky Map setup</h1>" +
                    body);
}

String message(const char* text) { return text && *text ? String("<p role=status>") + text + "</p>" : String(); }

void pinPage(int code, const char* note) {
    reply(code, message(note) +
                    "<form method=post action=/unlock><label>PIN shown on the tablet"
                    "<input name=pin inputmode=numeric maxlength=4 autocomplete=off required></label>"
                    "<button>Unlock</button></form>");
}

void forms(const char* note) {
    String hidden = String("<input type=hidden name=token value=") + token + ">";
    String names;
    static net::Snapshot snapshot;
    net::read(snapshot);
    for (int i = 0; i < snapshot.saved.count; i++) names += "<li>" + escape(snapshot.saved.items[i].ssid) + "</li>";
    reply(200, message(note) + "<h2>Add a Wi-Fi network</h2><form method=post action=/network>" + hidden +
                   "<label>Network name<input name=ssid maxlength=32 required></label>"
                   "<label>Password (blank if open)<input name=password type=password maxlength=63></label>"
                   "<button>Save network</button></form><p>Saved:</p><ul>" +
                   names + "</ul><h2>Set your location</h2><p>Used while the GPS has no fix.</p>" +
                   "<form method=post action=/location>" + hidden +
                   "<label>Latitude<input name=lat inputmode=decimal required></label>"
                   "<label>Longitude (west is negative)<input name=lon inputmode=decimal required></label>"
                   "<button>Save location</button></form>");
}

// Every request must be addressed to us; a change must also come from our page.
bool fromOurPage(bool change) {
    usedAt = millis();
    String host = server.hostHeader();
    bool ok = hostAllowed(host.c_str(), shared.ownIp, shared.homeIp) &&
              (!change || originAllowed(server.header("Origin").c_str(), host.c_str()));
    if (!ok) server.send(403, "text/plain", "Refused.");
    return ok;
}

bool unlocked() {
    if (!fromOurPage(true)) return false;
    if (token[0] && server.arg("token") == token) return true;
    pinPage(403, "Type the PIN first.");
    return false;
}

void changed() {
    portENTER_CRITICAL(&lock);
    shared.saved = true;
    portEXIT_CRITICAL(&lock);
    changes++;
}

void end(Closed why) {
    server.stop();
    net::accessPoint(nullptr, nullptr);
    token[0] = 0;
    gate.pin[0] = 0;
    portENTER_CRITICAL(&lock);
    shared = Info{};
    shared.closed = why;
    portEXIT_CRITICAL(&lock);
    changes++;
}

void routes() {
    server.on("/", HTTP_GET, [] {
        if (fromOurPage(false)) pinPage(200, "");
    });
    server.on("/unlock", HTTP_POST, [] {
        if (!fromOurPage(true)) return;
        Unlock result = gate.attempt(server.arg("pin").c_str());
        if (result == Unlock::Ok) {
            if (!token[0])
                snprintf(token, sizeof token, "%08lx%08lx%08lx%08lx", (unsigned long)esp_random(),
                         (unsigned long)esp_random(), (unsigned long)esp_random(), (unsigned long)esp_random());
            forms("");
        } else if (result == Unlock::Wrong) {
            char note[48];
            snprintf(note, sizeof note, "Wrong PIN. %d %s left.", gate.left(), gate.left() == 1 ? "try" : "tries");
            pinPage(403, note);
        } else {
            reply(403, message("Setup closed after 5 wrong PINs. Start again on the tablet."));
            server.client().flush();
            end(Closed::WrongPins);
        }
    });
    server.on("/network", HTTP_POST, [] {
        if (!unlocked()) return;
        String ssid = server.arg("ssid"), password = server.arg("password");
        if (password.length() && password.length() < 8) return forms("That password is too short. It needs at least 8 characters.");
        if (!net::add(ssid.c_str(), password.c_str()))
            return forms("Not saved. Check the name, or forget a network on the tablet: 16 is the most.");
        changed();
        forms("Network saved. The tablet joins it after you close setup.");
    });
    server.on("/location", HTTP_POST, [] {
        if (!unlocked()) return;
        float lat, lon;
        if (!parseDegrees(server.arg("lat").c_str(), 90, lat) || !parseDegrees(server.arg("lon").c_str(), 180, lon))
            return forms("Not saved. Latitude is -90 to 90 and longitude -180 to 180.");
        Preferences prefs;
        if (prefs.begin("sky", false)) {
            prefs.putFloat("lat", lat);
            prefs.putFloat("lon", lon);
            prefs.end();
        }
        if (!app::state.fix) app::state.lat = lat, app::state.lon = lon;
        changed();
        forms(app::state.fix ? "Location saved. GPS has a fix, so it is used for now." : "Location saved.");
    });
    server.onNotFound([] {
        if (fromOurPage(false)) server.send(404, "text/plain", "Not found.");
    });
}

void start() {
    static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";  // none that look alike
    Info next{};
    snprintf(next.name, sizeof next.name, "SkyMap-%04X", (unsigned)(esp_random() & 0xFFFF));
    for (int i = 0; i < 10; i++) next.password[i] = letters[esp_random() % (sizeof letters - 1)];
    net::accessPoint(next.name, next.password);
    for (int i = 0; i < 100 && !net::accessPointUp(); i++) vTaskDelay(pdMS_TO_TICKS(100));
    gate.open(esp_random());
    strlcpy(next.pin, gate.pin, sizeof next.pin);
    if (net::accessPointUp()) strlcpy(next.ownIp, WiFi.softAPIP().toString().c_str(), sizeof next.ownIp);
    if (WiFi.status() == WL_CONNECTED) strlcpy(next.homeIp, WiFi.localIP().toString().c_str(), sizeof next.homeIp);
    token[0] = 0;
    usedAt = millis();
    next.running = true;
    portENTER_CRITICAL(&lock);
    shared = next;
    portEXIT_CRITICAL(&lock);
    server.begin();
    changes++;
}

void task(void*) {
    static const char* headers[] = {"Origin"};
    server.collectHeaders(headers, 1);
    routes();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(shared.running ? 5 : 200));
        if (again) {
            again = false;
            shared.closed = Closed::No;
        }
        if (!wanted) {
            if (shared.running) end(Closed::No);
            shared.closed = Closed::No;
        } else if (!shared.running && shared.closed == Closed::No) {
            start();
        } else if (shared.running) {
            server.handleClient();
            if (shared.running && millis() - usedAt > kIdleMs) end(Closed::Idle);
        }
    }
}

}  // namespace

void begin() { xTaskCreatePinnedToCore(task, "web", 8192, nullptr, 1, nullptr, 0); }
void want(bool open) { wanted = open; }
void restart() { again = true; }

Info info() {
    portENTER_CRITICAL(&lock);
    Info copy = shared;
    portEXIT_CRITICAL(&lock);
    return copy;
}

uint32_t revision() { return changes; }

void forgetTestData() {
    net::forget("skymap-test-net");
    Preferences prefs;
    if (prefs.begin("sky", false)) {
        prefs.remove("lat");
        prefs.remove("lon");
        prefs.end();
    }
}

}  // namespace web
