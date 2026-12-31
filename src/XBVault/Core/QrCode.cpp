#include "pch.h"
#include "Core/QrCode.h"

#include <algorithm>
#include <array>
#include <climits>

namespace xbv::core {

namespace {

// ISO/IEC 18004 Table 9 parameters for Error Correction Level M, Versions 1..10.
struct VerSpec {
    int totalCodewords;
    int eccPerBlock;
    int g1Blocks;
    int g1Data;
    int g2Blocks;
    int g2Data;
    std::array<int, 3> align;  // alignment pattern centers (0 = unused)
};

// Versions 1..10 (byte capacity at ECC-M: 14, 26, 42, 62, 84, 106, 122, 152, 180, 213).
constexpr VerSpec kSpecs[10] = {
    {26,  10, 1, 16, 0,  0, {0,  0,  0}},   // V1  (21x21)
    {44,  16, 1, 28, 0,  0, {6, 18,  0}},   // V2  (25x25)
    {70,  26, 1, 44, 0,  0, {6, 22,  0}},   // V3  (29x29)
    {100, 18, 2, 32, 0,  0, {6, 26,  0}},   // V4  (33x33)
    {134, 24, 2, 43, 0,  0, {6, 30,  0}},   // V5  (37x37)
    {172, 16, 4, 27, 0,  0, {6, 34,  0}},   // V6  (41x41)
    {196, 18, 4, 31, 0,  0, {6, 22, 38}},   // V7  (45x45)
    {242, 22, 2, 38, 2, 39, {6, 24, 42}},   // V8  (49x49)
    {292, 22, 3, 36, 2, 37, {6, 26, 46}},   // V9  (53x53)
    {346, 26, 4, 43, 1, 44, {6, 28, 50}},   // V10 (57x57)
};

// Precomputed 18-bit version info bits (Versions 7..10, Golay(18,6)).
constexpr uint32_t kVersionBits[4] = {0x07C94, 0x085BC, 0x09A99, 0x0A4D3};

// Precomputed 15-bit format info bits for ECC-M (bits 00) + masks 0..7, XOR 0x5412.
constexpr uint16_t kFormatM[8] = {0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0};

// GF(256) multiply mod x^8 + x^4 + x^3 + x^2 + 1 (0x11D).
uint8_t GfMul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1) r ^= a;
        const bool hi = (a & 0x80) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1D;
        b >>= 1;
    }
    return r;
}

std::vector<uint8_t> RsGenerator(int degree) {
    std::vector<uint8_t> poly(static_cast<size_t>(degree), 0);
    poly.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            poly[j] = GfMul(poly[j], root);
            if (j + 1 < degree) poly[j] ^= poly[j + 1];
        }
        root = GfMul(root, 2);
    }
    return poly;
}

std::vector<uint8_t> RsRemainder(const uint8_t* data, size_t len, const std::vector<uint8_t>& gen) {
    std::vector<uint8_t> rem(gen.size(), 0);
    for (size_t i = 0; i < len; ++i) {
        const uint8_t factor = static_cast<uint8_t>(data[i] ^ rem[0]);
        std::rotate(rem.begin(), rem.begin() + 1, rem.end());
        rem.back() = 0;
        for (size_t j = 0; j < gen.size(); ++j) rem[j] ^= GfMul(gen[j], factor);
    }
    return rem;
}

class BitBuf {
public:
    void Push(uint32_t val, int bits) {
        for (int i = bits - 1; i >= 0; --i) {
            if (m_bitPos == 0) m_bytes.push_back(0);
            if ((val >> i) & 1u) m_bytes.back() |= static_cast<uint8_t>(1u << (7 - m_bitPos));
            m_bitPos = (m_bitPos + 1) & 7;
        }
    }
    void PadToBytes() {
        if (m_bitPos != 0) Push(0, 8 - m_bitPos);
    }
    std::vector<uint8_t>& Bytes() { return m_bytes; }

private:
    std::vector<uint8_t> m_bytes;
    int m_bitPos = 0;
};

bool MaskBit(int mask, int x, int y) {
    switch (mask) {
        case 0: return ((x + y) % 2) == 0;
        case 1: return (y % 2) == 0;
        case 2: return (x % 3) == 0;
        case 3: return ((x + y) % 3) == 0;
        case 4: return (((y / 2) + (x / 3)) % 2) == 0;
        case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
        case 6: return (((x * y) % 2 + (x * y) % 3) % 2) == 0;
        case 7: return (((x + y) % 2 + (x * y) % 3) % 2) == 0;
        default: return false;
    }
}

