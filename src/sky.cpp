// The star map. Only what moved is erased and redrawn, straight into the panel: repainting
// the whole frame costs 80 ms. It draws between the status bar and the dock.
#include "app.h"
#include "sats.h"

namespace app {

using sky::Vec;

namespace {

struct Line {
    int16_t x0, y0, x1, y1;
    bool shown;
};
struct Dot {
    int16_t x, y;
    int8_t radius;  // 0 = not drawn
    bool labelled;
};
struct Text {
    int16_t x, y;
    bool shown;
};

constexpr int kRings = 2 * 72, kGrid = kRings + 8 * 16, kHorizon = 72;
constexpr int kMaxStars = 9000, kMaxDeep = 160, kMaxLines = 1000;

Line* lineMemory;   // constellations, then grid, then horizon
Dot* starMemory;
Dot* deepMemory;
int16_t deepShown[kMaxDeep];  // catalog index of each drawn deep-sky object
int deepCount;
Vec gridWorld[kGrid][2];
Text marks[4 + 9];
int arrow[6];
bool arrowShown;
float scale;
int right = kW;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    if (settings.night) return M5.Display.color565(max(r, max(g, b)), 0, 0);
    return M5.Display.color565(r, g, b);
}

bool project(Vec s, int16_t& x, int16_t& y) {
    if (s.z < 0.2f) return false;
    float k = scale / (1 + s.z);
    float px = kW / 2 + s.x * k, py = kH / 2 - s.y * k;
    if (px < -200 || px > kW + 200 || py < -200 || py > kH + 200) return false;
    x = lroundf(px), y = lroundf(py);
    return true;
}

bool inside(int x, int y) { return x > -8 && x < right + 8 && y > kBarH - 8 && y < kH - kDockH + 8; }

void line(Line& old, bool visible, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
    auto& d = M5.Display;
    if (old.shown && (!visible || x0 != old.x0 || y0 != old.y0 || x1 != old.x1 || y1 != old.y1))
        d.drawLine(old.x0, old.y0, old.x1, old.y1, TFT_BLACK);
    if (visible) d.drawLine(x0, y0, x1, y1, color);
    old = {x0, y0, x1, y1, visible};
}

void text(Text& old, bool visible, int16_t x, int16_t y, const char* words, uint16_t color) {
    auto& d = M5.Display;
    if (old.shown && (!visible || x != old.x || y != old.y)) {
        d.setTextColor(TFT_BLACK);
        d.drawString(words, old.x, old.y);
    }
    if (visible) {
        d.setTextColor(color);
        d.drawString(words, x, y);
    }
    old = {x, y, visible};
}

Dot bodyDots[sky::kBodies];

// The Moon with its lit side turned towards the Sun. (sx, sy) points that way on screen.
void moonDisc(int x, int y, int r, float lit, float sx, float sy) {
    auto& d = M5.Display;
    uint16_t bright = rgb(240, 240, 225), dark = rgb(52, 56, 70);
    float c = 2 * lit - 1;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy > r * r) continue;
            float u = dx * sx + dy * sy, v = dy * sx - dx * sy;
            d.drawPixel(x + dx, y + dy, u >= -c * sqrtf(max(0.0f, r * r - v * v)) ? bright : dark);
        }
}

Vec direction(float az, float alt) {
    float a = az * sky::kRad, h = alt * sky::kRad;
    return {sinf(a) * cosf(h), cosf(a) * cosf(h), sinf(h)};
}

bool allocate() {
    if (lineMemory) return true;
    lineMemory = (Line*)heap_caps_calloc(kMaxLines + kGrid + kHorizon, sizeof(Line), MALLOC_CAP_SPIRAM);
    starMemory = (Dot*)heap_caps_calloc(kMaxStars, sizeof(Dot), MALLOC_CAP_SPIRAM);
    deepMemory = (Dot*)heap_caps_calloc(kMaxDeep, sizeof(Dot), MALLOC_CAP_SPIRAM);
    for (int i = 0; i < 72; i++)
        for (int ring = 0; ring < 2; ring++) {
            gridWorld[ring * 72 + i][0] = direction(i * 5, 30 * (ring + 1));
            gridWorld[ring * 72 + i][1] = direction(i * 5 + 5, 30 * (ring + 1));
        }
    for (int spoke = 0; spoke < 8; spoke++)
        for (int i = 0; i < 16; i++) {
            gridWorld[kRings + spoke * 16 + i][0] = direction(spoke * 45, i * 5);
            gridWorld[kRings + spoke * 16 + i][1] = direction(spoke * 45, i * 5 + 5);
        }
    return lineMemory && starMemory && deepMemory;
}

