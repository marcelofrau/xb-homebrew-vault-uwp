#include "pch.h"
#include "TestRunner.h"
#include "Core/Version.h"

using xbv::core::Version;

TEST_CASE("Version", "parses 1 to 4 numeric parts and leading v prefix") {
    const auto v1 = Version::Parse("2");
    CHECK_TRUE(v1.has_value());
    CHECK_EQ(*v1, (Version{2, 0, 0, 0}));

    const auto v2 = Version::Parse("1.5");
    CHECK_TRUE(v2.has_value());
    CHECK_EQ(*v2, (Version{1, 5, 0, 0}));

    const auto v3 = Version::Parse("v0.9.0");
    CHECK_TRUE(v3.has_value());
    CHECK_EQ(*v3, (Version{0, 9, 0, 0}));

    const auto v4 = Version::Parse("V1.2.3.45");
    CHECK_TRUE(v4.has_value());
    CHECK_EQ(*v4, (Version{1, 2, 3, 45}));
    CHECK_EQ(v4->ToString(), std::string("1.2.3.45"));
}

TEST_CASE("Version", "rejects invalid strings, empty pieces, and non-numeric tags") {
    CHECK_FALSE(Version::Parse("").has_value());
    CHECK_FALSE(Version::Parse("v").has_value());
    CHECK_FALSE(Version::Parse("latest").has_value());
    CHECK_FALSE(Version::Parse("1..2").has_value());
    CHECK_FALSE(Version::Parse(".1.2").has_value());
    CHECK_FALSE(Version::Parse("1.2.").has_value());
    CHECK_FALSE(Version::Parse("1.2.3-beta").has_value());
    CHECK_FALSE(Version::Parse("2025-10-22").has_value());
    CHECK_FALSE(Version::Parse("1.2.3.4.5").has_value());
    CHECK_FALSE(Version::Parse("1.2.3.4.").has_value());
}

TEST_CASE("Version", "compares lexicographically across all four parts") {
    CHECK_TRUE((Version{0, 9, 0, 17}) < (Version{0, 9, 0, 18}));
    CHECK_TRUE((Version{0, 9, 0, 99}) < (Version{0, 9, 1, 0}));
    CHECK_TRUE((Version{0, 9, 9, 9}) < (Version{1, 0, 0, 0}));
    CHECK_EQ((Version{1, 2, 0, 0}), *Version::Parse("1.2"));
}
