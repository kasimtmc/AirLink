#include "qr.hpp"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>

namespace airlink::qr {

namespace {

constexpr int kMaxVersion = 10;
// Error correction M: codewords per block and blocks, by version (index 0 unused).
constexpr int kEccPerBlock[kMaxVersion + 1] = {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26};
constexpr int kBlocks[kMaxVersion + 1] = {-1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5};

int rawDataModules(int ver) {
    int result = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        int align = ver / 7 + 2;
        result -= (25 * align - 10) * align - 55;
        if (ver >= 7) result -= 36;
    }
    return result;
}
int dataCodewords(int ver) { return rawDataModules(ver) / 8 - kEccPerBlock[ver] * kBlocks[ver]; }

// GF(2^8) with x^8 + x^4 + x^3 + x^2 + 1.
uint8_t multiply(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return uint8_t(z);
}
std::vector<uint8_t> divisor(int degree) {
    std::vector<uint8_t> result(size_t(degree), 0);
    result.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (size_t j = 0; j < result.size(); ++j) {
            result[j] = multiply(result[j], root);
            if (j + 1 < result.size()) result[j] ^= result[j + 1];
        }
        root = multiply(root, 0x02);
    }
    return result;
}
std::vector<uint8_t> remainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& div) {
    std::vector<uint8_t> result(div.size(), 0);
    for (uint8_t b : data) {
        uint8_t factor = b ^ result.front();
        result.erase(result.begin());
        result.push_back(0);
        for (size_t i = 0; i < result.size(); ++i) result[i] ^= multiply(div[i], factor);
    }
    return result;
}

struct Grid {
    int size;
    std::vector<bool> dark, function;
    explicit Grid(int ver) : size(ver * 4 + 17), dark(size_t(size * size)), function(size_t(size * size)) {}
    bool get(int x, int y) const { return dark[size_t(y * size + x)]; }
    void set(int x, int y, bool d) {
        dark[size_t(y * size + x)] = d;
        function[size_t(y * size + x)] = true;
    }
    bool isFunction(int x, int y) const { return function[size_t(y * size + x)]; }
};

void finder(Grid& g, int x, int y) {
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            int d = std::max(std::abs(dx), std::abs(dy));
            int xx = x + dx, yy = y + dy;
            if (xx >= 0 && xx < g.size && yy >= 0 && yy < g.size) g.set(xx, yy, d != 2 && d != 4);
        }
}
void alignment(Grid& g, int x, int y) {
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) g.set(x + dx, y + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
}
std::vector<int> alignmentPositions(int ver, int size) {
    if (ver == 1) return {};
    int count = ver / 7 + 2;
    int step = (ver * 4 + count * 2 + 1) / (count * 2 - 2) * 2;
    std::vector<int> result(static_cast<size_t>(count));
    result[0] = 6;
    for (int i = count - 1, pos = size - 7; i >= 1; --i, pos -= step) result[size_t(i)] = pos;
    return result;
}

void formatBits(Grid& g, int mask) {
    int data = (0 << 3) | mask;  // (M's format code is 0)
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    int bits = ((data << 10) | rem) ^ 0x5412;
    auto bit = [&](int i) { return ((bits >> i) & 1) != 0; };
    for (int i = 0; i <= 5; ++i) g.set(8, i, bit(i));
    g.set(8, 7, bit(6));
    g.set(8, 8, bit(7));
    g.set(7, 8, bit(8));
    for (int i = 9; i < 15; ++i) g.set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; ++i) g.set(g.size - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i) g.set(8, g.size - 15 + i, bit(i));
    g.set(8, g.size - 8, true);  // (always dark)
}

void versionBits(Grid& g, int ver) {
    if (ver < 7) return;
    int rem = ver;
    for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    long bits = long(ver) << 12 | rem;
    for (int i = 0; i < 18; ++i) {
        bool b = ((bits >> i) & 1) != 0;
        int a = g.size - 11 + i % 3, c = i / 3;
        g.set(a, c, b);
        g.set(c, a, b);
    }
}

void functionPatterns(Grid& g, int ver) {
    for (int i = 0; i < g.size; ++i) {
        g.set(6, i, i % 2 == 0);
        g.set(i, 6, i % 2 == 0);
    }
    finder(g, 3, 3);
    finder(g, g.size - 4, 3);
    finder(g, 3, g.size - 4);
    auto pos = alignmentPositions(ver, g.size);
    int n = int(pos.size());
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (!((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0))) alignment(g, pos[size_t(i)], pos[size_t(j)]);
    formatBits(g, 0);  // (reserved now, drawn again with the chosen mask)
    versionBits(g, ver);
}

std::vector<uint8_t> withEcc(const std::vector<uint8_t>& data, int ver) {
    int blocks = kBlocks[ver], ecc = kEccPerBlock[ver];
    int raw = rawDataModules(ver) / 8;
    int shortBlocks = blocks - raw % blocks, shortLen = raw / blocks;
    auto div = divisor(ecc);
    std::vector<std::vector<uint8_t>> all;
    size_t k = 0;
    for (int i = 0; i < blocks; ++i) {
        size_t len = size_t(shortLen - ecc + (i < shortBlocks ? 0 : 1));
        std::vector<uint8_t> block(data.begin() + long(k), data.begin() + long(k + len));
        k += len;
        auto e = remainder(block, div);
        if (i < shortBlocks) block.push_back(0);  // (a place holder, skipped below)
        block.insert(block.end(), e.begin(), e.end());
        all.push_back(std::move(block));
    }
    std::vector<uint8_t> result;
    for (size_t i = 0; i < all[0].size(); ++i)
        for (size_t j = 0; j < all.size(); ++j)
            if (i != size_t(shortLen - ecc) || int(j) >= shortBlocks) result.push_back(all[j][i]);
    return result;
}

