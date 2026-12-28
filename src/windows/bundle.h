#pragma once

// Windows x64 bundle reader. The portable and single-file editions use the same
// launcher. Only the single-file EXE contains resource 411 (scripts/onefile.py).
#include <bcrypt.h>
#include <compressapi.h>
#include <shlobj.h>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <system_error>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

namespace bundle {
namespace fs = std::filesystem;
using Bytes = std::span<const unsigned char>;
using Digest = std::array<unsigned char, 32>;
struct Failure { std::wstring message; };
[[noreturn]] inline void invalid() {
    throw Failure{L"单文件版校验失败。请重新从项目发布页下载，或使用完整解压的 ZIP 版。"};
}
inline std::wstring hex(const Digest& hash) {
    std::wstring value;
    for (const auto b : hash) {
        value += L"0123456789abcdef"[b >> 4];
        value += L"0123456789abcdef"[b & 15];
    }
    return value;
}

struct Hasher {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    Hasher() {
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            invalid();
    }
    ~Hasher() { BCryptCloseAlgorithmProvider(algorithm, 0); }
    Digest operator()(Bytes data) const {
        Digest result{};
        if (BCryptHash(algorithm, nullptr, 0, const_cast<PUCHAR>(data.data()),
                       static_cast<ULONG>(data.size()), result.data(), 32) < 0)
            invalid();
        return result;
    }
};

struct Reader {
    Bytes remaining;
    Bytes take(size_t count) {
        if (remaining.size() < count) invalid();
        const auto value = remaining.first(count);
        remaining = remaining.subspan(count);
        return value;
    }
    template<class T> T read() {
        T result{};
        std::memcpy(&result, take(sizeof(T)).data(), sizeof(T));
        return result;
    }
};

struct Entry {
    fs::path name;
    DWORD size;
    DWORD method;
    Digest expected;
    Bytes compressed;
};

inline fs::path relativeName(Bytes name) {
    if (name.empty() || name.size() > 1024) invalid();
    std::wstring text(name.size(), L'\0');
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        reinterpret_cast<const char*>(name.data()), static_cast<int>(name.size()),
        text.data(), static_cast<int>(text.size()));
    if (!n) invalid();
    text.resize(n);
    if (text.find_first_of(L"\\:*?\"<>|") != std::wstring::npos ||
        text.find(L'\0') != std::wstring::npos || text.front() == L'/' ||
        text.find(L"//") != std::wstring::npos) invalid();
    fs::path path(text);
    for (const auto& part : path) {
        if (part.empty() || part.native().back() == L'.' || part.native().back() == L' ') invalid();
    }
    return path.make_preferred();
}

struct Package {
    std::vector<Entry> files;
    std::wstring key;

    Package(HRSRC resource, const Hasher& hash) {
        const DWORD size = SizeofResource(nullptr, resource);
        const auto data = static_cast<const unsigned char*>(LockResource(LoadResource(nullptr, resource)));
        if (!data || size < 56) invalid();
        Reader r{{data, size}};
        if (std::memcmp(r.take(8).data(), "MYGIS2PK", 8)) invalid();
        const auto fingerprint = r.read<Digest>();
        if (hash(r.remaining) != fingerprint) invalid();
        const auto major = r.read<DWORD>(), minor = r.read<DWORD>(), patch = r.read<DWORD>();
        key = std::to_wstring(major) + L"." + std::to_wstring(minor) + L"." +
              std::to_wstring(patch) + L"-" + hex(fingerprint).substr(0, 20);
        const DWORD count = r.read<DWORD>();
        if (count == 0 || count > 10000) invalid();
        size_t total = 0;
        for (DWORD i = 0; i < count; ++i) {
            const auto length = r.read<DWORD>(), raw = r.read<DWORD>();
            const auto stored = r.read<DWORD>(), method = r.read<DWORD>();
            total += raw;
            if (raw > 512u * 1024 * 1024 || total > 2048ull * 1024 * 1024 ||
                !(method == COMPRESS_ALGORITHM_LZMS || (!method && raw == stored))) invalid();
            const auto expected = r.read<Digest>();
            auto path = relativeName(r.take(length));
            files.push_back({path, raw, method, expected, r.take(stored)});
        }
        if (!r.remaining.empty()) invalid();
    }
};

inline bool realDirectory(const fs::path& path) {
    const auto flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES &&
        (flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
}

inline fs::path cacheRoot() {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &local)))
        throw Failure{L"找不到本地应用数据目录。请使用 ZIP 版。"};
    fs::path path(local);
    CoTaskMemFree(local);
    for (const auto part : {L"MYGIS", L"Desktop", L"runtime"}) {
        path /= part;
        fs::create_directory(path);
        if (!realDirectory(path)) throw Failure{L"运行库目录不可用，请使用 ZIP 版。\n" + path.wstring()};
    }
    return path;
}

