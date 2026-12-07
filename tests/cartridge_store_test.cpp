// recomp_cartridge_store.h: the per-user cartridge library.
// Usage: recomp-ui-cartridge-store-test <work folder>
//        recomp-ui-cartridge-store-test --writer <store> <file> <sha256> <rounds>   (child process)
#include "recomp_cartridge_store.h"
#include "sha256.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string &what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

fs::path from_utf8(const std::string &text) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(text.begin(), text.end()));
#else
    return fs::u8path(text);
#endif
}
std::string utf8(const fs::path &path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::vector<uint8_t> cartridge(uint8_t seed, size_t size = 0x8000) {
    std::vector<uint8_t> bytes(size);
    for (size_t i = 0; i < size; ++i) bytes[i] = uint8_t(i * 31 + seed);
    return bytes;
}
std::string sha_of(const std::vector<uint8_t> &bytes) {
    uint8_t digest[32];
    recompui_sha256_compute(bytes.data(), bytes.size(), digest);
    char hex[65];
    for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}
void write(const fs::path &file, const std::vector<uint8_t> &bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
}
void write_text(const fs::path &file, const std::string &text) {
    write(file, std::vector<uint8_t>(text.begin(), text.end()));
}
std::string read_text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), {});
}

struct Listed {
    std::vector<std::string> keys, paths, names;
    std::vector<uint64_t> sizes;
};
Listed list(const std::string &store) {
    Listed out;
    recomp_cartridge_store_list(store.c_str(), [](void *ctx, const RecompCartridgeEntry *e) {
        auto &l = *static_cast<Listed *>(ctx);
        l.keys.push_back(e->key);
        l.paths.push_back(e->path);
        l.names.push_back(e->name);
        l.sizes.push_back(e->size);
        return 1;
    }, &out);
    return out;
}
RecompCartridgeState lookup(const std::string &store, const std::string &sha, std::string *path = nullptr) {
    std::vector<char> buffer(1 << 16);
    const auto state = recomp_cartridge_store_lookup(store.c_str(), sha.c_str(), buffer.data(), buffer.size());
    if (path) *path = state == RECOMP_CARTRIDGE_NONE ? std::string() : std::string(buffer.data());
    return state;
}

#ifdef _WIN32
std::string absent_drive() {
    for (wchar_t letter = L'Z'; letter >= L'D'; --letter) {
        const wchar_t root[4] = {letter, L':', L'\\', 0};
        if (GetDriveTypeW(root) == DRIVE_NO_ROOT_DIR) return std::string(1, char(letter)) + ":\\";
    }
    return {};
}
#endif