void place(Grid& g, const std::vector<uint8_t>& codewords) {
    size_t i = 0, bits = codewords.size() * 8;
    for (int right = g.size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int v = 0; v < g.size; ++v)
            for (int j = 0; j < 2; ++j) {
                int x = right - j;
                bool upward = ((right + 1) & 2) == 0;
                int y = upward ? g.size - 1 - v : v;
                if (!g.isFunction(x, y) && i < bits) {
                    g.dark[size_t(y * g.size + x)] = ((codewords[i >> 3] >> (7 - int(i & 7))) & 1) != 0;
                    ++i;
                }
            }
    }
}

bool masked(int mask, int x, int y) {
    switch (mask) {
        case 0: return (x + y) % 2 == 0;
        case 1: return y % 2 == 0;
        case 2: return x % 3 == 0;
        case 3: return (x + y) % 3 == 0;
        case 4: return (x / 3 + y / 2) % 2 == 0;
        case 5: return x * y % 2 + x * y % 3 == 0;
        case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
        default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}
void applyMask(Grid& g, int mask) {
    for (int y = 0; y < g.size; ++y)
        for (int x = 0; x < g.size; ++x)
            if (!g.isFunction(x, y) && masked(mask, x, y)) g.dark[size_t(y * g.size + x)] = !g.dark[size_t(y * g.size + x)];
}

// The standard's penalty: runs of 5 or more, 2×2 blocks, finder-like patterns, dark/light balance.
long penalty(const Grid& g) {
    long result = 0;
    int n = g.size;
    auto line = [&](bool rows) {
        for (int a = 0; a < n; ++a) {
            int run = 0;
            bool color = false;
            std::string s;
            for (int b = 0; b < n; ++b) {
                bool d = rows ? g.get(b, a) : g.get(a, b);
                s += d ? '1' : '0';
                if (b > 0 && d == color) {
                    ++run;
                    if (run == 5) result += 3;
                    else if (run > 5) ++result;
                } else {
                    color = d;
                    run = 1;
                }
            }
            std::string padded = "0000" + s + "0000";
            for (const char* p : {"00001011101", "10111010000"})
                for (size_t at = padded.find(p); at != std::string::npos; at = padded.find(p, at + 1)) result += 40;
        }
    };
    line(true);
    line(false);
    for (int y = 0; y + 1 < n; ++y)
        for (int x = 0; x + 1 < n; ++x) {
            bool c = g.get(x, y);
            if (c == g.get(x + 1, y) && c == g.get(x, y + 1) && c == g.get(x + 1, y + 1)) result += 3;
        }
    long dark = std::count(g.dark.begin(), g.dark.end(), true), total = long(n) * n;
    long k = (std::labs(dark * 20 - total * 10) + total - 1) / total - 1;
    return result + std::max(0L, k) * 10;
}

}  // namespace

Code encode(const std::string& text) {
    int ver = 1;
    size_t len = text.size();
    auto bitsNeeded = [&](int v) { return 4 + (v <= 9 ? 8 : 16) + int(len) * 8; };
    while (ver <= kMaxVersion && bitsNeeded(ver) > dataCodewords(ver) * 8) ++ver;
    if (ver > kMaxVersion) return {};
    // Byte mode, the count, the bytes; a terminator, padding to bytes, then 0xEC 0x11 to the end.
    std::vector<bool> bits;
    auto append = [&](unsigned value, int n) {
        for (int i = n - 1; i >= 0; --i) bits.push_back(((value >> i) & 1) != 0);
    };
    append(0x4, 4);
    append(unsigned(len), ver <= 9 ? 8 : 16);
    for (unsigned char c : text) append(c, 8);
    size_t capacity = size_t(dataCodewords(ver)) * 8;
    append(0, int(std::min<size_t>(4, capacity - bits.size())));
    append(0, int((8 - bits.size() % 8) % 8));
    for (uint8_t pad = 0xEC; bits.size() < capacity; pad ^= 0xEC ^ 0x11) append(pad, 8);
    std::vector<uint8_t> data(bits.size() / 8, 0);
    for (size_t i = 0; i < bits.size(); ++i)
        if (bits[i]) data[i >> 3] |= uint8_t(1 << (7 - int(i & 7)));

    Grid base(ver);
    functionPatterns(base, ver);
    place(base, withEcc(data, ver));
    Grid best = base;
    long bestPenalty = LONG_MAX;
    for (int mask = 0; mask < 8; ++mask) {
        Grid g = base;
        applyMask(g, mask);
        formatBits(g, mask);
        long p = penalty(g);
        if (p < bestPenalty) {
            bestPenalty = p;
            best = std::move(g);
        }
    }
    return Code{.size = best.size, .dark = std::move(best.dark)};
}

}  // namespace airlink::qr
