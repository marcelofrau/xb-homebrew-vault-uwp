#include "pch.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#define SPDLOG_HEADER_ONLY
#define SPDLOG_USE_STD_FORMAT
#define SPDLOG_NO_TLS
#define SPDLOG_DISABLE_DEFAULT_LOGGER
#include <spdlog/sinks/base_sink.h>
#include <spdlog/spdlog.h>

#include "miniz/miniz.h"

#include <fileapifromapp.h>

#include <algorithm>
#include <cstdarg>
#include <deque>
#include <memory>
#include <mutex>

namespace xbv::log {

namespace {

constexpr size_t kRingCap = 2000;

std::string MakeTimestampStamp(uint32_t seq) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64];
    // Fixed-width YYYYMMDD-HHMMSS-mmm-ss format guarantees strictly chronological
    // lexicographical sorting for archive pruning across rapid rotations/restarts.
    snprintf(buf, sizeof(buf), "xbvault-%04u%02u%02u-%02u%02u%02u-%03u-%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
             st.wMinute, st.wSecond, st.wMilliseconds, static_cast<unsigned>(seq % 100u));
    return buf;
}

bool CompressToZip(const std::wstring& srcLogPath, const std::wstring& dstZipPath, const std::string& innerEntryName) {
    std::string raw;
    if (!paths::ReadFileBytes(srcLogPath, raw) || raw.empty()) return false;

    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, raw.size() / 4 + 1024)) return false;
    bool ok = mz_zip_writer_add_mem(&zip, innerEntryName.c_str(), raw.data(), raw.size(), MZ_BEST_COMPRESSION) != 0;
    void* outBuf = nullptr;
    size_t outSize = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&zip, &outBuf, &outSize) != 0;
    mz_zip_writer_end(&zip);

    bool wrote = false;
    if (ok && outBuf && outSize > 0) {
        wrote = paths::WriteFileBytesAtomic(dstZipPath,
                                            std::string_view(static_cast<const char*>(outBuf), outSize));
    }
    if (outBuf) mz_free(outBuf);
    return wrote;
}

void PruneOldArchives(const std::wstring& dir, size_t maxArchives) {
    std::vector<std::wstring> archives;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExFromAppW((dir + L"\\xbvault-*.zip").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                       nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            archives.emplace_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (archives.size() <= maxArchives) return;
    std::sort(archives.begin(), archives.end());  // YYYYMMDD-HHMMSS sorts chronologically
    const size_t removeCount = archives.size() - maxArchives;
    for (size_t i = 0; i < removeCount; ++i) paths::DeleteFilePath(dir + L"\\" + archives[i]);
}

// Custom spdlog sink: writes via CreateFile2FromAppW (works on both LocalState and USB E:\),
// flushes every record for Xbox crash safety, rotates by size & session, and compresses
// rotated logs into .zip archives using miniz.
class ZipRotatingFileSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    ZipRotatingFileSink(std::wstring dir, size_t maxFileBytes, size_t maxArchives)
        : m_dir(std::move(dir)),
          m_activePath(m_dir + L"\\xbvault.log"),
          m_maxFileBytes((std::max)(maxFileBytes, size_t{512})),
          m_maxArchives((std::max)(maxArchives, size_t{1})) {
        paths::EnsureDirectory(m_dir);
        // Archive any non-empty log from the previous session right away.
        if (paths::FileSize(m_activePath) > 0) ArchiveActiveLocked();
        OpenFreshLocked();
    }

    ~ZipRotatingFileSink() override { CloseLocked(); }

    const std::wstring& Dir() const { return m_dir; }
    const std::wstring& ActivePath() const { return m_activePath; }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        spdlog::memory_buf_t formatted;
        formatter_->format(msg, formatted);
        const size_t bytes = formatted.size();
        if (bytes == 0) return;

        if (m_handle == INVALID_HANDLE_VALUE) OpenFreshLocked();
        if (m_handle == INVALID_HANDLE_VALUE) return;

        if (m_written > 0 && m_written + bytes > m_maxFileBytes) {
            CloseLocked();
            ArchiveActiveLocked();
            OpenFreshLocked();
            if (m_handle == INVALID_HANDLE_VALUE) return;
        }

        DWORD wrote = 0;
        if (WriteFile(m_handle, formatted.data(), static_cast<DWORD>(bytes), &wrote, nullptr)) {
            m_written += wrote;
        }
    }

    void flush_() override {
        if (m_handle != INVALID_HANDLE_VALUE) FlushFileBuffers(m_handle);
    }

