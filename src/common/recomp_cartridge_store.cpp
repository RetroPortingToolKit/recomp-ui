// recomp_cartridge_store.cpp - the per-user cartridge library (see
// recomp_cartridge_store.h for the contract and the file format).
#include "recomp_cartridge_store.h"
#include "sha256.h"

#if defined(LNG_SDL3)
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;

constexpr const char *kHeader = RECOMP_CARTRIDGE_STORE_FORMAT;
constexpr const char *kHeaderFamily = "N64-GB-CARTRIDGES-";
constexpr const char *kOwnPrefix = "sha256:";
constexpr uint64_t kStoreLimit = 16u * 1024 * 1024;     // a store larger than this is not one
constexpr uint64_t kFileLimit = 256u * 1024 * 1024;     // largest file this library verifies
constexpr auto kProbeLimit = std::chrono::milliseconds(2000);
constexpr auto kHashLimit = std::chrono::milliseconds(15000);
constexpr auto kLockLimit = std::chrono::milliseconds(5000);

// One process-wide lock: this process's store operations and hash cache.
std::mutex g_mutex;

void warn(const std::string &message) {
    static std::mutex said_mutex;
    static std::set<std::string> said;
    std::lock_guard<std::mutex> guard(said_mutex);
    if (said.insert(message).second)
        std::fprintf(stderr, "[recomp-ui] cartridge library: %s\n", message.c_str());
}

fs::path from_utf8(const std::string &text) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(text.begin(), text.end()));
#else
    return fs::u8path(text);
#endif
}

std::string to_utf8(const fs::path &path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

bool hex64(const char *text, std::string *out) {
    if (!text || std::strlen(text) != 64) return false;
    std::string lower(text);
    for (auto &c : lower) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    if (out) *out = lower;
    return true;
}

bool line_safe(const std::string &text) {
    return text.find_first_of("\t\r\n") == std::string::npos;
}

std::string one_line(const char *text) {
    std::string out = text ? text : "";
    for (auto &c : out)
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return out;
}

// Run `work` on a helper thread; give up waiting after `limit`. A path on a
// drive or share that does not answer never holds the caller (the helper is
// left to finish on its own).
template <class Result, class Work>
bool within(std::chrono::milliseconds limit, Work work, Result *out) {
    struct Shared {
        std::mutex mutex;
        std::condition_variable done_signal;
        bool done = false;
        Result value{};
    };
    auto shared = std::make_shared<Shared>();
    try {
        std::thread([shared, work]() mutable {
#ifdef _WIN32
            // Removable media with nothing inserted must not raise a system dialog.
            DWORD previous = 0;
            SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &previous);
#endif
            Result value{};
            try { value = work(); } catch (...) {}
            std::lock_guard<std::mutex> guard(shared->mutex);
            shared->value = std::move(value);
            shared->done = true;
            shared->done_signal.notify_all();
        }).detach();
    } catch (...) {
        return false;
    }
    std::unique_lock<std::mutex> lock(shared->mutex);
    if (!shared->done_signal.wait_for(lock, limit, [&] { return shared->done; })) return false;
    *out = std::move(shared->value);
    return true;
}

enum class Presence { Present, NotFile, Missing, Unreachable };
struct Probe {
    Presence presence = Presence::Unreachable;
    uint64_t size = 0, time = 0;
};

Probe probe_now(const fs::path &file) {
    Probe result;
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data)) {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            result.presence = Presence::NotFile;
            return result;
        }
        result.presence = Presence::Present;
        result.size = (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        result.time = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
        return result;
    }
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        const DWORD parent = GetFileAttributesW(file.parent_path().c_str());
        result.presence = parent != INVALID_FILE_ATTRIBUTES && (parent & FILE_ATTRIBUTE_DIRECTORY)
                              ? Presence::Missing : Presence::Unreachable;
    }
    return result;
