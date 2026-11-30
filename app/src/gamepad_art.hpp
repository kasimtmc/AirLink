#pragma once

// The phone gamepad's background: a graffiti painted in a game's colours (its cover's, from the
// computer), as custom controller skins are. Five kinds, chosen by the game (the same game always
// gets the same painting): flames, waves, brush strokes, splashes, neon. Mostly on the grips, as a
// controller is painted, so the middle (the touchpad, the sticks) stays calm.

#include <kompoz/kompoz.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace airlink {

// What the computer says about the game played there (gamepad.theme): its Steam id (0: none
// known), its name, its cover's colours (0xRRGGBB, the most vivid first).
struct GameTheme {
    int64_t app = 0;
    std::string name;
    std::vector<uint32_t> colors;
    // What the painting takes from the cover without showing it: the mean colour of 8 × 5 cells
    // (row by row), and its mood (warm −1…1, saturation and contrast 0–1, its lines' angle).
    std::vector<uint32_t> grid;
    float warm = 0, sat = 0, contrast = 0, angle = 45;
    bool mood = false;
    int64_t seed = 0;  // (no game: one for this gamepad session)
    bool operator==(const GameTheme&) const = default;
};

struct ArtStroke {
    kompoz::Path path;
    kompoz::Color color;
    float alpha = 1;
    kompoz::DrawStyle style;
};