int writer(char **argv) {
    const std::string store = argv[2], file = argv[3], sha = argv[4];
    const int rounds = std::atoi(argv[5]);
    char error[256] = {};
    for (int i = 0; i < rounds; ++i) {
        const std::string name = "Writer " + std::to_string(i);
        if (!recomp_cartridge_store_remember(store.c_str(), file.c_str(), sha.c_str(), 0, name.c_str(), error,
                                             sizeof error)) {
            std::fprintf(stderr, "writer failed: %s\n", error);
            return 1;
        }
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 6 && !std::strcmp(argv[1], "--writer")) return writer(argv);
    if (argc != 2) {
        std::fprintf(stderr, "usage: recomp-ui-cartridge-store-test <work folder>\n");
        return 2;
    }
    const fs::path root = from_utf8(argv[1]);
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    // --- remember and look up, non-ASCII paths ----------------------------
    const fs::path library = root / from_utf8("Pok\xC3\xA9mon \xE6\x97\xA5\xE6\x9C\xAC") / "library.txt";
    const std::string store = utf8(library);
    const auto crystal = cartridge(1, 0x10000);
    const std::string crystal_sha = sha_of(crystal);
    const fs::path crystal_file = root / from_utf8("roms \xC3\xA9") / from_utf8("Crystal \xE6\x97\xA5.gbc");
    write(crystal_file, crystal);
    check(lookup(store, crystal_sha) == RECOMP_CARTRIDGE_NONE, "an empty library knows nothing");
    char error[256] = {};
    const bool refused = !recomp_cartridge_store_remember(store.c_str(), utf8(crystal_file).c_str(),
                                                          sha_of(cartridge(2)).c_str(), 0, "Wrong", error, sizeof error);
    check(refused && !fs::exists(library),
          std::string("a file with another identity is refused and nothing is written (") + error + ")");
    check(!recomp_cartridge_store_remember(store.c_str(), utf8(crystal_file).c_str(), crystal_sha.c_str(), 12, "Wrong",
                                           error, sizeof error),
          "a declared size that differs is refused");
    check(recomp_cartridge_store_remember(store.c_str(), utf8(crystal_file).c_str(), crystal_sha.c_str(),
                                          crystal.size(), "Pok\xC3\xA9mon Crystal\t(v1.1)", error, sizeof error) == 1,
          "a verified non-ASCII path is remembered");
    std::string found;
    check(lookup(store, crystal_sha, &found) == RECOMP_CARTRIDGE_VALID && found == utf8(crystal_file),
          "lookup by SHA-256 returns the exact UTF-8 path");
    std::string upper = crystal_sha;
    for (auto &c : upper) c = char(std::toupper(static_cast<unsigned char>(c)));
    check(lookup(store, upper) == RECOMP_CARTRIDGE_VALID, "lookup accepts upper-case hex");
    auto entries = list(store);
    check(entries.keys.size() == 1 && entries.sizes[0] == crystal.size() &&
              entries.names[0] == "Pok\xC3\xA9mon Crystal (v1.1)" && entries.paths[0] == utf8(crystal_file),
          "list shows identity, size and friendly name (tabs folded)");
    const std::string text = read_text(library);
    check(text.rfind(RECOMP_CARTRIDGE_STORE_FORMAT "\n", 0) == 0 &&
              text.find("sha256:" + crystal_sha + ":65536:Pok\xC3\xA9mon Crystal (v1.1)\t" + crystal_sha + "\t" +
                        utf8(crystal_file) + "\n") != std::string::npos &&
              text.find(char(0xFF)) == std::string::npos,
          "the file holds the header and one key/sha/path line, never file bytes");
    check(recomp_cartridge_store_remember(store.c_str(), utf8(crystal_file).c_str(), crystal_sha.c_str(), 0,
                                          "Pok\xC3\xA9mon Crystal (v1.1)", error, sizeof error) &&
              list(store).keys.size() == 1,
          "remembering the same cartridge again keeps one entry");

    // --- the format n64llr already writes is read and kept ----------------
    const auto red = cartridge(3);
    const fs::path red_file = root / "roms" / "Red.gb";
    write(red_file, red);
    const std::string red_line = "POKEMON RED|overseas\t" + sha_of(red) + "\t" + utf8(red_file);
    write_text(library, read_text(library) + red_line + "\n");
    check(lookup(store, sha_of(red), &found) == RECOMP_CARTRIDGE_VALID && found == utf8(red_file),
          "a cartridge an N64 title remembered (header key) is found by its SHA-256");
    std::vector<char> keyed(4096);
    check(recomp_cartridge_store_lookup_key(store.c_str(), "POKEMON RED|overseas", keyed.data(), keyed.size()) ==
                  RECOMP_CARTRIDGE_VALID &&
              std::string(keyed.data()) == utf8(red_file),
          "keyed lookup answers like n64llr's");
    const auto blue = cartridge(4);
    const fs::path blue_file = root / "roms" / "Blue.gb";
    write(blue_file, blue);
    check(recomp_cartridge_store_remember_key(store.c_str(), "POKEMON BLUE|overseas", utf8(blue_file).c_str()) == 1 &&
              read_text(library).find("POKEMON BLUE|overseas\t" + sha_of(blue) + "\t") != std::string::npos,
          "keyed remember writes n64llr's line");
    const auto yellow = cartridge(5);
    const fs::path yellow_file = root / "roms" / "Yellow.gbc";
    write(yellow_file, yellow);
    recomp_cartridge_store_remember(store.c_str(), utf8(yellow_file).c_str(), sha_of(yellow).c_str(), 0, "Yellow",
                                    error, sizeof error);
    check(read_text(library).find(red_line + "\n") != std::string::npos, "other hosts' lines are kept verbatim");

    // --- missing, changed, and the explicit removal rule ------------------
    fs::remove(yellow_file);
    check(lookup(store, sha_of(yellow), &found) == RECOMP_CARTRIDGE_MISSING && found == utf8(yellow_file),
          "a deleted file (its folder present) is MISSING and names its path");
    check(recomp_cartridge_store_forget_invalid(store.c_str(), sha_of(yellow).c_str()) == 1 &&
              lookup(store, sha_of(yellow)) == RECOMP_CARTRIDGE_NONE,
          "the removal rule removes a missing entry");
    write(crystal_file, cartridge(9, 0x10000));
    check(lookup(store, crystal_sha) == RECOMP_CARTRIDGE_CHANGED, "a file with other bytes is CHANGED");
    check(recomp_cartridge_store_forget_invalid(store.c_str(), crystal_sha.c_str()) == 1 &&
              lookup(store, crystal_sha) == RECOMP_CARTRIDGE_NONE,
          "the removal rule removes a changed entry");
    write(red_file, cartridge(8));
    check(recomp_cartridge_store_forget_invalid(store.c_str(), sha_of(red).c_str()) == 0 &&
              read_text(library).find(red_line) != std::string::npos,
          "another host's entry is reported, never removed");
    write(red_file, red);

    // --- a removed drive answers at once and is kept ----------------------
    const auto gone = cartridge(6);
#ifdef _WIN32
    const std::string drive = absent_drive();
    const std::string gone_path = drive.empty() ? std::string() : drive + "Games\\Gone.gbc";
#else
    const std::string gone_path = "/nonexistent-volume-" + std::to_string(std::rand()) + "/Games/Gone.gbc";
#endif
    if (gone_path.empty()) {
        check(true, "SKIPPED absent-drive case: every drive letter is in use");
    } else {
        const std::string gone_key = "sha256:" + sha_of(gone) + ":" + std::to_string(gone.size()) + ":Gone";
        write_text(library, read_text(library) + gone_key + "\t" + sha_of(gone) + "\t" + gone_path + "\n");
        const auto start = std::chrono::steady_clock::now();
        const auto state = lookup(store, sha_of(gone), &found);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        check(state == RECOMP_CARTRIDGE_UNREACHABLE && found == gone_path && ms < 1000,
              "a path on an absent drive is UNREACHABLE in " + std::to_string(ms) + " ms");
        check(recomp_cartridge_store_forget_invalid(store.c_str(), sha_of(gone).c_str()) == 0 &&
                  read_text(library).find(gone_path) != std::string::npos,
              "an absent drive's entry is kept");
    }

    // --- damaged and newer files ------------------------------------------
    const fs::path damaged = root / "damaged" / "library.txt";
    write_text(damaged, std::string("\x01\x02garbage\xff\n", 11));
    check(lookup(utf8(damaged), crystal_sha) == RECOMP_CARTRIDGE_NONE, "a corrupt file is ignored, no crash");
    write(crystal_file, crystal);
    check(recomp_cartridge_store_remember(utf8(damaged).c_str(), utf8(crystal_file).c_str(), crystal_sha.c_str(), 0,
                                          "Crystal", error, sizeof error) == 1 &&
              lookup(utf8(damaged), crystal_sha) == RECOMP_CARTRIDGE_VALID &&
              fs::exists(fs::path(damaged).concat(".corrupt")),
          "the next remember sets the corrupt file aside and writes a good one");
    const fs::path half = root / "half" / "library.txt";
    write_text(half, std::string(RECOMP_CARTRIDGE_STORE_FORMAT) + "\nPOKEMON RED|overseas\t" + sha_of(red) + "\t" +
                         utf8(red_file) + "\nsha256:" + crystal_sha.substr(0, 20));
    check(lookup(utf8(half), sha_of(red)) == RECOMP_CARTRIDGE_VALID &&
              lookup(utf8(half), crystal_sha) == RECOMP_CARTRIDGE_NONE,
          "a half-written last line is skipped; the rest is read");
    const fs::path empty = root / "empty" / "library.txt";
    write_text(empty, "");
    check(lookup(utf8(empty), crystal_sha) == RECOMP_CARTRIDGE_NONE, "an empty file is ignored");
    const fs::path newer = root / "newer" / "library.txt";
    const std::string newer_text = "N64-GB-CARTRIDGES-2\nsomething\tnew\n";
    write_text(newer, newer_text);
    check(!recomp_cartridge_store_remember(utf8(newer).c_str(), utf8(crystal_file).c_str(), crystal_sha.c_str(), 0,
                                           "Crystal", error, sizeof error) &&
              read_text(newer) == newer_text,
          "a newer format is never overwritten");

    // --- two launchers (processes) and threads writing at once ------------
    const fs::path shared = root / "shared" / "library.txt";
    std::vector<std::thread> workers;
    std::vector<int> results(6, -1);
    std::vector<std::string> shas;
    for (int i = 0; i < 6; ++i) {
        const auto bytes = cartridge(uint8_t(20 + i));
        const fs::path file = root / "shared-roms" / ("cart" + std::to_string(i) + ".gb");
        write(file, bytes);
        shas.push_back(sha_of(bytes));
        if (i < 4) {
#ifdef _WIN32
            const std::string command = "\"\"" + std::string(argv[0]) + "\" --writer \"" + utf8(shared) + "\" \"" +
                                        utf8(file) + "\" " + shas.back() + " 15\"";
#else
            const std::string command = "'" + std::string(argv[0]) + "' --writer '" + utf8(shared) + "' '" + utf8(file) +
                                        "' " + shas.back() + " 15";
#endif
            workers.emplace_back([&results, i, command] { results[size_t(i)] = std::system(command.c_str()); });
        } else {
            const std::string path = utf8(file), sha = shas.back();
            workers.emplace_back([&results, i, shared, path, sha] {
                char err[256] = {};
                int ok = 1;
                for (int round = 0; round < 15; ++round)
                    ok &= recomp_cartridge_store_remember(utf8(shared).c_str(), path.c_str(), sha.c_str(), 0, "Thread",
                                                          err, sizeof err);
                results[size_t(i)] = ok ? 0 : 1;
            });
        }
    }
    for (auto &worker : workers) worker.join();
    bool all = true;
    for (int i = 0; i < 6; ++i) all &= results[size_t(i)] == 0 && lookup(utf8(shared), shas[size_t(i)]) == RECOMP_CARTRIDGE_VALID;
    bool tidy = true;
    for (const auto &entry : fs::directory_iterator(shared.parent_path()))
        tidy &= entry.path().extension() != ".tmp";
    check(all && list(utf8(shared)).keys.size() == 6 && tidy,
          "4 processes and 2 threads writing at once lose no entry and leave no temp file");

    // --- the per-user location -------------------------------------------
#ifdef _WIN32
    const fs::path appdata = root / from_utf8("App Data \xC3\xA9");
    _wputenv_s(L"APPDATA", appdata.c_str());
    std::vector<char> where(4096);
    const size_t length = recomp_cartridge_store_file(where.data(), where.size());
    check(length && from_utf8(where.data()) == appdata / "RetroPortingToolkit" / "Game Boy cartridges" / "library.txt",
          "the per-user file is n64llr's: %APPDATA%\\RetroPortingToolkit\\Game Boy cartridges\\library.txt");
    check(recomp_cartridge_store_remember(nullptr, utf8(crystal_file).c_str(), crystal_sha.c_str(), 0, "Crystal", error,
                                          sizeof error) == 1 &&
              lookup(std::string(), crystal_sha) == RECOMP_CARTRIDGE_VALID,
          "NULL store uses the per-user file");
#elif defined(__linux__)
    setenv("XDG_DATA_HOME", utf8(root / "xdg").c_str(), 1);
    std::vector<char> where(4096);
    const size_t length = recomp_cartridge_store_file(where.data(), where.size());
    check(length && fs::path(where.data()) == root / "xdg" / "RetroPortingToolkit" / "Game Boy cartridges" / "library.txt",
          "the per-user file is SDL's preference folder");
#endif

    fs::remove_all(root, ec);
    std::printf("%s: %d failure(s)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