#else
    struct stat data{};
    if (::stat(file.c_str(), &data) == 0) {
        if (!S_ISREG(data.st_mode)) {
            result.presence = Presence::NotFile;
            return result;
        }
        result.presence = Presence::Present;
        result.size = uint64_t(data.st_size);
#if defined(__APPLE__)
        result.time = uint64_t(data.st_mtimespec.tv_sec) * 1000000000u + uint64_t(data.st_mtimespec.tv_nsec);
#else
        result.time = uint64_t(data.st_mtim.tv_sec) * 1000000000u + uint64_t(data.st_mtim.tv_nsec);
#endif
        return result;
    }
    if (errno == ENOENT || errno == ENOTDIR) {
        struct stat parent{};
        result.presence = ::stat(file.parent_path().c_str(), &parent) == 0 && S_ISDIR(parent.st_mode)
                              ? Presence::Missing : Presence::Unreachable;
    }
    return result;
#endif
}

Probe probe(const fs::path &file) {
#ifdef _WIN32
    // A drive letter that is not mounted answers at once, without touching it.
    const std::wstring &text = file.native();
    if (text.size() >= 2 && text[1] == L':') {
        const wchar_t root[4] = {text[0], L':', L'\\', 0};
        if (GetDriveTypeW(root) == DRIVE_NO_ROOT_DIR) return Probe{};
    }
#endif
    Probe result;
    if (!within(kProbeLimit, [file] { return probe_now(file); }, &result)) return Probe{};
    return result;
}

std::string digest_hex(const std::vector<uint8_t> &bytes) {
    uint8_t digest[32];
    recompui_sha256_compute(bytes.data(), bytes.size(), digest);
    static const char digits[] = "0123456789abcdef";
    std::string hex;
    for (const auto byte : digest) {
        hex += digits[byte >> 4];
        hex += digits[byte & 15];
    }
    return hex;
}

bool read_bytes(const fs::path &file, uint64_t limit, std::vector<uint8_t> *out) {
#ifdef _WIN32
    // Share delete as well, so an atomic replace by another writer never fails
    // because this process is reading.
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(handle, &size) && uint64_t(size.QuadPart) <= limit;
    if (ok) {
        out->resize(size_t(size.QuadPart));
        size_t done = 0;
        while (ok && done < out->size()) {
            DWORD chunk = 0;
            const DWORD want = DWORD(std::min<size_t>(out->size() - done, 1u << 24));
            ok = ReadFile(handle, out->data() + done, want, &chunk, nullptr) && chunk;
            done += chunk;
        }
    }
    CloseHandle(handle);
    return ok;
#else
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    if (size < 0 || uint64_t(size) > limit) return false;
    in.seekg(0);
    out->resize(size_t(size));
    return out->empty() || bool(in.read(reinterpret_cast<char *>(out->data()), std::streamsize(out->size())));
#endif
}

// SHA-256 by path, remembered while the file's size and time are unchanged.
struct Hashed {
    uint64_t size = 0, time = 0;
    std::string sha256;
};
std::map<std::string, Hashed> g_hashes;

// "" when the file cannot be read in time (or is larger than any cartridge).
std::string hash_of(const std::string &path, const Probe &seen) {
    auto &cached = g_hashes[path];
    if (!cached.sha256.empty() && cached.size == seen.size && cached.time == seen.time) return cached.sha256;
    if (seen.size == 0 || seen.size > kFileLimit) return {};
    const fs::path file = from_utf8(path);
    std::string sha;
    if (!within(kHashLimit, [file] {
            std::vector<uint8_t> bytes;
            return read_bytes(file, kFileLimit, &bytes) ? digest_hex(bytes) : std::string();
        }, &sha) || sha.empty())
        return {};
    cached = {seen.size, seen.time, sha};
    return sha;
}

