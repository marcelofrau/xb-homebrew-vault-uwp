// Windows.Web.Http wrapper. Blocking calls: use from worker threads ONLY.
//
// C++/WinRT asserts if .get() runs on the ASTA UI thread, and a blocked UI
// thread is what the tile-launch watchdog kills (docs/platform-rules.md).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace xbv::net {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct Response {
    bool ok = false;           // transport ok AND 2xx
    uint32_t status = 0;       // HTTP status (0 = transport error)
    std::string body;          // GetString only
    std::string finalUrl;      // after redirects
    std::string contentType;
    std::string fileName;      // from Content-Disposition, when present
    std::string error;         // human readable, for logs and the UI
};

// Return false to cancel.
using Progress = std::function<bool(uint64_t done, uint64_t total)>;

// `userAgent` overrides the default User-Agent (empty = default). `textOnly` sends the request with
// ResponseHeadersRead and only reads the body when the content type is empty/text/html/json/xml, so
// probing a link that turns out to be a big binary never buffers it (status, finalUrl, fileName are
// filled either way).
Response GetString(const std::string& url, const Headers& headers = {}, const std::string& userAgent = {},
                   bool textOnly = false);

// Streams the body to `path` (overwrites). Never buffers the whole file in RAM.
Response DownloadToFile(const std::string& url, const std::wstring& path, const Progress& progress,
                        const Headers& headers = {}, const std::string& userAgent = {});

const std::string& UserAgent();

}  // namespace xbv::net