struct View {
    sky::Matrix cam, world;  // equatorial and east-north-up to camera
};
View viewOf(const Camera& c) {
    sky::Matrix m = horizonNow();
    auto back = [&](Vec w) { return m.a * w.x + m.b * w.y + m.c * w.z; };  // world row to equatorial
    return {{back(c.r), back(c.u), back(c.f)}, {c.r, c.u, c.f}};
}
View lastView;

}  // namespace

Camera camera() {
    Camera c;
    if (state.follow) {
        sky::Attitude att = attitude();
        if (!state.learnedUp && (fabsf(att.up.x) > 0.8f || fabsf(att.up.y) > 0.8f)) {
            state.screenUp = fabsf(att.up.x) > fabsf(att.up.y) ? Vec{att.up.x > 0 ? 1.f : -1.f, 0, 0}
                                                               : Vec{0, att.up.y > 0 ? 1.f : -1.f, 0};
            state.learnedUp = true;
        }
        const Vec outOfScreen{0, 0, -1};  // lying face up, the accelerometer reads z = -1
        auto world = [&](Vec sensor) { return sky::turnAz(att.toWorld(sensor), state.yaw); };
        c.r = world(cross(state.screenUp, outOfScreen));
        c.u = world(state.screenUp);
        c.f = world(outOfScreen * -1);
        sky::azAlt(c.f, state.viewAz, state.viewAlt);  // so Follow off starts from here
    } else {
        c.f = direction(state.viewAz, state.viewAlt);
        c.r = direction(state.viewAz + 90, 0);
        c.u = cross(c.r, c.f);
    }
    return c;
}