int PenaltyScore(const std::vector<uint8_t>& m, int n) {
    int score = 0;
    // Rule 1: 5+ consecutive same-color modules in rows & columns.
    for (int y = 0; y < n; ++y) {
        int run = 1;
        for (int x = 1; x < n; ++x) {
            if (m[y * n + x] == m[y * n + x - 1]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) ++score;
            } else {
                run = 1;
            }
        }
    }
    for (int x = 0; x < n; ++x) {
        int run = 1;
        for (int y = 1; y < n; ++y) {
            if (m[y * n + x] == m[(y - 1) * n + x]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) ++score;
            } else {
                run = 1;
            }
        }
    }
    // Rule 2: 2x2 blocks of same color.
    for (int y = 0; y < n - 1; ++y)
        for (int x = 0; x < n - 1; ++x) {
            const uint8_t c = m[y * n + x];
            if (c == m[y * n + x + 1] && c == m[(y + 1) * n + x] && c == m[(y + 1) * n + x + 1]) score += 3;
        }
    // Rule 4: dark/light balance.
    int dark = 0;
    for (uint8_t v : m) dark += v ? 1 : 0;
    const int k = std::abs(dark * 20 - n * n * 10) / (n * n);
    score += k * 10;
    return score;
}

void WriteFormat(std::vector<uint8_t>& m, int n, int mask) {
    const uint16_t bits = kFormatM[mask];
    auto bit = [&](int i) -> uint8_t { return static_cast<uint8_t>((bits >> i) & 1u); };
    for (int i = 0; i <= 5; ++i) m[8 * n + i] = bit(14 - i);
    m[8 * n + 7] = bit(8);
    m[8 * n + 8] = bit(7);
    m[7 * n + 8] = bit(6);
    for (int i = 0; i <= 5; ++i) m[(5 - i) * n + 8] = bit(5 - i);
    for (int i = 0; i < 8; ++i) m[8 * n + (n - 1 - i)] = bit(i);
    for (int i = 0; i < 7; ++i) m[(n - 1 - i) * n + 8] = bit(14 - i);
}

}  // namespace

