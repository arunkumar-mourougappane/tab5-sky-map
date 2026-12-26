// Wi-Fi. One task owns the radio; the screens ask it for things and read a copy of its state.
#pragma once
#include <netlist.h>

namespace net {

struct Found {
    char ssid[33];
    int8_t strength;  // 1 weak .. 3 strong
    bool open;
};
constexpr int kMaxFound = 24;

enum class Event { None, Joining, Joined, WrongPassword, NotInRange, Full };

struct Snapshot {
    SavedList saved;
    Found found[kMaxFound];
    int foundCount;
    bool scanning, scanned;
    char connected[33];  // empty when not connected
    int8_t strength;     // of the connection; 0 when not connected
    Event event;         // what last happened, about `subject`
    char subject[33];
};

void start();
uint32_t revision();  // changes whenever the snapshot does
void read(Snapshot& out);
int strength();
void scan();
void join(const char* ssid, const char* password);  // nullptr: use the saved password
void forget(const char* ssid);
bool add(const char* ssid, const char* password);  // saves without joining; false if full or invalid
// The tablet's own network, for phone setup. Saved networks are not retried while it is up.
void accessPoint(const char* name, const char* password);  // nullptr name turns it off
bool accessPointUp();

}  // namespace net