// Is <path> still the file with this identity? (size 0: any size)
RecompCartridgeState verify(const std::string &path, const std::string &sha, uint64_t size,
                            std::string *actual = nullptr, uint64_t *actual_size = nullptr) {
    fs::path file;
    try { file = from_utf8(path); } catch (...) { return RECOMP_CARTRIDGE_UNREACHABLE; }
    const Probe seen = probe(file);
    switch (seen.presence) {
    case Presence::Missing: return RECOMP_CARTRIDGE_MISSING;
    case Presence::Unreachable: return RECOMP_CARTRIDGE_UNREACHABLE;
    case Presence::NotFile: return RECOMP_CARTRIDGE_CHANGED;
    case Presence::Present: break;
    }
    if (size && seen.size != size) return RECOMP_CARTRIDGE_CHANGED;
    if (seen.size > kFileLimit) return RECOMP_CARTRIDGE_UNREACHABLE;
    const std::string digest = hash_of(path, seen);
    if (digest.empty()) return RECOMP_CARTRIDGE_UNREACHABLE;
    if (actual) *actual = digest;
    if (actual_size) *actual_size = seen.size;
    return sha.empty() || digest == sha ? RECOMP_CARTRIDGE_VALID : RECOMP_CARTRIDGE_CHANGED;
}

struct Line {
    std::string key, sha256, path;
};
// An entry this API wrote: "sha256:<hex>:<size>:<name>" over the same hex.
struct Own {
    uint64_t size = 0;
    std::string name;
};
bool own(const Line &line, Own *out = nullptr) {
    const size_t prefix = std::strlen(kOwnPrefix);
    if (line.key.compare(0, prefix, kOwnPrefix) != 0 || line.key.size() < prefix + 66) return false;
    if (line.key.compare(prefix, 64, line.sha256) != 0 || line.key[prefix + 64] != ':') return false;
    const size_t digits = prefix + 65, colon = line.key.find(':', digits);
    if (colon == std::string::npos || colon == digits || colon - digits > 20) return false;
    uint64_t size = 0;
    for (size_t i = digits; i < colon; ++i) {
        if (line.key[i] < '0' || line.key[i] > '9') return false;
        size = size * 10 + uint64_t(line.key[i] - '0');
    }
    if (out) *out = {size, line.key.substr(colon + 1)};
    return true;
}

enum class Kind { Absent, Ok, Newer, Corrupt };
struct Store {
    Kind kind = Kind::Absent;
    std::vector<Line> lines;
};

fs::path default_file() {
#ifdef _WIN32
    // The APPDATA variable, as n64llr reads it: a run with a private APPDATA
    // keeps its own library. Read wide so a non-ASCII profile folder works.
    if (const wchar_t *appdata = _wgetenv(L"APPDATA"); appdata && *appdata)
        return fs::path(appdata) / L"RetroPortingToolkit" / L"Game Boy cartridges" / L"library.txt";
#endif
    char *pref = SDL_GetPrefPath("RetroPortingToolkit", "Game Boy cartridges");
    if (!pref) return {};
    fs::path folder;
    try { folder = from_utf8(pref); } catch (...) {}
    SDL_free(pref);
    return folder.empty() ? folder : folder / "library.txt";
}

fs::path store_file(const char *store) {
    if (store && *store) return from_utf8(store);
    return default_file();
}

Store read_store(const fs::path &file) {
    Store store;
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec)) return store;
    std::vector<uint8_t> bytes;
    if (!read_bytes(file, kStoreLimit, &bytes)) {
        store.kind = Kind::Corrupt;
        warn("cannot read " + to_utf8(file) + "; it is ignored");
        return store;
    }
    std::string text(bytes.begin(), bytes.end());
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    size_t at = 0;
    bool first = true;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) {
            first = false;
            if (line == kHeader) {
                store.kind = Kind::Ok;
                continue;
            }
            const size_t family = std::strlen(kHeaderFamily);
            if (line.compare(0, family, kHeaderFamily) == 0 && line.size() > family &&
                std::all_of(line.begin() + family, line.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                store.kind = Kind::Newer;
                warn(to_utf8(file) + " is a newer library format (" + line + "); this build leaves it unchanged");
                return store;
            }
            store.kind = Kind::Corrupt;
            warn(to_utf8(file) + " is not a cartridge library; it is ignored");
            return store;
        }
        if (line.empty()) continue;
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) {
            warn("skipped a damaged line in " + to_utf8(file));
            continue;
        }
        Line entry{line.substr(0, a), line.substr(a + 1, b - a - 1), line.substr(b + 1)};
        for (auto &c : entry.sha256)
            if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        store.lines.push_back(std::move(entry));
    }
    if (first) {
        store.kind = Kind::Corrupt;
        warn(to_utf8(file) + " is empty; it is ignored");
    }
    return store;
}

