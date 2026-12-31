#include "pch.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include <cstdarg>
#include <deque>

namespace xbv::log {

namespace {
constexpr size_t kRingCap = 1000;
std::mutex g_mutex;
FILE* g_file = nullptr;
std::deque<std::string> g_ring;
}  // namespace

void Init() {
    std::lock_guard lock(g_mutex);
    if (g_file) return;
    const std::wstring dir = paths::LocalState() + L"\\logs";
    paths::EnsureDirectory(dir);
    const std::wstring file = dir + L"\\xbvault.log";
    if (_wfopen_s(&g_file, file.c_str(), L"wb") == 0 && g_file) {
        // Unbuffered: every line hits the disk before a possible crash.
        setvbuf(g_file, nullptr, _IONBF, 0);
    }
}

void Shutdown() {
    std::lock_guard lock(g_mutex);
    if (g_file) {
        fclose(g_file);
        g_file = nullptr;
    }
}

void Write(std::string_view level, std::string_view message) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "%02u:%02u:%02u.%03u [%.*s] ", st.wHour, st.wMinute, st.wSecond,
             st.wMilliseconds, static_cast<int>(level.size()), level.data());
    std::string line = prefix;
    line.append(message);
    line.push_back('\n');

    std::lock_guard lock(g_mutex);
    if (g_ring.size() >= kRingCap) g_ring.pop_front();
    g_ring.push_back(line);
    if (g_file) fwrite(line.data(), 1, line.size(), g_file);
    // Tile-launch kill rule: never call OutputDebugString without a debugger.
    if (IsDebuggerPresent()) OutputDebugStringA(line.c_str());
}

std::vector<std::string> Tail(size_t maxLines) {
    std::lock_guard lock(g_mutex);
    const size_t n = g_ring.size();
    const size_t count = (std::min)(n, maxLines);
    std::vector<std::string> out;
    out.reserve(count);
    for (size_t i = n - count; i < n; ++i) out.push_back(g_ring[i]);
    return out;
}

std::string Format(const char* fmt, ...) {
    char stackBuf[1024];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    va_end(args);
    if (n < 0) return {};
    if (static_cast<size_t>(n) < sizeof(stackBuf)) return std::string(stackBuf, static_cast<size_t>(n));

    std::string big(static_cast<size_t>(n) + 1, '\0');
    va_start(args, fmt);
    vsnprintf(big.data(), big.size(), fmt, args);
    va_end(args);
    big.resize(static_cast<size_t>(n));
    return big;
}

}  // namespace xbv::log