// Verify files on each launch. Leave a damaged cache untouched and prepare a new
// sibling. A modified copy is always usable directly via its own portable launcher.
inline bool valid(const fs::path& base, const Package& package, const Hasher& hash) {
    if (!realDirectory(base)) return false;
    std::vector<unsigned char> buffer;
    for (const auto& file : package.files) {
        const auto path = base / file.name;
        const auto flags = GetFileAttributesW(path.c_str());
        if (flags == INVALID_FILE_ATTRIBUTES || (flags & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
            return false;
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input || input.tellg() != static_cast<std::streamoff>(file.size)) return false;
        buffer.resize(file.size);
        input.seekg(0);
        if (file.size) input.read(reinterpret_cast<char*>(buffer.data()), file.size);
        if (!input || hash(buffer) != file.expected) return false;
    }
    return true;
}

struct Progress {
    bool initialized = false;
    IProgressDialog* dialog = nullptr;
    explicit Progress(bool silent) {
        if (silent) return;
        initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        if (initialized && SUCCEEDED(CoCreateInstance(CLSID_ProgressDialog, nullptr, CLSCTX_INPROC_SERVER,
                                                     IID_PPV_ARGS(&dialog)))) {
            dialog->SetTitle(L"MYGIS 2.0");
            dialog->SetLine(1, L"正在准备离线运行库，完成后将自动打开地图。", FALSE, nullptr);
            dialog->StartProgressDialog(nullptr, nullptr, PROGDLG_NOTIME | PROGDLG_NOCANCEL, nullptr);
        }
    }
    ~Progress() {
        if (dialog) { dialog->StopProgressDialog(); dialog->Release(); }
        if (initialized) CoUninitialize();
    }
    void update(size_t i, size_t total) {
        if (dialog) dialog->SetProgress64(i, total);
    }
};

inline void extract(const fs::path& base, const Package& package, const Hasher& hash, bool silent) {
    Progress progress(silent);
    std::vector<unsigned char> buffer;
    size_t done = 0;
    for (const auto& file : package.files) {
        Bytes data = file.compressed;
        if (file.method) {
            buffer.resize(file.size);
            DECOMPRESSOR_HANDLE handle = nullptr;
            if (!CreateDecompressor(file.method, nullptr, &handle)) invalid();
            size_t size = 0;
            BOOL result = Decompress(handle, const_cast<PUCHAR>(data.data()), data.size(),
                                     buffer.data(), buffer.size(), &size);
            CloseDecompressor(handle);
            if (!result || size != file.size) invalid();
            data = buffer;
        }
        if (hash(data) != file.expected) invalid();
        const auto target = base / file.name;
        fs::create_directories(target.parent_path());
        HANDLE output = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (output == INVALID_HANDLE_VALUE)
            throw Failure{L"无法创建运行库文件。请检查磁盘空间和目录写入权限，或改用 ZIP 版。\n" + target.wstring()};
        DWORD written = 0;
        BOOL ok = WriteFile(output, data.data(), file.size, &written, nullptr);
        if (!CloseHandle(output) || !ok || written != file.size)
            throw Failure{L"写入运行库失败。请检查磁盘空间后重试。"};
        progress.update(++done, package.files.size());
    }
}

inline fs::path prepare(HRSRC resource, bool silent) {
    Hasher hash;
    const Package package(resource, hash);
    const auto root = cacheRoot();
    for (int attempt = 0; attempt < 10; ++attempt) {
        auto path = root / package.key;
        if (attempt) path += L"-" + std::to_wstring(attempt);
        if (fs::exists(path)) {
            if (valid(path, package, hash)) return path;
            continue;
        }
        const auto temp = root / (L"preparing-" + std::to_wstring(GetCurrentProcessId()) +
                                  L"-" + std::to_wstring(GetTickCount64()));
        if (!fs::create_directory(temp)) continue;
        // Publish only a complete directory. Concurrent launches may race to
        // rename, but cannot overwrite the winner or use half-written libraries.
        struct Cleanup {
            fs::path path;
            ~Cleanup() {
                if (path.empty()) return;
                std::error_code ignored;
                fs::remove_all(path, ignored);
            }
        } cleanup{temp};
        extract(temp, package, hash, silent);
        if (MoveFileW(temp.c_str(), path.c_str())) {
            cleanup.path.clear();
            return path;
        }
        if (valid(path, package, hash)) return path;
        throw Failure{L"无法启用离线运行库。请检查目录权限或使用 ZIP 版。\n" + root.wstring()};
    }
    throw Failure{L"已有运行库损坏，请关闭 MYGIS，检查下列目录或使用 ZIP 版。\n" + root.wstring()};
}
} // namespace bundle