QrCode QrCode::Encode(std::string_view text) {
    QrCode out;
    if (text.empty()) return out;

    // 1) Pick smallest version 1..10 at ECC-M that fits byte-mode payload.
    int ver = -1;
    for (int v = 1; v <= 10; ++v) {
        const VerSpec& s = kSpecs[v - 1];
        const int dataCw = s.g1Blocks * s.g1Data + s.g2Blocks * s.g2Data;
        const int countBits = v < 10 ? 8 : 16;
        const int neededBits = 4 + countBits + static_cast<int>(text.size()) * 8;
        if (neededBits <= dataCw * 8) {
            ver = v;
            break;
        }
    }
    if (ver < 0) return out;  // URL too long (> 213 bytes)

    const VerSpec& spec = kSpecs[ver - 1];
    const int dataCw = spec.g1Blocks * spec.g1Data + spec.g2Blocks * spec.g2Data;

    // 2) Encode data codewords (mode 0100 = Byte, length, payload, terminator, pad bytes).
    BitBuf bb;
    bb.Push(0b0100, 4);
    bb.Push(static_cast<uint32_t>(text.size()), ver < 10 ? 8 : 16);
    for (unsigned char c : text) bb.Push(c, 8);
    const int remBits = dataCw * 8 - static_cast<int>(bb.Bytes().size() * 8);
    bb.Push(0, (std::min)(4, (std::max)(0, remBits)));
    bb.PadToBytes();
    constexpr uint8_t kPad[2] = {0xEC, 0x11};
    for (int pi = 0; static_cast<int>(bb.Bytes().size()) < dataCw; ++pi) bb.Bytes().push_back(kPad[pi & 1]);

    // 3) Split into RS blocks, compute ECC, interleave.
    const auto gen = RsGenerator(spec.eccPerBlock);
    std::vector<std::vector<uint8_t>> dBlocks, eBlocks;
    size_t off = 0;
    auto pushBlocks = [&](int count, int len) {
        for (int b = 0; b < count; ++b) {
            std::vector<uint8_t> d(bb.Bytes().begin() + off, bb.Bytes().begin() + off + len);
            off += static_cast<size_t>(len);
            eBlocks.push_back(RsRemainder(d.data(), d.size(), gen));
            dBlocks.push_back(std::move(d));
        }
    };
    pushBlocks(spec.g1Blocks, spec.g1Data);
    pushBlocks(spec.g2Blocks, spec.g2Data);

    std::vector<uint8_t> codewords;
    codewords.reserve(static_cast<size_t>(spec.totalCodewords));
    const int maxD = (std::max)(spec.g1Data, spec.g2Data);
    for (int i = 0; i < maxD; ++i)
        for (const auto& b : dBlocks)
            if (i < static_cast<int>(b.size())) codewords.push_back(b[i]);
    for (int i = 0; i < spec.eccPerBlock; ++i)
        for (const auto& b : eBlocks) codewords.push_back(b[i]);

    // 4) Place function patterns on an N x N grid.
    const int n = 17 + ver * 4;
    std::vector<uint8_t> mat(static_cast<size_t>(n * n), 0);
    std::vector<uint8_t> func(static_cast<size_t>(n * n), 0);
    auto setFunc = [&](int x, int y, bool dark) {
        if (x < 0 || y < 0 || x >= n || y >= n) return;
        mat[y * n + x] = dark ? 1 : 0;
        func[y * n + x] = 1;
    };

    // Finder patterns + separators.
    auto drawFinder = [&](int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int d = (std::max)(std::abs(dx), std::abs(dy));
                setFunc(cx + dx, cy + dy, d != 2 && d != 4);
            }
    };
    drawFinder(3, 3);
    drawFinder(n - 4, 3);
    drawFinder(3, n - 4);

    // Timing patterns.
    for (int i = 8; i < n - 8; ++i) {
        setFunc(i, 6, (i & 1) == 0);
        setFunc(6, i, (i & 1) == 0);
    }

    // Alignment patterns.
    std::vector<int> centers;
    for (int c : spec.align)
        if (c > 0) centers.push_back(c);
    for (int cy : centers) {
        for (int cx : centers) {
            if ((cx == 6 && cy == 6) || (cx == 6 && cy == n - 7) || (cx == n - 7 && cy == 6)) continue;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    setFunc(cx + dx, cy + dy, (std::max)(std::abs(dx), std::abs(dy)) != 1);
        }
    }

    // Reserve format areas + dark module.
    for (int i = 0; i < 9; ++i) {
        setFunc(i, 8, false);
        setFunc(8, i, false);
    }
    for (int i = 0; i < 8; ++i) {
        setFunc(n - 1 - i, 8, false);
        setFunc(8, n - 1 - i, false);
    }
    setFunc(8, 4 * ver + 9, true);  // always-dark module

    // Version info blocks (V7..V10).
    if (ver >= 7) {
        const uint32_t vb = kVersionBits[ver - 7];
        for (int i = 0; i < 18; ++i) {
            const bool dark = ((vb >> i) & 1u) != 0;
            const int a = n - 11 + (i % 3);
            const int b = i / 3;
            setFunc(a, b, dark);
            setFunc(b, a, dark);
        }
    }

    // 5) Place data + ECC bits in standard upward/downward 2-column zigzag.
    size_t bitIdx = 0;
    const size_t totalBits = codewords.size() * 8;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;  // skip vertical timing column
        const bool upward = (((right + 1) & 2) == 0);
        for (int step = 0; step < n; ++step) {
            const int y = upward ? (n - 1 - step) : step;
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                if (func[y * n + x]) continue;
                bool dark = false;
                if (bitIdx < totalBits) {
                    dark = ((codewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1u) != 0;
                    ++bitIdx;
                }
                mat[y * n + x] = dark ? 1 : 0;
            }
        }
    }

    // 6) Pick best mask 0..7.
    int bestMask = 0, bestScore = INT_MAX;
    std::vector<uint8_t> bestMat;
    for (int mask = 0; mask < 8; ++mask) {
        std::vector<uint8_t> trial = mat;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (!func[y * n + x] && MaskBit(mask, x, y)) trial[y * n + x] ^= 1;
        WriteFormat(trial, n, mask);
        const int s = PenaltyScore(trial, n);
        if (s < bestScore) {
            bestScore = s;
            bestMask = mask;
            bestMat = std::move(trial);
        }
    }
    (void)bestMask;

    out.size = n;
    out.cells = std::move(bestMat);
    return out;
}

}  // namespace xbv::core
