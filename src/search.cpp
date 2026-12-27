// Finding objects in the catalog, and the two ready-made lists.
#include <search.h>

#include <algorithm>

#include "app.h"
#include "sats.h"

namespace app {

int searchCatalog(const char* text, Selection* out, int max) {
    char query[32];
    sky::normalise(text, query, sizeof query);
    if (!*query || max <= 0) return 0;

    struct Hit {
        float score;  // match quality first, then brightness
        Selection what;
    };
    static Hit hits[64];
    int count = 0;
    auto offer = [&](int quality, float mag, Selection what) {
        if (quality < 0) return;
        float score = quality * 1000 + mag;
        int at = count;
        while (at > 0 && hits[at - 1].score > score) at--;
        if (at >= 64) return;
        for (int i = std::min(count, 63); i > at; i--) hits[i] = hits[i - 1];
        hits[at] = {score, what};
        count = std::min(count + 1, 64);
    };
    for (int i = 0; i < catalog.starCount; i++) {
        const Star& s = catalog.stars[i];
        if (s.name) offer(sky::matchName(query, catalog.names + s.name), s.mag, {Kind::Star, i});
    }
    for (int i = 0; i < catalog.deepCount; i++) {
        const Deep& d = catalog.deep[i];
        char messier[8] = "";
        if (d.messier) snprintf(messier, sizeof messier, "M%u", d.messier);
        int best = -1;
        for (const char* name : {(const char*)messier, (const char*)catalog.names + d.id, (const char*)catalog.names + d.name}) {
            int quality = sky::matchName(query, name);
            if (quality >= 0 && (best < 0 || quality < best)) best = quality;
        }
        offer(best, std::min(d.mag, 20.0f), {Kind::Deep, i});
    }
    for (int i = 0; i < sky::kBodies; i++)
        offer(sky::matchName(query, bodyName(i)), body(i).mag, {Kind::Body, i});
    for (int i = 0; i < sats::kCount; i++)
        if (sats::known(i)) offer(sky::matchName(query, sats::name(i)), 0, {Kind::Satellite, i});
    int n = std::min(count, max);
    for (int i = 0; i < n; i++) out[i] = hits[i].what;
    return n;
}

int brightUp(Selection* out, int max) {
    sky::Matrix m = horizonNow();
    int n = 0;
    for (int i = 0; i < sats::kCount && n < max; i++)  // a lit satellite overhead comes first
        if (sats::known(i) && sats::look(i).altitude > 10 && sats::look(i).sunlit) out[n++] = {Kind::Satellite, i};
    // The Moon and the planets you can see by eye come first. The Sun is left out.
    for (int i : {sky::kMoon, sky::kVenus, sky::kJupiter, sky::kMars, sky::kSaturn, sky::kMercury})
        if (n < max && (m * body(i).direction()).z > 0) out[n++] = {Kind::Body, i};
    for (int i = 0; i < catalog.starCount && n < max; i++) {  // already brightest first
        if (catalog.stars[i].name && (m * catalog.stars[i].v).z > 0) out[n++] = {Kind::Star, i};
    }
    return n;
}

int planetList(Selection* out, int max) {
    int n = 0;
    for (int i = 0; i < sky::kBodies && n < max; i++) out[n++] = {Kind::Body, i};
    return n;
}

int satelliteList(Selection* out, int max) {
    int n = 0;
    for (int i = 0; i < sats::kCount && n < max; i++)
        if (sats::known(i)) out[n++] = {Kind::Satellite, i};
    return n;
}

int messierList(Selection* out, int max) {
    int n = 0;
    for (int number = 1; number <= 110 && n < max; number++)
        for (int i = 0; i < catalog.deepCount; i++)
            if (catalog.deep[i].messier == number) {
                out[n++] = {Kind::Deep, i};
                break;
            }
    return n;
}

}  // namespace app
