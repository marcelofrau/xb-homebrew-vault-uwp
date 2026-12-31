// Structured crash-safe logger backed by spdlog with size/session rotation and
// miniz .zip compression.
//
// Rules (see docs/platform-rules.md):
// - OutputDebugString only when IsDebuggerPresent(): an unconditional call kills
//   a tile-launched app on retail Xbox.
// - Every log record flushes to disk immediately so the last line survives a crash.
// - Uses *FromAppW I/O so logs write cleanly to both <USB>:\xb-vault\logs and LocalState\logs.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xbv::log {

constexpr size_t kDefaultMaxFileBytes = 2u * 1024u * 1024u;  // 2 MiB active log before rotation
constexpr size_t kDefaultMaxArchives = 10u;                  // keep newest 10 compressed .zip archives

// Opens paths::ActiveLogsDir()\xbvault.log, archiving any previous session log as a .zip.
void Init();
// Explicit directory/threshold overload (used by unit tests and custom log paths).
void Init(const std::wstring& logDir, size_t maxFileBytes = kDefaultMaxFileBytes,
          size_t maxArchives = kDefaultMaxArchives);
void Flush();
void Shutdown();

void Write(std::string_view level, std::string_view message);
std::string Format(const char* fmt, ...);

// Returns the last `maxLines` formatted log entries from the in-memory ring buffer.
std::vector<std::string> Tail(size_t maxLines = 200);
std::wstring CurrentLogDir();
std::wstring CurrentLogFile();

}  // namespace xbv::log

#define XBV_LOG_DEBUG(...) ::xbv::log::Write("DEBUG", ::xbv::log::Format(__VA_ARGS__))
#define XBV_LOG_INFO(...) ::xbv::log::Write("INFO", ::xbv::log::Format(__VA_ARGS__))
#define XBV_LOG_WARN(...) ::xbv::log::Write("WARN", ::xbv::log::Format(__VA_ARGS__))
#define XBV_LOG_ERROR(...) ::xbv::log::Write("ERROR", ::xbv::log::Format(__VA_ARGS__))
