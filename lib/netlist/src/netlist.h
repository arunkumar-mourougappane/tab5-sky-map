// The saved Wi-Fi list. No Arduino dependency.
#pragma once
#include <stdint.h>
#include <string.h>

namespace net {

struct Network {
    char ssid[33];
    char password[64];  // empty for an open network
};

constexpr int kMaxSaved = 16;

struct SavedList {
    Network items[kMaxSaved];
    int count = 0;

    int find(const char* ssid) const {
        for (int i = 0; i < count; i++)
            if (!strcmp(items[i].ssid, ssid)) return i;
        return -1;
    }

    // Adds or updates. False if the name is empty or too long, or the list is full.
    bool put(const char* ssid, const char* password) {
        if (!*ssid || strlen(ssid) > 32 || strlen(password) > 63) return false;
        int i = find(ssid);
        if (i < 0) {
            if (count >= kMaxSaved) return false;
            i = count++;
        }
        memset(&items[i], 0, sizeof items[i]);
        strcpy(items[i].ssid, ssid);
        strcpy(items[i].password, password);
        return true;
    }

    void remove(const char* ssid) {
        int i = find(ssid);
        if (i < 0) return;
        for (; i + 1 < count; i++) items[i] = items[i + 1];
        memset(&items[--count], 0, sizeof items[0]);
    }
};

// FNV-1a over a string and its terminator, so "ab","c" differs from "a","bc".
inline uint32_t hashText(uint32_t hash, const char* text) {
    do hash = (hash ^ (uint8_t)*text) * 16777619u;
    while (*text++);
    return hash;
}

}  // namespace net
