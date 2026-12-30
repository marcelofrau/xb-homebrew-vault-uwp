#include "pch.h"
#include "Platform/Zip.h"
#include "Core/AssetClassifier.h"
#include "Platform/Log.h"
#include "Platform/Paths.h"

#include "miniz/miniz.h"

namespace xbv::zip {

namespace {

bool IsWantedEntry(const std::string& entryName) {
    const core::PackageKind k = core::KindFromFileName(entryName);
    if (k != core::PackageKind::Package && k != core::PackageKind::Bundle) return false;
    std::string lower = entryName;
    for (char& c : lower) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    // Dependency folders for other architectures are useless on Xbox.
    for (const char* bad : {"/arm/", "/arm64/", "/x86/", "\\arm\\", "\\arm64\\", "\\x86\\"})
        if (lower.find(bad) != std::string::npos) return false;
    return true;
}

std::string BaseName(const std::string& entry) {
    const size_t slash = entry.find_last_of("/\\");
    return slash == std::string::npos ? entry : entry.substr(slash + 1);
}

}  // namespace

Extracted ExtractPackages(const std::wstring& zipPath, const std::wstring& destDir) {
    Extracted out;
    FILE* in = nullptr;
    if (_wfopen_s(&in, zipPath.c_str(), L"rb") != 0 || !in) {
        out.error = "cannot open zip";
        return out;
    }
    _fseeki64(in, 0, SEEK_END);
    const auto size = static_cast<mz_uint64>(_ftelli64(in));
    _fseeki64(in, 0, SEEK_SET);

    mz_zip_archive zip{};
    if (!mz_zip_reader_init_cfile(&zip, in, size, 0)) {
        out.error = "not a valid zip";
        fclose(in);
        return out;
    }

    paths::EnsureDirectory(destDir);
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        const std::string name = st.m_filename;
        if (!IsWantedEntry(name)) continue;

        const std::wstring target = destDir + L"\\" + paths::ToWide(BaseName(name));
        FILE* outFile = nullptr;
        if (_wfopen_s(&outFile, target.c_str(), L"wb") != 0 || !outFile) {
            out.error = "cannot write " + BaseName(name);
            break;
        }
        const bool ok = mz_zip_reader_extract_to_cfile(&zip, i, outFile, 0) != 0;
        fclose(outFile);
        if (!ok) {
            DeleteFileW(target.c_str());
            out.error = "extract failed: " + name;
            break;
        }
        out.files.push_back(target);
    }

    mz_zip_reader_end(&zip);
    fclose(in);
    out.ok = out.error.empty() && !out.files.empty();
    if (out.error.empty() && out.files.empty()) out.error = "zip contains no .msix/.appx package";
    XBV_LOG_INFO("zip: %zu package file(s) extracted%s%s", out.files.size(), out.error.empty() ? "" : ", error: ",
                 out.error.c_str());
    return out;
}

bool ReadEntry(const std::wstring& zipPath, const char* entryName, std::string& out, size_t maxBytes) {
    FILE* in = nullptr;
    if (_wfopen_s(&in, zipPath.c_str(), L"rb") != 0 || !in) return false;
    _fseeki64(in, 0, SEEK_END);
    const auto size = static_cast<mz_uint64>(_ftelli64(in));
    _fseeki64(in, 0, SEEK_SET);
    mz_zip_archive zip{};
    bool ok = false;
    if (mz_zip_reader_init_cfile(&zip, in, size, 0)) {
        const int idx = mz_zip_reader_locate_file(&zip, entryName, nullptr, 0);  // flags 0 = case-insensitive
        mz_zip_archive_file_stat st{};
        if (idx >= 0 && mz_zip_reader_file_stat(&zip, static_cast<mz_uint>(idx), &st) && st.m_uncomp_size <= maxBytes) {
            out.resize(static_cast<size_t>(st.m_uncomp_size));
            ok = mz_zip_reader_extract_to_mem(&zip, static_cast<mz_uint>(idx), out.data(), out.size(), 0) != 0;
        }
        mz_zip_reader_end(&zip);
    }
    fclose(in);
    return ok;
}

}  // namespace xbv::zip