#ifdef _WIN32
bool write_all(const fs::path &file, const std::string &text) {
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = text.empty() || (WriteFile(handle, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size());
    ok = FlushFileBuffers(handle) && ok;
    CloseHandle(handle);
    return ok;
}
bool replace(const fs::path &from, const fs::path &to) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD error = GetLastError();
        if (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION) break;
        Sleep(25); // a reader without delete sharing (an older build) is finishing
    }
    return false;
}
#else
bool write_all(const fs::path &file, const std::string &text) {
    const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) return false;
    size_t done = 0;
    bool ok = true;
    while (ok && done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR) continue;
        ok = n > 0;
        if (ok) done += size_t(n);
    }
    ok = ::fsync(fd) == 0 && ok;
    ok = ::close(fd) == 0 && ok;
    return ok;
}
bool replace(const fs::path &from, const fs::path &to) {
    return ::rename(from.c_str(), to.c_str()) == 0;
}
#endif

unsigned long process_id() {
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

bool write_store(const fs::path &file, const std::vector<Line> &lines, std::string *error) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::string text = std::string(kHeader) + "\n";
    for (const auto &line : lines) text += line.key + '\t' + line.sha256 + '\t' + line.path + '\n';
    static std::atomic<unsigned> serial{0};
    fs::path temporary = file;
    temporary += "." + std::to_string(process_id()) + "." + std::to_string(serial++) + ".tmp";
    if (!write_all(temporary, text) || !replace(temporary, file)) {
        fs::remove(temporary, ec);
        if (error) *error = "could not write " + to_utf8(file);
        warn("could not write " + to_utf8(file));
        return false;
    }
    return true;
}

// Writers hold an OS lock on <store>.lock (released by the OS if the process
// ends); every change is re-read under it so two launchers never lose each
// other's entries.
class WriteLock {
public:
    explicit WriteLock(const fs::path &file) {
        if (file.empty()) return;
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        fs::path path = file;
        path += ".lock";
        const auto deadline = std::chrono::steady_clock::now() + kLockLimit;
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) return;
        for (;;) {
            OVERLAPPED at{};
            if (LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at)) {
                held_ = true;
                return;
            }
            if (std::chrono::steady_clock::now() >= deadline) return;
            Sleep(10);
        }
#else
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT, 0644);
        if (fd_ < 0) return;
        for (;;) {
            struct flock range{};
            range.l_type = F_WRLCK;
            range.l_whence = SEEK_SET;
            range.l_start = 0;
            range.l_len = 1;
            if (::fcntl(fd_, F_SETLK, &range) == 0) {
                held_ = true;
                return;
            }
            if (std::chrono::steady_clock::now() >= deadline) return;
            ::usleep(10000);
        }
#endif
    }
    ~WriteLock() {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) {
            if (held_) {
                OVERLAPPED at{};
                UnlockFileEx(handle_, 0, 1, 0, &at);
            }
            CloseHandle(handle_);
        }
#else
        if (fd_ >= 0) ::close(fd_); // releases the record lock
#endif
    }
    bool held() const { return held_; }
    WriteLock(const WriteLock &) = delete;
    WriteLock &operator=(const WriteLock &) = delete;

private:
    bool held_ = false;
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

// Apply <change> to the current store under the write lock. <change> returns
// whether it changed anything.
template <class Change>
bool mutate(const fs::path &file, Change change, std::string *error) {
    if (file.empty()) {
        if (error) *error = "there is no per-user folder for the cartridge library";
        return false;
    }
    WriteLock lock(file);
    if (!lock.held()) {
        if (error) *error = "the cartridge library is busy";
        warn("could not lock " + to_utf8(file) + "; nothing was changed");
        return false;
    }
    Store store = read_store(file);
    if (store.kind == Kind::Newer) {
        if (error) *error = "the cartridge library was written by a newer build";
        return false;
    }
    if (!change(store.lines)) return true;
    if (store.kind == Kind::Corrupt) {
        fs::path aside = file;
        aside += ".corrupt";
        std::error_code ec;
        fs::remove(aside, ec);
        fs::rename(file, aside, ec);
        warn("set the unreadable library aside as " + to_utf8(aside));
    }
    return write_store(file, store.lines, error);
}

