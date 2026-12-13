// A QR code's modules for a short text (byte mode, error correction M, versions 1–10: up to 213
// bytes), for QrCodeImage to draw until Kompoz has its own (rememberQrCodePainter). Follows the
// standard (ISO/IEC 18004) as Nayuki's reference generator lays it out.
#pragma once

#include <string>
#include <vector>

namespace airlink::qr {

struct Code {
    int size = 0;                  // modules per side (0: the text is too long)
    std::vector<bool> dark;        // row by row
    bool at(int x, int y) const { return dark[size_t(y) * size_t(size) + size_t(x)]; }
};

Code encode(const std::string& text);

}  // namespace airlink::qr

namespace airlink {
inline qr::Code qrCode(const std::string& text) { return qr::encode(text); }  // (for the UI's Kotlin)
}