private:
    void OpenFreshLocked() {
        // Share read+write so Xbox Device Portal and diagnostic tools can read xbvault.log live.
        m_handle = CreateFile2FromAppW(m_activePath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       CREATE_ALWAYS, nullptr);
        m_written = 0;
    }

    void CloseLocked() {
        if (m_handle != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(m_handle);
            CloseHandle(m_handle);
            m_handle = INVALID_HANDLE_VALUE;
        }
    }

    void ArchiveActiveLocked() {
        std::string stem;
        std::wstring zipPath;
        for (int attempt = 0; attempt < 1000; ++attempt) {
            stem = MakeTimestampStamp(m_seq++);
            zipPath = m_dir + L"\\" + paths::ToWide(stem) + L".zip";
            if (!paths::FileExists(zipPath)) break;
        }
        if (CompressToZip(m_activePath, zipPath, stem + ".log")) {
            paths::DeleteFilePath(m_activePath);
            PruneOldArchives(m_dir, m_maxArchives);
        }
    }

    std::wstring m_dir;
    std::wstring m_activePath;
    size_t m_maxFileBytes;
    size_t m_maxArchives;
    HANDLE m_handle = INVALID_HANDLE_VALUE;
    size_t m_written = 0;
    uint32_t m_seq = 0;
};

// In-memory ring buffer (for REST probe /api/logs) + guarded OutputDebugStringA.
class RingAndDebugSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    std::vector<std::string> Tail(size_t maxLines) {
        std::lock_guard lock(mutex_);
        const size_t n = m_ring.size();
        const size_t count = (std::min)(n, maxLines);
        std::vector<std::string> out;
        out.reserve(count);
        for (size_t i = n - count; i < n; ++i) out.push_back(m_ring[i]);
        return out;
    }

    void Clear() {
        std::lock_guard lock(mutex_);
        m_ring.clear();
    }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        spdlog::memory_buf_t formatted;
        formatter_->format(msg, formatted);
        std::string line(formatted.data(), formatted.size());
        if (m_ring.size() >= kRingCap) m_ring.pop_front();
        m_ring.push_back(line);
        // Tile-launch kill rule: never call OutputDebugString without a debugger.
        if (IsDebuggerPresent()) OutputDebugStringA(line.c_str());
    }

    void flush_() override {}

private:
    std::deque<std::string> m_ring;
};

std::mutex g_stateMutex;
std::shared_ptr<spdlog::logger> g_logger;
std::shared_ptr<RingAndDebugSink> g_ringSink;
std::wstring g_logDir;
std::wstring g_logFile;

spdlog::level::level_enum ParseLevel(std::string_view level) {
    if (level == "DEBUG" || level == "debug") return spdlog::level::debug;
    if (level == "WARN" || level == "warn") return spdlog::level::warn;
    if (level == "ERROR" || level == "error") return spdlog::level::err;
    if (level == "TRACE" || level == "trace") return spdlog::level::trace;
    return spdlog::level::info;
}

void EnsureRingOnlyLoggerLocked() {
    if (g_logger) return;
    g_ringSink = std::make_shared<RingAndDebugSink>();
    g_logger = std::make_shared<spdlog::logger>("xbvault", g_ringSink);
    g_logger->set_level(spdlog::level::debug);
    g_logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [t:%t] %v");
}

}  // namespace

void Init() { Init(paths::ActiveLogsDir(), kDefaultMaxFileBytes, kDefaultMaxArchives); }

void Init(const std::wstring& logDir, size_t maxFileBytes, size_t maxArchives) {
    std::lock_guard lock(g_stateMutex);
    if (g_logger) {
        g_logger->flush();
        g_logger.reset();
    }
    if (!g_ringSink) g_ringSink = std::make_shared<RingAndDebugSink>();

    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(g_ringSink);
    if (!logDir.empty()) {
        auto fileSink = std::make_shared<ZipRotatingFileSink>(logDir, maxFileBytes, maxArchives);
        g_logDir = fileSink->Dir();
        g_logFile = fileSink->ActivePath();
        sinks.push_back(std::move(fileSink));
    } else {
        g_logDir.clear();
        g_logFile.clear();
    }
    g_logger = std::make_shared<spdlog::logger>("xbvault", sinks.begin(), sinks.end());
    g_logger->set_level(spdlog::level::debug);
    g_logger->flush_on(spdlog::level::debug);
    g_logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [t:%t] %v");
}

void Flush() {
    std::shared_ptr<spdlog::logger> logger;
    {
        std::lock_guard lock(g_stateMutex);
        logger = g_logger;
    }
    if (logger) logger->flush();
}

void Shutdown() {
    std::lock_guard lock(g_stateMutex);
    if (g_logger) {
        g_logger->flush();
        g_logger.reset();
    }
    g_logDir.clear();
    g_logFile.clear();
}

void Write(std::string_view level, std::string_view message) {
    std::shared_ptr<spdlog::logger> logger;
    {
        std::lock_guard lock(g_stateMutex);
        EnsureRingOnlyLoggerLocked();
        logger = g_logger;
    }
    logger->log(ParseLevel(level), "{}", message);
}

std::vector<std::string> Tail(size_t maxLines) {
    std::shared_ptr<RingAndDebugSink> ring;
    {
        std::lock_guard lock(g_stateMutex);
        ring = g_ringSink;
    }
    return ring ? ring->Tail(maxLines) : std::vector<std::string>{};
}

std::wstring CurrentLogDir() {
    std::lock_guard lock(g_stateMutex);
    return g_logDir;
}

std::wstring CurrentLogFile() {
    std::lock_guard lock(g_stateMutex);
    return g_logFile;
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
