// Matching typed text against catalog names. No Arduino dependency.
#pragma once
#include <ctype.h>
#include <stddef.h>
#include <string.h>

namespace sky {

// Lower case, letters and digits only, and no leading zeros in numbers: "NGC 0224" -> "ngc224".
inline void normalise(const char* in, char* out, size_t size) {
    size_t n = 0;
    bool inNumber = false;
    for (; *in && n + 1 < size; in++) {
        unsigned char c = *in;
        if (!isalnum(c)) continue;
        if (c == '0' && !inNumber && isdigit((unsigned char)in[1])) continue;
        inNumber = isdigit(c);
        out[n++] = tolower(c);
    }
    out[n] = 0;
}

// 0 the whole name, 1 its start, 2 somewhere inside (three letters or more), -1 no match.
// `query` must already be normalised.
inline int matchName(const char* query, const char* name) {
    if (!*query || !*name) return -1;
    char plain[64];
    normalise(name, plain, sizeof plain);
    const char* found = strstr(plain, query);
    if (!found) return -1;
    if (found == plain) return strlen(plain) == strlen(query) ? 0 : 1;
    return strlen(query) >= 3 ? 2 : -1;
}

}  // namespace sky
