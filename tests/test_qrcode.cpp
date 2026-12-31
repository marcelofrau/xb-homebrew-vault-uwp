#include "pch.h"
#include "TestRunner.h"
#include "Core/QrCode.h"

using xbv::core::QrCode;

TEST_CASE("QrCode", "rejects empty and oversized payloads") {
    CHECK_FALSE(QrCode::Encode("").Valid());
    const std::string huge(250, 'a');
    CHECK_FALSE(QrCode::Encode(huge).Valid());
}

TEST_CASE("QrCode", "encodes V1, medium, and V7+ long URLs with valid ISO 18004 structure") {
    // V1 (21x21): <= 14 bytes at ECC-M
    const QrCode v1 = QrCode::Encode("https://a.co");
    CHECK_TRUE(v1.Valid());
    CHECK_EQ(v1.size, 21);
    CHECK_EQ(v1.cells.size(), size_t{21 * 21});
    // Finder center modules at (3,3), (N-4,3), (3,N-4) must be dark.
    CHECK_TRUE(v1.At(3, 3));
    CHECK_TRUE(v1.At(v1.size - 4, 3));
    CHECK_TRUE(v1.At(3, v1.size - 4));
    // Always-dark module at (8, 4*ver + 9) = (8, 13).
    CHECK_TRUE(v1.At(8, 13));
    // Out-of-bounds query returns false safely.
    CHECK_FALSE(v1.At(-1, 0));
    CHECK_FALSE(v1.At(v1.size, 0));

    // Medium URL (V3..V5)
    const QrCode med = QrCode::Encode("https://github.com/marcelofrau/xb-homebrew-vault-uwp");
    CHECK_TRUE(med.Valid());
    CHECK_TRUE(med.size >= 29 && med.size <= 41);

    // Long URL triggering V7+ version info blocks (>= 107 bytes, <= 213 bytes)
    const std::string longUrl =
        "https://github.com/marcelofrau/xb-homebrew-vault-uwp/releases/download/v0.9.0-pre.1/"
        "XBHomebrewVault-UWP_0.9.0.17_x64.zip?ref=xbox-series-x-dev-mode-storefront";
    const QrCode v7plus = QrCode::Encode(longUrl);
    CHECK_TRUE(v7plus.Valid());
    CHECK_TRUE(v7plus.size >= 45);
    // Deterministic output for identical input.
    const QrCode again = QrCode::Encode(longUrl);
    CHECK_EQ(v7plus.size, again.size);
    CHECK_EQ(v7plus.cells, again.cells);
}
