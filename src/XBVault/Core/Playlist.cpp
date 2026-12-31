#include "pch.h"
#include "Core/Playlist.h"

#include <algorithm>

namespace xbv::core {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

int NextTrackIndex(int current, int count) {
    if (count <= 0) return -1;
    if (current < 0 || current + 1 >= count) return 0;
    return current + 1;
}

bool IsMusicFileName(std::string_view fileName) {
    const size_t dot = fileName.find_last_of('.');
    if (dot == std::string_view::npos) return false;
    const std::string ext = Lower(fileName.substr(dot));
    return ext == ".m4a" || ext == ".mp3" || ext == ".wav" || ext == ".wma" || ext == ".aac";
}

void SortPlaylistNames(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
}

std::string TrackDisplayName(std::string_view fileName) {
    const size_t dot = fileName.find_last_of('.');
    return std::string(dot == std::string_view::npos ? fileName : fileName.substr(0, dot));
}

}  // namespace xbv::core
