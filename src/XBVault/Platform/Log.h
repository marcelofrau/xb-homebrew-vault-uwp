// Crash-safe file logger.
//
// Rules (see docs/platform-rules.md):
// - OutputDebugString only when IsDebuggerPresent(): an unconditional call kills
//   a tile-launched app on retail Xbox.
// - The log file is unbuffered (_IONBF) so the last line survives a crash.
#pragma once

#include <string>
#include <string_view>

namespace xbv::log {

// Opens LocalState\logs\xbvault.log (truncated on each launch).
void Init();
void Shutdown();

void Write(std::string_view level, std::string_view message);
std::string Format(const char* fmt, ...);
// Returns the last `maxLines` log entries from the in-memory ring buffer.
std::vector<std::string> Tail(size_t maxLines = 200);

}  // namespace xbv::log

#define XBV_LOG_INFO(...) ::xbv::log::Write("INFO", ::xbv::log::Format(__VA_ARGS__))
#define XBV_LOG_WARN(...) ::xbv::log::Write("WARN", ::xbv::log::Format(__VA_ARGS__))
#define XBV_LOG_ERROR(...) ::xbv::log::Write("ERROR", ::xbv::log::Format(__VA_ARGS__))