void drawSky(const Camera& camera, bool cleared) {
    if (!allocate()) return;
    auto& d = M5.Display;
    right = state.selected.kind != Kind::None ? kSheetX : kW;
    if (cleared) {
        memset(lineMemory, 0, (kMaxLines + kGrid + kHorizon) * sizeof(Line));
        memset(starMemory, 0, kMaxStars * sizeof(Dot));
        memset(deepMemory, 0, kMaxDeep * sizeof(Dot));
        memset(marks, 0, sizeof marks);
        deepCount = 0;
        arrowShown = false;
    }
    scale = kW / (2 * tanf(state.fov * sky::kRad / 4));
    View view = viewOf(camera);
    lastView = view;

    d.startWrite();
    d.setClipRect(0, kBarH, right, kH - kBarH - kDockH);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(textdatum_t::top_left);

    auto segment = [&](Line& old, bool on, const sky::Matrix& m, Vec a, Vec b, uint16_t color) {
        int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool visible = on && project(m * a, x0, y0) && project(m * b, x1, y1);
        line(old, visible, x0, y0, x1, y1, color);
    };
    uint16_t gridColor = rgb(44, 58, 66), lineColor = rgb(58, 80, 130), rim = rgb(70, 150, 100);
    for (int i = 0; i < kGrid; i++)
        segment(lineMemory[kMaxLines + i], settings.grid, view.world, gridWorld[i][0], gridWorld[i][1], gridColor);
    for (int i = 0; i < min(catalog.lineCount, kMaxLines); i++)
        segment(lineMemory[i], settings.lines, view.cam, catalog.lines[i].a, catalog.lines[i].b, lineColor);
    for (int i = 0; i < kHorizon; i++)
        segment(lineMemory[kMaxLines + kGrid + i], true, view.world, direction(i * 5, 0), direction(i * 5 + 5, 0), rim);

    const char* letters[4] = {"N", "E", "S", "W"};
    for (int i = 0; i < 4; i++) {
        int16_t x = 0, y = 0;
        bool visible = project(view.world * direction(i * 90, 0), x, y);
        text(marks[i], visible, x - 8, y + 8, letters[i], rim);
    }
    for (int i = 0; i < 9; i++) {  // "30" and "60" on the cardinal spokes, and overhead
        float alt = i < 4 ? 30 : i < 8 ? 60 : 90;
        int16_t x = 0, y = 0;
        bool visible = settings.grid && project(view.world * direction(i * 90, alt), x, y);
        text(marks[4 + i], visible, x + 6, y - 12, i < 4 ? "30" : i < 8 ? "60" : "+", rgb(110, 140, 150));
    }

    // Deep sky: Messier objects always, others when zoomed in.
    for (int i = 0; i < deepCount; i++) {
        Dot& old = deepMemory[i];
        d.drawEllipse(old.x, old.y, 13, 8, TFT_BLACK);
        if (old.labelled) {
            char name[24];
            d.setTextColor(TFT_BLACK);
            d.drawString(objectName({Kind::Deep, deepShown[i]}, name, sizeof name), old.x + 18, old.y - 12);
        }
    }
    deepCount = 0;
    for (int i = 0; settings.deepSky && i < catalog.deepCount && deepCount < kMaxDeep; i++) {
        const Deep& o = catalog.deep[i];
        if (!o.messier && !(state.fov < 45 && o.mag < 10)) continue;
        int16_t x = 0, y = 0;
        if (!project(view.cam * o.v, x, y) || !inside(x, y)) continue;
        uint16_t pink = rgb(255, 150, 210);
        d.drawEllipse(x, y, 13, 8, pink);
        bool labelled = o.messier && (o.mag < 6.5f || state.fov < 60);
        if (labelled) {
            char name[24];
            d.setTextColor(pink);
            d.drawString(objectName({Kind::Deep, i}, name, sizeof name), x + 18, y - 12);
        }
        deepShown[deepCount] = i;
        deepMemory[deepCount++] = {x, y, 1, labelled};
    }

    for (int i = 0; i < min(catalog.starCount, kMaxStars); i++) {
        const Star& s = catalog.stars[i];
        if (s.mag > settings.magLimit) break;  // brightest first
        Dot& old = starMemory[i];
        int16_t x = 0, y = 0;
        bool visible = project(view.cam * s.v, x, y) && inside(x, y);
        int8_t radius = !visible ? 0 : s.mag < 1.5f ? 6 : s.mag < 3 ? 4 : s.mag < 4.5f ? 2 : 1;
        bool moved = x != old.x || y != old.y || !visible;
        if (old.radius && moved) d.fillCircle(old.x, old.y, old.radius, TFT_BLACK);
        if (old.labelled && moved) {
            d.setTextColor(TFT_BLACK);
            d.drawString(catalog.names + s.name, old.x + 10, old.y - 26);
            old.labelled = false;
        }
        if (visible) {
            float level = constrain((6.5f - s.mag) / 4.0f, 0.35f, 1.0f);
            uint8_t r = s.bv < 0 ? 175 : s.bv < 0.6f ? 240 : 255;
            uint8_t g = s.bv < 0 ? 200 : s.bv < 0.6f ? 244 : s.bv < 1.2f ? 232 : 192;
            uint8_t b = s.bv < 0.6f ? 255 : s.bv < 1.2f ? 185 : 140;
            d.fillCircle(x, y, radius, rgb(r * level, g * level, b * level));
            if (s.name && s.mag < (state.fov < 50 ? 4.0f : 1.6f)) {
                d.setTextColor(rgb(170, 185, 220));
                d.drawString(catalog.names + s.name, x + 10, y - 26);
                old.labelled = true;
            }
        }
        old.x = x, old.y = y, old.radius = radius;
    }

    // Sun, Moon and planets: discs that are always named.
    for (int i = 0; i < sky::kBodies; i++) {
        static const uint8_t colors[sky::kBodies][3] = {{255, 220, 60},  {240, 240, 225}, {190, 180, 170},
                                                        {255, 250, 210}, {255, 120, 80},  {240, 205, 160},
                                                        {225, 200, 120}, {150, 225, 230}, {120, 150, 255}};
        Dot& old = bodyDots[i];
        if (cleared) old = {};
        int16_t x = 0, y = 0;
        Vec toward = view.cam * body(i).direction();
        bool visible = project(toward, x, y) && inside(x, y);
        int8_t radius = !visible ? 0 : i <= sky::kMoon ? 15 : i == sky::kVenus || i == sky::kJupiter ? 9 : 7;
        if (old.radius && (x != old.x || y != old.y || !visible)) {
            d.fillCircle(old.x, old.y, old.radius, TFT_BLACK);
            d.setTextColor(TFT_BLACK);
            d.drawString(bodyName(i), old.x + 18, old.y - 26);
        }
        if (visible) {
            uint16_t color = rgb(colors[i][0], colors[i][1], colors[i][2]);
            if (i == sky::kMoon) {
                Vec sun = view.cam * body(sky::kSun).direction();
                Vec t = sun - toward * dot(sun, toward);  // towards the Sun, across the sky
                float n = hypotf(t.x, t.y);
                moonDisc(x, y, radius, body(i).lit, n > 1e-4f ? t.x / n : 1, n > 1e-4f ? -t.y / n : 0);
            } else {
                d.fillCircle(x, y, radius, color);
            }
            d.setTextColor(color);
            d.drawString(bodyName(i), x + 18, y - 26);
        }
        old = {x, y, radius, visible};
    }

    // Satellites above the horizon: diamonds, grey while in the Earth's shadow.
    static Dot satelliteDots[sats::kCount];
    for (int i = 0; i < sats::kCount; i++) {
        Dot& old = satelliteDots[i];
        if (cleared) old = {};
        int16_t x = 0, y = 0;
        bool visible = sats::known(i) && sats::look(i).altitude > 0 && project(view.cam * sats::direction(i), x, y) &&
                       inside(x, y);
        if (old.radius && (x != old.x || y != old.y || !visible)) {
            d.fillRect(old.x - 9, old.y - 9, 19, 19, TFT_BLACK);
            d.setTextColor(TFT_BLACK);
            d.drawString(sats::name(i), old.x + 14, old.y + 4);
        }
        if (visible) {
            uint16_t color = sats::look(i).sunlit ? rgb(120, 255, 190) : rgb(120, 130, 140);
            d.fillTriangle(x - 8, y, x + 8, y, x, y - 8, color);
            d.fillTriangle(x - 8, y, x + 8, y, x, y + 8, color);
            d.setTextColor(color);
            d.drawString(sats::name(i), x + 14, y + 4);
        }
        old = {x, y, (int8_t)visible, visible};
    }

    // Ring around the selected object, centre mark, and the arrow while guiding.
    static Dot ring;
    if (cleared) ring = {};
    if (ring.radius) d.drawCircle(ring.x, ring.y, 18, TFT_BLACK);
    Vec v;
    float ra, dec, mag;
    int16_t x = 0, y = 0;
    ring = {};
    if (objectData(state.selected.kind != Kind::None ? state.selected : state.guide, v, ra, dec, mag) &&
        project(view.cam * v, x, y)) {
        d.drawCircle(x, y, 18, rgb(140, 210, 255));
        ring = {x, y, 1, false};
    }
    // Crosshair with an open centre, so it does not hide what it points at.
    uint16_t cross = rgb(200, 210, 235);
    for (int sign = -1; sign <= 1; sign += 2) {
        d.drawFastHLine(kW / 2 + (sign < 0 ? -18 : 7), kH / 2, 12, cross);
        d.drawFastVLine(kW / 2, kH / 2 + (sign < 0 ? -18 : 7), 12, cross);
    }

    if (arrowShown) d.fillTriangle(arrow[0], arrow[1], arrow[2], arrow[3], arrow[4], arrow[5], TFT_BLACK);
    arrowShown = false;
    if (objectData(state.guide, v, ra, dec, mag)) {
        Vec c = view.cam * v;
        if (c.z < cosf(1.5f * sky::kRad)) {
            float a = atan2f(c.y, c.x), cs = cosf(a), sn = sinf(a);
            auto at = [&](float along, float across, int i) {
                arrow[i] = kW / 2 + along * cs + across * sn;
                arrow[i + 1] = kH / 2 - (along * sn - across * cs);
            };
            at(160, 0, 0);
            at(80, 34, 2);
            at(80, -34, 4);
            d.fillTriangle(arrow[0], arrow[1], arrow[2], arrow[3], arrow[4], arrow[5], rgb(255, 198, 92));
            arrowShown = true;
        }
    }
    d.clearClipRect();
    d.endWrite();
}

