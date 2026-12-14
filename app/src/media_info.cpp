#include "media_info.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

namespace airlink::media {

namespace {

std::filesystem::path pathOf(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string lowerExt(const std::string& name) {
    auto dot = name.rfind('.');
    if (dot == std::string::npos) return {};
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

// Up to `n` bytes at `at` (fewer at the end).
std::vector<uint8_t> readAt(std::ifstream& in, int64_t at, size_t n) {
    std::vector<uint8_t> out(n);
    in.clear();
    in.seekg(at);
    if (!in) return {};
    in.read(reinterpret_cast<char*>(out.data()), std::streamsize(n));
    out.resize(size_t(std::max<std::streamsize>(0, in.gcount())));
    return out;
}

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t be24(const uint8_t* p) { return uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]; }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint16_t le16(const uint8_t* p) { return uint16_t(p[1] << 8 | p[0]); }
uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p + 4)) << 32 | le32(p); }
uint32_t syncsafe(const uint8_t* p) { return uint32_t(p[0] & 0x7f) << 21 | uint32_t(p[1] & 0x7f) << 14 | uint32_t(p[2] & 0x7f) << 7 | (p[3] & 0x7f); }

void putUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) out += char(c);
    else if (c < 0x800) out += char(0xc0 | c >> 6), out += char(0x80 | (c & 0x3f));
    else if (c < 0x10000) out += char(0xe0 | c >> 12), out += char(0x80 | (c >> 6 & 0x3f)), out += char(0x80 | (c & 0x3f));
    else out += char(0xf0 | c >> 18), out += char(0x80 | (c >> 12 & 0x3f)), out += char(0x80 | (c >> 6 & 0x3f)), out += char(0x80 | (c & 0x3f));
}

std::string latin1(const uint8_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i < n && p[i]; ++i) putUtf8(out, p[i]);
    return out;
}

std::string utf16(const uint8_t* p, size_t n, bool bigEndian) {
    std::string out;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t c = bigEndian ? be16(p + i) : le16(p + i);
        if (c == 0) break;
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) {
            uint32_t low = bigEndian ? be16(p + i + 2) : le16(p + i + 2);
            if (low >= 0xdc00 && low < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                i += 2;
            }
        }
        putUtf8(out, c);
    }
    return out;
}

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    size_t start = 0;
    while (start < s.size() && s[start] == ' ') ++start;
    return s.substr(start);
}

// An ID3v2 text: its encoding byte, then the text.
std::string id3Text(const uint8_t* p, size_t n) {
    if (n < 1) return {};
    uint8_t enc = p[0];
    ++p, --n;
    if (enc == 0) return trimmed(latin1(p, n));
    if (enc == 3) return trimmed(std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), n)));
    if (enc == 1 && n >= 2) {
        bool big = p[0] == 0xfe && p[1] == 0xff;
        return trimmed(utf16(p + 2, n - 2, big));
    }
    if (enc == 2) return trimmed(utf16(p, n, true));
    return {};
}

int trackOf(const std::string& s) { return std::atoi(s.c_str()); }

// ID3v2's tags (and APIC/PIC cover); the tag's whole size (header included), 0 if none.
size_t readId3v2(const std::vector<uint8_t>& d, AudioTags& out, std::vector<uint8_t>* cover) {
    if (d.size() < 10 || std::memcmp(d.data(), "ID3", 3) != 0) return 0;
    int major = d[3];
    bool footer = d[5] & 0x10;
    size_t total = 10 + syncsafe(&d[6]) + (footer ? 10 : 0);
    size_t end = std::min(d.size(), size_t(10) + syncsafe(&d[6]));
    size_t pos = 10;
    if ((d[5] & 0x40) && major >= 3 && pos + 4 <= end)  // (an extended header)
        pos += major == 4 ? syncsafe(&d[pos]) : be32(&d[pos]) + 4;
    bool small = major == 2;
    size_t head = small ? 6 : 10;
    while (pos + head <= end) {
        if (d[pos] == 0) break;  // (padding)
        std::string id(reinterpret_cast<const char*>(&d[pos]), small ? 3 : 4);
        size_t size = small ? be24(&d[pos + 3]) : major == 4 ? syncsafe(&d[pos + 4]) : be32(&d[pos + 4]);
        size_t body = pos + head;
        if (size == 0 || body + size > end) break;
        const uint8_t* p = &d[body];
        if (id == "TIT2" || id == "TT2") out.title = id3Text(p, size);
        else if (id == "TPE1" || id == "TP1") out.artist = id3Text(p, size);
        else if (id == "TALB" || id == "TAL") out.album = id3Text(p, size);
        else if (id == "TRCK" || id == "TRK") out.track = trackOf(id3Text(p, size));
        else if (id == "TLEN" && !out.durationMs) out.durationMs = std::atoll(id3Text(p, size).c_str());
        else if (cover && cover->empty() && (id == "APIC" || id == "PIC") && size > 4) {
            uint8_t enc = p[0];
            size_t i = 1;
            if (id == "PIC") i += 3;  // (a 3-letter format)
            else
                while (i < size && p[i]) ++i;  // (the MIME type)
            if (id == "APIC") ++i;             // (its end mark)
            ++i;                    // (the picture's kind)
            bool wide = enc == 1 || enc == 2;
            while (i < size) {      // (the description, to its end mark)
                if (wide) {
                    if (i + 1 < size && p[i] == 0 && p[i + 1] == 0) {
                        i += 2;
                        break;
                    }
                    i += 2;
                } else if (p[i++] == 0) break;
            }
            if (i < size) cover->assign(p + i, p + size);
        }
        pos = body + size;
    }
    return total;
}