namespace art {

struct Random {
    uint64_t state;
    uint64_t next() {
        uint64_t z = (state += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    float unit() { return float(next() >> 40) / float(1ull << 24); }
    float between(float a, float b) { return a + (b - a) * unit(); }
};

// Colours for a game without a cover: a few ready palettes.
inline std::vector<uint32_t> presetPalette(uint64_t pick) {
    static const std::vector<std::vector<uint32_t>> palettes = {
        {0xFF6B35, 0xF7C548, 0xD7263D, 0x1B998B},  // fire
        {0x2E86DE, 0x54A0FF, 0xC8D6E5, 0x1B4F72},  // ocean
        {0xF368E0, 0x7D5FFF, 0x18DCFF, 0x3D3D3D},  // neon
        {0xD4AF37, 0xF5E6C8, 0x8C6D1F, 0x2C2C2C},  // gold ink
        {0x10AC84, 0x1DD1A1, 0xFECA57, 0x222F3E},  // jungle
        {0xEE5253, 0xFF9FF3, 0x5F27CD, 0x341F97},  // sunset
        {0x48DBFB, 0xFFFFFF, 0x0ABDE3, 0x2E4053},  // ice
        {0xFF9F43, 0x576574, 0xFECA57, 0x1E272E},  // street
    };
    return palettes[pick % palettes.size()];
}

inline kompoz::Color rgb(uint32_t c, float darken = 0) {
    auto ch = [&](int shift) { return float((c >> shift) & 0xFF) / 255.f * (1 - darken); };
    return kompoz::Color(ch(16), ch(8), ch(0), 1.f);
}

// The cover's colour about where (x, y) is on a w × h surface (its 8 × 5 cells), or `fallback`.
inline uint32_t gridAt(const std::vector<uint32_t>& grid, float x, float y, float w, float h, uint32_t fallback) {
    if (grid.size() != 40 || w <= 0 || h <= 0) return fallback;
    int cx = std::clamp(int(x / w * 8), 0, 7), cy = std::clamp(int(y / h * 5), 0, 4);
    return grid[size_t(cy * 8 + cx)];
}

// A colour made livelier (the grid's means are dull): towards its own saturation's full.
inline uint32_t livelier(uint32_t c) {
    float r = float((c >> 16) & 0xFF), g = float((c >> 8) & 0xFF), b = float(c & 0xFF);
    float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    if (mx - mn < 8) return c;
    auto f = [&](float v) { return uint32_t(std::clamp(mn * 0.6f + (v - mn) * 1.5f + 30, 0.f, 255.f)); };
    return (f(r) << 16) | (f(g) << 8) | f(b);
}

inline void rect(kompoz::Path& p, float x0, float y0, float x1, float y1) {
    p.moveTo(x0, y0);
    p.lineTo(x1, y0);
    p.lineTo(x1, y1);
    p.lineTo(x0, y1);
    p.close();
}

// A flame tongue standing on y = base, from x0 to x1, its tip at (tx, ty).
inline kompoz::Path flame(float x0, float x1, float base, float tx, float ty, float bend) {
    kompoz::Path p;
    p.moveTo(x0, base);
    p.cubicTo(x0 - bend, base - (base - ty) * 0.45f, tx - bend * 1.4f, ty + (base - ty) * 0.35f, tx, ty);
    p.cubicTo(tx + bend * 0.6f, ty + (base - ty) * 0.4f, x1 + bend, base - (base - ty) * 0.3f, x1, base);
    p.close();
    return p;
}

// A soft blob around (cx, cy), radius r, its edge wandering.
inline kompoz::Path blob(Random& rnd, float cx, float cy, float r) {
    const int n = 9;
    float xs[n], ys[n];
    for (int i = 0; i < n; ++i) {
        float a = float(i) / n * 6.2831853f, rr = r * rnd.between(0.7f, 1.25f);
        xs[i] = cx + std::cos(a) * rr;
        ys[i] = cy + std::sin(a) * rr;
    }
    kompoz::Path p;
    p.moveTo((xs[0] + xs[n - 1]) / 2, (ys[0] + ys[n - 1]) / 2);
    for (int i = 0; i < n; ++i) {
        int j = (i + 1) % n;
        p.quadraticTo(xs[i], ys[i], (xs[i] + xs[j]) / 2, (ys[i] + ys[j]) / 2);
    }
    p.close();
    return p;
}

inline kompoz::Path circle(float cx, float cy, float r) {
    kompoz::Path p;
    p.addOval(kompoz::Rect{cx - r, cy - r, 2 * r, 2 * r});
    return p;
}

}  // namespace art

// Which painting a game gets (0 flames, 1 waves, 2 brush strokes, 3 splashes, 4 neon).
inline int artKind(uint64_t seed) { return int((seed >> 11) % 5); }

// ...as its cover feels: dark and sharp → neon, warm and vivid → flames, cold → waves, vivid and
// busy → splashes, calm → brush strokes; a cover between them gets its own pick.
inline int artKind(const GameTheme& t, uint64_t seed) {
    if (!t.mood) return artKind(seed);
    float lum = 0;
    for (uint32_t c : t.grid) lum += (0.299f * float((c >> 16) & 0xFF) + 0.587f * float((c >> 8) & 0xFF) + 0.114f * float(c & 0xFF)) / 255.f;
    if (!t.grid.empty()) lum /= float(t.grid.size());
    if (lum < 0.3f && t.contrast > 0.35f) return 4;
    if (t.warm > 0.12f && t.sat > 0.4f) return 0;
    if (t.warm < -0.08f) return 1;
    if (t.sat > 0.45f) return 3;
    if (t.sat < 0.28f) return 2;
    return artKind(seed);
}

// The painting for a gamepad surface this size.
inline std::vector<ArtStroke> gamepadArt(const GameTheme& theme, float w, float h) {
    using namespace art;
    static std::map<std::tuple<int64_t, int64_t, size_t, int, int>, std::vector<ArtStroke>> made;
    auto bytes = [](const std::vector<uint32_t>& v) { return std::string(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(uint32_t)); };
    auto key = std::make_tuple(theme.app, theme.seed, std::hash<std::string>{}(bytes(theme.colors) + bytes(theme.grid) + std::to_string(theme.angle)),
                               int(w), int(h));
    if (auto it = made.find(key); it != made.end()) return it->second;
    if (made.size() > 8) made.clear();

    uint64_t seed = uint64_t(theme.app != 0 ? theme.app : theme.seed) * 2654435761ull + 17;
    Random rnd{seed};
    std::vector<uint32_t> c = theme.colors.empty() ? presetPalette(rnd.next()) : theme.colors;
    while (c.size() < 3) c.push_back(c.empty() ? 0x7D5FFF : c.back() ^ 0x404040);
    std::vector<ArtStroke> out;
    auto fill = [&](kompoz::Path p, uint32_t color, float alpha, float darken = 0) {
        out.push_back(ArtStroke{std::move(p), rgb(color, darken), alpha, kompoz::Fill});
    };
    auto line = [&](kompoz::Path p, uint32_t color, float alpha, float width) {
        out.push_back(ArtStroke{std::move(p), rgb(color), alpha, kompoz::Stroke(width, 4, kompoz::StrokeCap::Round, kompoz::StrokeJoin::Round)});
    };
    // The ground: the palette's first colour, deep, and a wash of the second over the bottom.
    {
        kompoz::Path p;
        rect(p, 0, 0, w, h);
        fill(std::move(p), c[0], 1, 0.84f);
        kompoz::Path wash;
        wash.moveTo(0, h * 0.55f);
        wash.cubicTo(w * 0.3f, h * 0.45f, w * 0.7f, h * 0.7f, w, h * 0.5f);
        wash.lineTo(w, h);
        wash.lineTo(0, h);
        wash.close();
        fill(std::move(wash), c[1], 1, 0.8f);
    }
    int kind = artKind(theme, seed);
    // Each shape takes the cover's colour where it is (made livelier), else the palette's.
    auto at = [&](float x, float y, int i) {
        uint32_t fallback = c[size_t(i) % c.size()];
        return theme.grid.size() == 40 && rnd.unit() < 0.75f ? livelier(gridAt(theme.grid, x, y, w, h, fallback)) : fallback;
    };
    // The cover's lines' direction, for the strokes (radians; 0 across, down positive).
    float lean = (theme.mood ? theme.angle : 60.f) * 3.14159265f / 180.f;
    auto color = [&](int i) { return c[size_t(i) % c.size()]; };
    switch (kind) {
        case 0: {  // flames up the grips
            for (int side = 0; side < 2; ++side) {
                for (int layer = 0; layer < 3; ++layer) {
                    int tongues = 6 + int(rnd.next() % 4);
                    float span = w * 0.4f;
                    for (int i = 0; i < tongues; ++i) {
                        float x0 = (side == 0 ? -w * 0.04f : w - span) + span * float(i) / tongues;
                        float x1 = x0 + span / tongues * rnd.between(1.2f, 1.8f);
                        float tx = (x0 + x1) / 2 + rnd.between(-20, 20) + (side == 0 ? 18.f : -18.f);
                        float ty = h * rnd.between(0.02f, 0.4f) + layer * h * 0.14f;
                        fill(flame(x0, x1, h + 6, tx, ty, rnd.between(10, 26) * (side == 0 ? 1 : -1)), at(tx, ty, layer), 0.85f - layer * 0.1f);
                    }
                }
            }
            break;
        }
        case 1: {  // waves breaking over the grips
            for (int side = 0; side < 2; ++side) {
                for (int band = 0; band < 5; ++band) {
                    float y = h * (0.25f + band * 0.16f) + rnd.between(-10, 10), amp = rnd.between(14, 30);
                    kompoz::Path p;
                    float x0 = side == 0 ? -10.f : w + 10, x1 = side == 0 ? w * 0.42f : w * 0.58f, dir = side == 0 ? 1.f : -1.f;
                    p.moveTo(x0, h + 10);
                    p.lineTo(x0, y);
                    float seg = (x1 - x0) / 3;
                    for (int k = 0; k < 3; ++k) {
                        float sx = x0 + seg * k;
                        p.cubicTo(sx + seg * 0.3f, y - amp, sx + seg * 0.7f, y + amp, sx + seg, y - amp * 0.3f);
                    }
                    // the crest rolling over, round
                    p.cubicTo(x1 + dir * 34, y - amp * 1.6f, x1 + dir * 46, y + amp * 0.6f, x1 + dir * 12, y + amp * 1.2f);
                    p.lineTo(x1 + dir * 12, h + 10);
                    p.close();
                    fill(std::move(p), at(x1, y, band), 0.8f, band % 2 ? 0.25f : 0);
                    for (int f = 0; f < 6; ++f)
                        fill(circle(x1 - dir * rnd.between(0, 60), y - amp * rnd.between(0.6f, 2.4f), rnd.between(2, 6)), 0xFFFFFF, 0.8f);
                }
            }
            break;
        }
        case 2: {  // brush strokes across the grips
            for (int i = 0; i < 14; ++i) {
                bool left = i % 2 == 0;
                float cx = left ? w * rnd.between(0.0f, 0.34f) : w * rnd.between(0.66f, 1.0f);
                // along the cover's lines, bending a little
                float cy = h * rnd.between(0.1f, 0.9f), len = rnd.between(120, 260), a = lean + rnd.between(-0.5f, 0.5f);
                float dx = std::cos(a) * len / 2, dy = std::sin(a) * len / 2, bend = rnd.between(-60, 60);
                kompoz::Path p;
                p.moveTo(cx - dx, cy - dy);
                p.cubicTo(cx - dx / 3 - dy / len * bend, cy - dy / 3 + dx / len * bend, cx + dx / 3 + dy / len * bend, cy + dy / 3 - dx / len * bend,
                          cx + dx, cy + dy);
                line(std::move(p), at(cx, cy, i), rnd.between(0.55f, 0.9f), rnd.between(26, 84));
            }
            for (int i = 0; i < 14; ++i) {
                float x = rnd.unit() < 0.5f ? w * rnd.between(0, 0.32f) : w * rnd.between(0.68f, 1);
                fill(circle(x, h * rnd.unit(), rnd.between(2, 7)), color(i), 0.7f);
            }
            break;
        }
        case 3: {  // paint splashed on
            for (int i = 0; i < 16; ++i) {
                float x = i % 2 == 0 ? w * rnd.between(-0.02f, 0.34f) : w * rnd.between(0.66f, 1.02f);
                float y = h * rnd.between(0.0f, 1.05f), r = rnd.between(34, 96);
                uint32_t col = at(x, y, i);
                fill(blob(rnd, x, y, r), col, rnd.between(0.6f, 0.9f));
                for (int d = 0; d < 7; ++d) {
                    float a = rnd.between(0, 6.28f), dist = r * rnd.between(1.2f, 2.2f);
                    fill(circle(x + std::cos(a) * dist, y + std::sin(a) * dist, rnd.between(2, 8)), col, 0.85f);
                }
            }
            break;
        }
        default: {  // neon lines, each with its glow
            for (int i = 0; i < 14; ++i) {
                bool left = i % 2 == 0;
                kompoz::Path p;
                float x = left ? w * rnd.between(0.0f, 0.12f) : w * rnd.between(0.88f, 1.0f), y = h * rnd.between(0, 0.3f);
                p.moveTo(x, y);
                for (int k = 0; k < 4; ++k) {
                    x += (left ? 1 : -1) * rnd.between(20, 70);
                    y += rnd.between(30, 90);
                    p.lineTo(x, y);
                }
                uint32_t col = at(x, y, i);
                line(p, col, 0.22f, 14);
                line(std::move(p), col, 0.95f, 3);
            }
            for (int i = 0; i < 4; ++i) {
                float x = i % 2 == 0 ? w * 0.12f : w * 0.88f, y = h * rnd.between(0.3f, 0.9f), r = rnd.between(20, 46);
                line(circle(x, y, r), color(i + 1), 0.2f, 12);
                line(circle(x, y, r), color(i + 1), 0.9f, 2.5f);
            }
            break;
        }
    }
    made[key] = out;
    return out;
}

// (previews) a game per kind of painting, some with a cover's colours
inline std::vector<int64_t> previewSeeds() {
    std::vector<int64_t> seeds, kinds;
    for (int64_t app = 1; seeds.size() < 6 && app < 5000; ++app) {
        int kind = artKind(uint64_t(app) * 2654435761ull + 17);
        bool all = std::count(kinds.begin(), kinds.end(), 0) && std::count(kinds.begin(), kinds.end(), 1) && std::count(kinds.begin(), kinds.end(), 2) &&
                   std::count(kinds.begin(), kinds.end(), 3) && std::count(kinds.begin(), kinds.end(), 4);
        if (!std::count(kinds.begin(), kinds.end(), kind) || all) {
            kinds.push_back(kind);
            seeds.push_back(app);
        }
    }
    return seeds;
}
inline GameTheme previewTheme(int64_t app) {
    GameTheme t{.app = app};
    if (app % 2) t.colors = {0xE8B04A, 0x3C6E9F, 0xD94F3D, 0x1C2833};
    else {
        // (a made-up cover: a warm sky over a cold sea, its lines across)
        t.colors = {0xF28C38, 0x2B6CB0, 0xF6E05E, 0x1A202C};
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 8; ++x) t.grid.push_back(y < 2 ? (x < 4 ? 0xC8642Au : 0xB89A3Au) : (x % 3 ? 0x2B4F80u : 0x1E3A5Fu));
        t.mood = true;
        t.warm = app % 4 ? 0.2f : -0.2f;
        t.sat = 0.55f;
        t.contrast = 0.3f;
        t.angle = float(app * 37 % 180);
    }
    return t;
}

}  // namespace airlink