// The object nearest the finger; brightness only breaks near ties. Tapping the same spot
// again steps through the others there.
bool pickObject(int x, int y, Selection& out) {
    constexpr int kMax = 6;
    struct Candidate {
        float score;
        Selection what;
    } found[kMax];
    int count = 0;
    auto offer = [&](Kind kind, int index, Vec v, float mag) {
        int16_t px = 0, py = 0;
        if (!project(lastView.cam * v, px, py) || !inside(px, py)) return;
        float distance = hypotf(px - x, py - y);
        if (distance > 40) return;
        float score = distance + constrain(mag, 0.0f, 7.0f) * 2;  // at most 14 pixels of bias
        int at = count;
        while (at > 0 && found[at - 1].score > score) at--;
        if (at >= kMax) return;
        for (int i = min(count, kMax - 1); i > at; i--) found[i] = found[i - 1];
        found[at] = {score, {kind, index}};
        count = min(count + 1, kMax);
    };
    for (int i = 0; i < catalog.starCount; i++) {
        if (catalog.stars[i].mag > settings.magLimit) break;
        offer(Kind::Star, i, catalog.stars[i].v, catalog.stars[i].mag);
    }
    for (int i = 0; i < deepCount; i++) offer(Kind::Deep, deepShown[i], catalog.deep[deepShown[i]].v, 4);
    for (int i = 0; i < sky::kBodies; i++) offer(Kind::Body, i, body(i).direction(), 0);
    for (int i = 0; i < sats::kCount; i++)
        if (sats::known(i) && sats::look(i).altitude > 0) offer(Kind::Satellite, i, sats::direction(i), 0);
    if (!count) return false;

    static int lastX = -1000, lastY = -1000;
    int pick = 0;
    if (abs(x - lastX) < 24 && abs(y - lastY) < 24)
        for (int i = 0; i < count; i++)
            if (found[i].what.kind == state.selected.kind && found[i].what.index == state.selected.index)
                pick = (i + 1) % count;
    lastX = x, lastY = y;
    out = found[pick].what;
    return true;
}

}  // namespace app
