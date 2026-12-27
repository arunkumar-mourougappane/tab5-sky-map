// The list of star files a release offers (catalog/manifest.json). No Arduino dependency.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace starfiles {

constexpr int kFiles = 4;
constexpr int kFormat = 1;
constexpr uint32_t kLargest = 4u << 20;
// Only these are ever written: nothing from the download is used as a path.
constexpr const char* kNames[kFiles] = {"stars.bin", "dso.bin", "lines.bin", "names.bin"};

struct Entry {
    uint32_t bytes;
    char sha256[65];
};

// The text after "key": at or after `from`, staying before `end`.
inline const char* valueOf(const char* from, const char* end, const char* key) {
    const char* p = strstr(from, key);
    if (!p || p >= end) return nullptr;
    p += strlen(key);
    while (*p == ' ' || *p == ':') p++;
    return p;
}

// False unless the format is ours and every file has a sound size and checksum.
inline bool parseManifest(const char* text, Entry (&out)[kFiles]) {
    const char* all = text + strlen(text);
    const char* format = valueOf(text, all, "\"format\"");
    if (!format || atoi(format) != kFormat) return false;
    for (int i = 0; i < kFiles; i++) {
        char quoted[16] = "\"";
        strcat(strcat(quoted, kNames[i]), "\"");
        const char* at = strstr(text, quoted);
        const char* end = at ? strchr(at, '}') : nullptr;
        if (!end) return false;
        const char* bytes = valueOf(at, end, "\"bytes\"");
        const char* sha = valueOf(at, end, "\"sha256\"");
        if (!bytes || !sha || *sha != '"') return false;
        unsigned long n = strtoul(bytes, nullptr, 10);
        if (n < 16 || n > kLargest) return false;
        out[i].bytes = n;
        sha++;
        for (int c = 0; c < 64; c++) {
            if (!isxdigit((unsigned char)sha[c])) return false;
            out[i].sha256[c] = tolower((unsigned char)sha[c]);
        }
        if (sha[64] != '"') return false;
        out[i].sha256[64] = 0;
    }
    return true;
}

}  // namespace starfiles