void set_error(char *error, size_t cap, const std::string &text) {
    if (error && cap) std::snprintf(error, cap, "%s", text.c_str());
}

bool put(char *out, size_t cap, const std::string &text) {
    if (!out || text.size() >= cap) return false;
    std::memcpy(out, text.c_str(), text.size() + 1);
    return true;
}
} // namespace

extern "C" {

size_t recomp_cartridge_store_file(char *out, size_t cap) {
    try {
        std::lock_guard<std::mutex> guard(g_mutex);
        const std::string text = to_utf8(default_file());
        return !text.empty() && put(out, cap, text) ? text.size() : 0;
    } catch (...) {
        return 0;
    }
}

RecompCartridgeState recomp_cartridge_store_lookup(const char *store, const char *sha256, char *path_out,
                                                   size_t path_cap) {
    try {
        std::string sha;
        if (!hex64(sha256, &sha)) return RECOMP_CARTRIDGE_NONE;
        std::lock_guard<std::mutex> guard(g_mutex);
        const Store current = read_store(store_file(store));
        std::vector<std::pair<const Line *, uint64_t>> candidates;
        for (const auto &line : current.lines) {
            Own mine;
            if (line.sha256 == sha && own(line, &mine)) candidates.push_back({&line, mine.size});
        }
        for (const auto &line : current.lines)
            if (line.sha256 == sha && !own(line)) candidates.push_back({&line, 0});
        if (candidates.empty()) return RECOMP_CARTRIDGE_NONE;
        RecompCartridgeState first = RECOMP_CARTRIDGE_NONE;
        const Line *first_line = nullptr;
        for (const auto &[line, size] : candidates) {
            const auto state = verify(line->path, sha, size);
            if (state == RECOMP_CARTRIDGE_VALID)
                return put(path_out, path_cap, line->path) ? state : RECOMP_CARTRIDGE_NONE;
            if (!first_line) {
                first = state;
                first_line = line;
            }
        }
        return put(path_out, path_cap, first_line->path) ? first : RECOMP_CARTRIDGE_NONE;
    } catch (...) {
        warn("a lookup failed unexpectedly");
        return RECOMP_CARTRIDGE_NONE;
    }
}

int recomp_cartridge_store_remember(const char *store, const char *path, const char *sha256, uint64_t size,
                                    const char *name, char *error, size_t error_cap) {
    try {
        std::string sha;
        if (!hex64(sha256, &sha)) {
            set_error(error, error_cap, "not a SHA-256 identity");
            return 0;
        }
        const std::string where = path ? path : "";
        if (where.empty() || !line_safe(where)) {
            set_error(error, error_cap, "not a path the library can keep");
            return 0;
        }
        std::lock_guard<std::mutex> guard(g_mutex);
        std::string actual;
        uint64_t actual_size = 0;
        const auto state = verify(where, sha, size, &actual, &actual_size);
        if (state != RECOMP_CARTRIDGE_VALID) {
            set_error(error, error_cap, state == RECOMP_CARTRIDGE_CHANGED ? "the file is not the declared cartridge"
                                                                          : "the file cannot be read");
            return 0;
        }
        const std::string key = std::string(kOwnPrefix) + sha + ":" + std::to_string(actual_size) + ":" +
                                one_line(name);
        std::string failure;
        const bool ok = mutate(store_file(store), [&](std::vector<Line> &lines) {
            const Line wanted{key, sha, where};
            bool placed = false, changed = false;
            for (auto it = lines.begin(); it != lines.end();) {
                if (it->sha256 == sha && own(*it)) {
                    if (!placed) {
                        changed |= it->key != wanted.key || it->path != wanted.path;
                        *it = wanted;
                        placed = true;
                        ++it;
                    } else {
                        it = lines.erase(it);
                        changed = true;
                    }
                } else {
                    ++it;
                }
            }
            if (!placed) {
                lines.push_back(wanted);
                changed = true;
            }
            return changed;
        }, &failure);
        if (!ok) set_error(error, error_cap, failure);
        return ok ? 1 : 0;
    } catch (...) {
        set_error(error, error_cap, "the cartridge library could not be updated");
        warn("remember failed unexpectedly");
        return 0;
    }
}

int recomp_cartridge_store_forget_invalid(const char *store, const char *sha256) {
    try {
        std::string sha;
        if (!hex64(sha256, &sha)) return 0;
        std::lock_guard<std::mutex> guard(g_mutex);
        int removed = 0;
        mutate(store_file(store), [&](std::vector<Line> &lines) {
            for (auto it = lines.begin(); it != lines.end();) {
                Own mine;
                if (it->sha256 == sha && own(*it, &mine)) {
                    const auto state = verify(it->path, sha, mine.size);
                    if (state == RECOMP_CARTRIDGE_MISSING || state == RECOMP_CARTRIDGE_CHANGED) {
                        it = lines.erase(it);
                        ++removed;
                        continue;
                    }
                }
                ++it;
            }
            return removed > 0;
        }, nullptr);
        return removed;
    } catch (...) {
        warn("forget failed unexpectedly");
        return 0;
    }
}

int recomp_cartridge_store_list(const char *store, int (*visit)(void *ctx, const RecompCartridgeEntry *entry),
                                void *ctx) {
    try {
        Store current;
        {
            std::lock_guard<std::mutex> guard(g_mutex);
            current = read_store(store_file(store));
        }
        int count = 0;
        for (const auto &line : current.lines) {
            Own mine;
            const bool ours = own(line, &mine);
            const RecompCartridgeEntry entry{line.key.c_str(), line.sha256.c_str(), line.path.c_str(),
                                             ours ? mine.size : 0, ours ? mine.name.c_str() : ""};
            ++count;
            if (visit && !visit(ctx, &entry)) break;
        }
        return count;
    } catch (...) {
        warn("list failed unexpectedly");
        return 0;
    }
}

RecompCartridgeState recomp_cartridge_store_lookup_key(const char *store, const char *key, char *path_out,
                                                       size_t path_cap) {
    try {
        if (!key || !*key) return RECOMP_CARTRIDGE_NONE;
        std::lock_guard<std::mutex> guard(g_mutex);
        const Store current = read_store(store_file(store));
        const Line *found = nullptr;
        for (const auto &line : current.lines)
            if (line.key == key) found = &line; // the last line wins, as in n64llr
        if (!found) return RECOMP_CARTRIDGE_NONE;
        const auto state = verify(found->path, found->sha256, 0);
        return put(path_out, path_cap, found->path) ? state : RECOMP_CARTRIDGE_NONE;
    } catch (...) {
        warn("a keyed lookup failed unexpectedly");
        return RECOMP_CARTRIDGE_NONE;
    }
}

int recomp_cartridge_store_remember_key(const char *store, const char *key, const char *path) {
    try {
        const std::string name = key ? key : "", where = path ? path : "";
        if (name.empty() || !line_safe(name) || where.empty() || !line_safe(where)) return 0;
        std::lock_guard<std::mutex> guard(g_mutex);
        std::string sha;
        if (verify(where, std::string(), 0, &sha) != RECOMP_CARTRIDGE_VALID || sha.empty()) return 0;
        return mutate(store_file(store), [&](std::vector<Line> &lines) {
            const Line wanted{name, sha, where};
            bool placed = false, changed = false;
            for (auto it = lines.begin(); it != lines.end();) {
                if (it->key != name) {
                    ++it;
                } else if (!placed) {
                    changed |= it->sha256 != sha || it->path != where;
                    *it = wanted;
                    placed = true;
                    ++it;
                } else {
                    it = lines.erase(it);
                    changed = true;
                }
            }
            if (!placed) {
                lines.push_back(wanted);
                changed = true;
            }
            return changed;
        }, nullptr) ? 1 : 0;
    } catch (...) {
        warn("a keyed remember failed unexpectedly");
        return 0;
    }
}

} // extern "C"
