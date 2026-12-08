#include "overlay_patch.hpp"
#include "vfs.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string apply(const std::string& original, const std::string& script, bool& ok) {
    std::string result, error;
    ok = overlay_patch::applyEdScript(original, script, result, error);
    return result;
}

} // namespace

int main() {
    using overlay_patch::sha256Hex;
    check(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
    check(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
    check(sha256Hex(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3",
          "sha256 multi-block");

    bool ok = false;
    // CRLF lines stay intact, and an unterminated final line is preserved.
    const std::string original = "one\r\ntwo\r\nthree\r\nfour\r\nfive";
    const std::string script = "4a\nnew\r\n.\n2,3c\nTWO\r\n.\n1d\n";
    check(apply(original, script, ok) == "TWO\r\nfour\r\nnew\r\nfive" && ok, "ed a/c/d with CRLF");
    check(apply("a\nb\n", "0a\nfirst\n.\n", ok) == "first\na\nb\n" && ok, "ed append at start");
    apply("a\nb\n", "1d\n2d\n", ok);
    check(!ok, "ascending commands rejected");
    apply("a\nb\n", "5d\n", ok);
    check(!ok, "out-of-range command rejected");
    apply("a\nb\n", "1a\ntext\n", ok);
    check(!ok, "unterminated text rejected");

    const fs::path root = fs::temp_directory_path() /
        ("ss_overlay_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path retail = root / "retail", patches = root / "patches", overlay = root / "overlay";
    const std::string retailText = "a\nb\nc\n", patchedText = "a\nB\nc\n";
    write(retail / "Dir/Script.gm", retailText);
    write(patches / "Dir/Script.gm.ed", "2c\nB\n.\n");
    write(patches / "overlay.manifest", "# test\nDir/Script.gm " + sha256Hex(retailText) + " " +
                                            sha256Hex(patchedText) + "\n");
    Vfs archives;
    check(archives.mountDirectory(retail.string()), "mount retail directory");

    overlay_patch::install(archives, patches, overlay);
    check(read(overlay / "Dir/Script.gm") == patchedText, "overlay generated");

    // A file we generated is refreshed when it drifts; a user's own file is kept.
    write(overlay / "Dir/Script.gm", "stale\n");
    write(overlay / ".ss-generated", "Dir/Script.gm " + sha256Hex("stale\n") + "\n");
    overlay_patch::install(archives, patches, overlay);
    check(read(overlay / "Dir/Script.gm") == patchedText, "generated file refreshed");
    write(overlay / "Dir/Script.gm", "user edit\n");
    overlay_patch::install(archives, patches, overlay);
    check(read(overlay / "Dir/Script.gm") == "user edit\n", "user file kept");

    // A different retail version is never patched.
    fs::remove_all(overlay);
    write(retail / "Dir/Script.gm", "other version\n");
    overlay_patch::install(archives, patches, overlay);
    check(!fs::exists(overlay / "Dir/Script.gm"), "mismatched original skipped");

    std::error_code ec;
    fs::remove_all(root, ec);
    return failures == 0 ? 0 : 1;
}
