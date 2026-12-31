#include "pch.h"
#include "TestRunner.h"
#include "Core/Playlist.h"

using namespace xbv::core;

TEST_CASE("Playlist", "advances in sequence and wraps back to the first track") {
    CHECK_EQ(NextTrackIndex(0, 3), 1);
    CHECK_EQ(NextTrackIndex(1, 3), 2);
    CHECK_EQ(NextTrackIndex(2, 3), 0);  // repeat the whole playlist forever
    CHECK_EQ(NextTrackIndex(0, 1), 0);  // single track repeats itself
}

TEST_CASE("Playlist", "recovers from out-of-range indices and empty playlists") {
    CHECK_EQ(NextTrackIndex(-1, 3), 0);
    CHECK_EQ(NextTrackIndex(99, 3), 0);
    CHECK_EQ(NextTrackIndex(0, 0), -1);
    CHECK_EQ(NextTrackIndex(5, -2), -1);
}

TEST_CASE("Playlist", "recognises decodable music files case-insensitively") {
    CHECK_TRUE(IsMusicFileName("bgmusic_01.m4a"));
    CHECK_TRUE(IsMusicFileName("Song.MP3"));
    CHECK_TRUE(IsMusicFileName("loop.wav"));
    CHECK_TRUE(IsMusicFileName("a.WMA"));
    CHECK_TRUE(IsMusicFileName("a.aac"));
    CHECK_FALSE(IsMusicFileName("cover.jpg"));
    CHECK_FALSE(IsMusicFileName("notes.txt"));
    CHECK_FALSE(IsMusicFileName("noextension"));
}

TEST_CASE("Playlist", "sorts names case-insensitively and derives display names") {
    std::vector<std::string> names = {"bgmusic_03.m4a", "BGMUSIC_01.m4a", "bgmusic_02.m4a"};
    SortPlaylistNames(names);
    CHECK_EQ(names[0], std::string("BGMUSIC_01.m4a"));
    CHECK_EQ(names[1], std::string("bgmusic_02.m4a"));
    CHECK_EQ(names[2], std::string("bgmusic_03.m4a"));

    CHECK_EQ(TrackDisplayName("bgmusic_01.m4a"), std::string("bgmusic_01"));
    CHECK_EQ(TrackDisplayName("no_ext"), std::string("no_ext"));
}
