// Pure C++ soundtrack playlist helpers (no WinRT / Win32).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace xbv::core {

// Index of the track that plays after `current`, wrapping around so the whole
// playlist repeats forever. Out-of-range input restarts from the first track;
// an empty playlist returns -1.
int NextTrackIndex(int current, int count);

// True for file names the soundtrack engine can decode (case-insensitive extension).
bool IsMusicFileName(std::string_view fileName);

// Sorts file names in a stable, case-insensitive order (bgmusic_01, bgmusic_02, ...).
void SortPlaylistNames(std::vector<std::string>& names);

// "bgmusic_01.m4a" -> "bgmusic_01".
std::string TrackDisplayName(std::string_view fileName);

}  // namespace xbv::core
