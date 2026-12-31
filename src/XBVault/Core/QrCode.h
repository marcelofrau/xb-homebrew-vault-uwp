// Pure C++20 ISO/IEC 18004 QR Code encoder (Byte mode, ECC-M, Versions 1..10).
// Self-contained, no external libraries, no WinRT/Win32 dependencies.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace xbv::core {

struct QrCode {
    int size = 0;                 // module width & height (21..57)
    std::vector<uint8_t> cells;   // size * size, 1 = dark module, 0 = light

    bool Valid() const { return size > 0 && static_cast<int>(cells.size()) == size * size; }
    bool At(int x, int y) const { return x >= 0 && y >= 0 && x < size && y < size && cells[y * size + x] != 0; }

    // Encodes UTF-8 text (URLs up to 213 bytes) at error correction level M.
    static QrCode Encode(std::string_view text);
};

}  // namespace xbv::core