// MPEG audio's length, from the first frame after the tag (Xing/Info/VBRI, else its bitrate).
int64_t mp3Duration(std::ifstream& in, int64_t start, int64_t fileSize) {
    std::vector<uint8_t> d = readAt(in, start, 64 * 1024);
    for (size_t i = 0; i + 4 < d.size(); ++i) {
        if (d[i] != 0xff || (d[i + 1] & 0xe0) != 0xe0) continue;
        int version = d[i + 1] >> 3 & 3;  // 0: 2.5, 2: 2, 3: 1
        int layer = d[i + 1] >> 1 & 3;    // 1: III, 2: II, 3: I
        int rateIdx = d[i + 2] >> 4, freqIdx = d[i + 2] >> 2 & 3;
        if (version == 1 || layer == 0 || rateIdx == 0 || rateIdx == 15 || freqIdx == 3) continue;
        static const int rates1[3][15] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
                                          {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
                                          {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448}};
        static const int rates2[3][15] = {{0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
                                          {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
                                          {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256}};
        static const int freqs[3] = {44100, 48000, 32000};
        bool mpeg1 = version == 3;
        int kbps = (mpeg1 ? rates1 : rates2)[layer - 1][rateIdx];
        int freq = freqs[freqIdx] >> (mpeg1 ? 0 : version == 2 ? 1 : 2);
        int samples = layer == 3 ? 384 : (layer == 2 || mpeg1) ? 1152 : 576;
        bool mono = (d[i + 3] >> 6) == 3;
        size_t side = mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
        size_t x = i + 4 + side;
        if (x + 12 <= d.size() && (std::memcmp(&d[x], "Xing", 4) == 0 || std::memcmp(&d[x], "Info", 4) == 0) && (be32(&d[x + 4]) & 1))
            return int64_t(be32(&d[x + 8])) * samples * 1000 / freq;
        size_t v = i + 4 + 32;
        if (v + 18 <= d.size() && std::memcmp(&d[v], "VBRI", 4) == 0) return int64_t(be32(&d[v + 14])) * samples * 1000 / freq;
        return kbps ? (fileSize - start - int64_t(i)) * 8 / kbps : 0;
    }
    return 0;
}

bool readMp3(std::ifstream& in, int64_t fileSize, AudioTags& out, std::vector<uint8_t>* cover) {
    std::vector<uint8_t> head = readAt(in, 0, 10);
    size_t tagSize = 0;
    if (head.size() == 10 && std::memcmp(head.data(), "ID3", 3) == 0) {
        size_t want = std::min<size_t>(10 + syncsafe(&head[6]), cover ? 16 << 20 : 1 << 20);
        tagSize = readId3v2(readAt(in, 0, want), out, cover);
    }
    if (out.title.empty() && fileSize >= 128) {
        std::vector<uint8_t> v1 = readAt(in, fileSize - 128, 128);
        if (v1.size() == 128 && std::memcmp(v1.data(), "TAG", 3) == 0) {
            out.title = trimmed(latin1(&v1[3], 30));
            if (out.artist.empty()) out.artist = trimmed(latin1(&v1[33], 30));
            if (out.album.empty()) out.album = trimmed(latin1(&v1[63], 30));
            if (!out.track && v1[125] == 0 && v1[126]) out.track = v1[126];
        }
    }
    if (!out.durationMs) out.durationMs = mp3Duration(in, int64_t(tagSize), fileSize);
    return true;
}

// Vorbis comments (FLAC's and Ogg's): little-endian lengths, "KEY=value".
void vorbisComments(const uint8_t* p, size_t n, AudioTags& out) {
    if (n < 8) return;
    size_t pos = 4 + le32(p);
    if (pos + 4 > n) return;
    uint32_t count = le32(p + pos);
    pos += 4;
    for (uint32_t i = 0; i < count && pos + 4 <= n; ++i) {
        uint32_t len = le32(p + pos);
        pos += 4;
        if (pos + len > n) break;
        std::string entry(reinterpret_cast<const char*>(p + pos), len);
        pos += len;
        auto eq = entry.find('=');
        if (eq == std::string::npos) continue;
        std::string key = entry.substr(0, eq), value = entry.substr(eq + 1);
        for (char& c : key) c = char(std::toupper(static_cast<unsigned char>(c)));
        if (key == "TITLE" && out.title.empty()) out.title = value;
        else if (key == "ARTIST" && out.artist.empty()) out.artist = value;
        else if (key == "ALBUM" && out.album.empty()) out.album = value;
        else if (key == "TRACKNUMBER" && !out.track) out.track = trackOf(value);
    }
}

bool readFlac(std::ifstream& in, AudioTags& out, std::vector<uint8_t>* cover) {
    int64_t pos = 4;
    for (int blocks = 0; blocks < 64; ++blocks) {
        std::vector<uint8_t> h = readAt(in, pos, 4);
        if (h.size() < 4) break;
        bool last = h[0] & 0x80;
        int type = h[0] & 0x7f;
        uint32_t len = be24(&h[1]);
        pos += 4;
        if (type == 0 && len >= 18) {
            std::vector<uint8_t> s = readAt(in, pos, 18);
            if (s.size() == 18) {
                uint32_t rate = uint32_t(s[10]) << 12 | uint32_t(s[11]) << 4 | s[12] >> 4;
                uint64_t samples = uint64_t(s[13] & 0x0f) << 32 | be32(&s[14]);
                if (rate) out.durationMs = int64_t(samples * 1000 / rate);
            }
        } else if (type == 4 && len < (4 << 20)) {
            std::vector<uint8_t> c = readAt(in, pos, len);
            vorbisComments(c.data(), c.size(), out);
        } else if (type == 6 && cover && cover->empty() && len < (16 << 20)) {
            std::vector<uint8_t> p = readAt(in, pos, len);
            size_t i = 4;
            if (i + 4 > p.size()) break;
            i += 4 + be32(&p[i]);  // (MIME type)
            if (i + 4 > p.size()) break;
            i += 4 + be32(&p[i]);  // (description)
            i += 16;               // (width, height, depth, colors)
            if (i + 4 > p.size()) break;
            uint32_t n = be32(&p[i]);
            i += 4;
            if (i + n <= p.size()) cover->assign(p.begin() + int64_t(i), p.begin() + int64_t(i + n));
        }
        pos += len;
        if (last) break;
    }
    return true;
}

bool readOgg(std::ifstream& in, int64_t fileSize, AudioTags& out) {
    // The first pages' payloads, one after another (the comment packet starts right after the id one).
    std::vector<uint8_t> raw = readAt(in, 0, 256 * 1024), data;
    size_t pos = 0;
    while (pos + 27 <= raw.size() && std::memcmp(&raw[pos], "OggS", 4) == 0) {
        int segments = raw[pos + 26];
        if (pos + 27 + size_t(segments) > raw.size()) break;
        size_t len = 0;
        for (int s = 0; s < segments; ++s) len += raw[pos + 27 + size_t(s)];
        size_t body = pos + 27 + size_t(segments);
        if (body + len > raw.size()) len = raw.size() - body;
        data.insert(data.end(), raw.begin() + int64_t(body), raw.begin() + int64_t(body + len));
        pos = body + len;
    }
    auto find = [&](const char* mark, size_t n) {
        auto it = std::search(data.begin(), data.end(), mark, mark + n);
        return it == data.end() ? std::string::npos : size_t(it - data.begin());
    };
    uint32_t rate = 0;
    int64_t skip = 0;
    if (size_t at = find("\x01vorbis", 7); at != std::string::npos && at + 16 <= data.size()) rate = le32(&data[at + 12]);
    if (size_t at = find("OpusHead", 8); at != std::string::npos && at + 12 <= data.size()) rate = 48000, skip = le16(&data[at + 10]);
    if (size_t at = find("\x03vorbis", 7); at != std::string::npos) vorbisComments(&data[at + 7], data.size() - at - 7, out);
    else if (size_t at2 = find("OpusTags", 8); at2 != std::string::npos) vorbisComments(&data[at2 + 8], data.size() - at2 - 8, out);
    if (rate) {  // (the last page's granule position: the samples so far)
        int64_t from = std::max<int64_t>(0, fileSize - 65536);
        std::vector<uint8_t> tail = readAt(in, from, size_t(fileSize - from));
        for (size_t i = tail.size() >= 14 ? tail.size() - 14 : 0; i + 14 <= tail.size(); --i) {
            if (std::memcmp(&tail[i], "OggS", 4) == 0) {
                int64_t granule = int64_t(le64(&tail[i + 6]));
                if (granule > skip) out.durationMs = (granule - skip) * 1000 / rate;
                break;
            }
            if (i == 0) break;
        }
    }
    return true;
}

// MP4/M4A: moov's mvhd (length) and udta/meta/ilst (tags, cover).
void mp4Atoms(const uint8_t* p, size_t n, AudioTags& out, std::vector<uint8_t>* cover, int depth) {
    size_t pos = 0;
    while (pos + 8 <= n && depth < 8) {
        uint64_t size = be32(p + pos);
        size_t head = 8;
        if (size == 1 && pos + 16 <= n) size = be64(p + pos + 8), head = 16;
        else if (size == 0) size = n - pos;
        if (size < head || pos + size > n) break;
        std::string type(reinterpret_cast<const char*>(p + pos + 4), 4);
        const uint8_t* body = p + pos + head;
        size_t len = size_t(size) - head;
        if (type == "moov" || type == "udta" || type == "ilst") mp4Atoms(body, len, out, cover, depth + 1);
        else if (type == "meta" && len > 4) mp4Atoms(body + 4, len - 4, out, cover, depth + 1);
        else if (type == "mvhd" && len >= 20) {
            if (body[0] == 1 && len >= 32) {
                uint32_t scale = be32(body + 20);
                if (scale) out.durationMs = int64_t(be64(body + 24) * 1000 / scale);
            } else {
                uint32_t scale = be32(body + 12);
                if (scale) out.durationMs = int64_t(uint64_t(be32(body + 16)) * 1000 / scale);
            }
        } else if (len >= 16 && std::memcmp(body + 4, "data", 4) == 0) {
            size_t dataLen = std::min<size_t>(be32(body), len);
            if (dataLen < 16) {
                pos += size_t(size);
                continue;
            }
            const uint8_t* v = body + 16;
            size_t vn = dataLen - 16;
            std::string text(reinterpret_cast<const char*>(v), vn);
            if (type == "\xa9nam") out.title = text;
            else if (type == "\xa9" "ART" || (type == "aART" && out.artist.empty())) out.artist = text;
            else if (type == "\xa9" "alb") out.album = text;
            else if (type == "trkn" && vn >= 4) out.track = be16(v + 2);
            else if (type == "covr" && cover && cover->empty()) cover->assign(v, v + vn);
        }
        pos += size_t(size);
    }
}

bool readMp4(std::ifstream& in, int64_t fileSize, AudioTags& out, std::vector<uint8_t>* cover) {
    int64_t pos = 0;
    while (pos + 8 <= fileSize) {
        std::vector<uint8_t> h = readAt(in, pos, 16);
        if (h.size() < 8) return false;
        uint64_t size = be32(h.data());
        if (size == 1 && h.size() == 16) size = be64(&h[8]);
        else if (size == 0) size = uint64_t(fileSize - pos);
        if (size < 8) return false;
        if (std::memcmp(&h[4], "moov", 4) == 0) {
            if (size > (64u << 20)) return false;
            std::vector<uint8_t> moov = readAt(in, pos, size_t(size));
            mp4Atoms(moov.data(), moov.size(), out, cover, 0);
            return true;
        }
        pos += int64_t(size);
    }
    return false;
}

}  // namespace

bool isAudio(const std::string& name) {
    static const std::set<std::string> kinds = {"mp3", "flac", "ogg", "oga", "opus", "m4a", "aac", "wav", "wma", "alac", "aiff", "aif", "ape", "wv"};
    return kinds.count(lowerExt(name)) > 0;
}

bool readAudio(const std::string& path, AudioTags& out, std::vector<uint8_t>* cover) {
    std::ifstream in(pathOf(path), std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    int64_t size = in.tellg();
    if (size < 16) return false;
    std::vector<uint8_t> head = readAt(in, 0, 12);
    if (head.size() < 12) return false;
    bool ok = false;
    try {
        if (std::memcmp(head.data(), "fLaC", 4) == 0) ok = readFlac(in, out, cover);
        else if (std::memcmp(head.data(), "OggS", 4) == 0) ok = readOgg(in, size, out);
        else if (std::memcmp(&head[4], "ftyp", 4) == 0) ok = readMp4(in, size, out, cover);
        else if (std::memcmp(head.data(), "ID3", 3) == 0 || (head[0] == 0xff && (head[1] & 0xe0) == 0xe0)) ok = readMp3(in, size, out, cover);
        else if (std::memcmp(head.data(), "RIFF", 4) == 0 && std::memcmp(&head[8], "WAVE", 4) == 0) {
            std::vector<uint8_t> d = readAt(in, 12, 4096);  // (fmt's byte rate; data's size)
            uint32_t byteRate = 0;
            for (size_t i = 0; i + 8 <= d.size();) {
                uint32_t len = le32(&d[i + 4]);
                if (std::memcmp(&d[i], "fmt ", 4) == 0 && i + 20 <= d.size()) byteRate = le32(&d[i + 16]);
                if (std::memcmp(&d[i], "data", 4) == 0) {
                    if (byteRate) out.durationMs = int64_t(len) * 1000 / byteRate;
                    break;
                }
                i += 8 + len + (len & 1);
            }
            ok = true;
        } else ok = isAudio(std::filesystem::path(pathOf(path)).filename().string());
    } catch (...) {
        ok = false;
    }
    for (std::string* s : {&out.title, &out.artist, &out.album}) *s = trimmed(*s);
    return ok;
}

bool imageSize(const std::string& path, int& width, int& height) {
    width = height = 0;
    std::ifstream in(pathOf(path), std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> d = readAt(in, 0, 32);
    if (d.size() < 26) return false;
    if (std::memcmp(d.data(), "\x89PNG", 4) == 0) width = int(be32(&d[16])), height = int(be32(&d[20]));
    else if (std::memcmp(d.data(), "GIF8", 4) == 0) width = le16(&d[6]), height = le16(&d[8]);
    else if (d[0] == 'B' && d[1] == 'M') width = int(le32(&d[18])), height = std::abs(int(le32(&d[22])));
    else if (std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(&d[8], "WEBP", 4) == 0) {
        d = readAt(in, 0, 32);
        if (d.size() < 30) return false;
        if (std::memcmp(&d[12], "VP8 ", 4) == 0) width = le16(&d[26]) & 0x3fff, height = le16(&d[28]) & 0x3fff;
        else if (std::memcmp(&d[12], "VP8L", 4) == 0) {
            width = 1 + (d[21] | (d[22] & 0x3f) << 8);
            height = 1 + (d[22] >> 6 | d[23] << 2 | (d[24] & 0x0f) << 10);
        } else if (std::memcmp(&d[12], "VP8X", 4) == 0) {
            width = 1 + int(d[24] | d[25] << 8 | d[26] << 16);
            height = 1 + int(d[27] | d[28] << 8 | d[29] << 16);
        }
    } else if (d[0] == 0xff && d[1] == 0xd8) {
        int64_t pos = 2;
        for (int markers = 0; markers < 512; ++markers) {
            std::vector<uint8_t> m = readAt(in, pos, 9);
            if (m.size() < 4 || m[0] != 0xff) return false;
            uint8_t type = m[1];
            if (type == 0xff) {  // (fill)
                ++pos;
                continue;
            }
            if (type == 0xd8 || (type >= 0xd0 && type <= 0xd7) || type == 0x01) {
                pos += 2;
                continue;
            }
            if (type >= 0xc0 && type <= 0xcf && type != 0xc4 && type != 0xc8 && type != 0xcc) {
                if (m.size() < 9) return false;
                height = be16(&m[5]), width = be16(&m[7]);
                break;
            }
            if (type == 0xd9 || type == 0xda) return false;
            pos += 2 + be16(&m[2]);
        }
    }
    return width > 0 && height > 0;
}

}  // namespace airlink::media
