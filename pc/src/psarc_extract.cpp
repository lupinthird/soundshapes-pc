#include "vfs.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;

namespace {

std::string normalizePath(std::string_view path) {
    std::string o;
    o.reserve(path.size());
    for (char c : path) {
        char n = c == '\\' ? '/' : c;
        if (n == '/' && !o.empty() && o.back() == '/') continue;
        o.push_back(n);
    }
    while (!o.empty() && o.front() == '/') o.erase(o.begin());
    return o;
}

bool isSafeRelativePath(std::string_view path) {
    if (path.empty()) return false;
    const std::string norm = normalizePath(path);
    if (norm.empty() || norm.front() == '/') return false;
    for (size_t start = 0; start <= norm.size();) {
        const size_t end = norm.find('/', start);
        const size_t len = (end == std::string::npos ? norm.size() : end) - start;
        if (len == 0) return false;
        if (len == 1 && norm[start] == '.') return false;
        if (len == 2 && norm[start] == '.' && norm[start + 1] == '.') return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

bool ensureParent(const fs::path& filePath, std::string& err) {
    const fs::path parent = filePath.parent_path();
    if (parent.empty()) return true;
    std::error_code ec;
    if (!fs::create_directories(parent, ec)) {
        if (ec) {
            err = ec.message();
            return false;
        }
        if (!fs::exists(parent)) {
            err = "failed to create directory";
            return false;
        }
    }
    return true;
}

void usage(const char* prog) {
    std::fprintf(stderr, "usage: %s <archive.psarc> <output_dir>\n", prog);
    std::fprintf(stderr, "  Extracts all files from a PSARC archive, preserving paths.\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        usage(argv[0]);
        return argc == 1 ? 0 : 1;
    }

    const char* archivePath = argv[1];
    const fs::path outRoot = fs::absolute(argv[2]);

    Vfs vfs;
    if (!vfs.mountPsarc(archivePath)) {
        std::fprintf(stderr, "failed to mount PSARC: %s\n", archivePath);
        return 1;
    }

    const auto paths = vfs.list();
    if (paths.empty()) {
        std::fprintf(stderr, "archive has no file entries\n");
        return 1;
    }

    std::error_code ec;
    fs::create_directories(outRoot, ec);
    if (ec) {
        std::fprintf(stderr, "failed to create output directory %s: %s\n", outRoot.c_str(), ec.message().c_str());
        return 1;
    }

    size_t written = 0;
    size_t skipped = 0;
    size_t failed = 0;

    for (const std::string& entryPath : paths) {
        const std::string rel = normalizePath(entryPath);
        if (!isSafeRelativePath(rel)) {
            std::fprintf(stderr, "skip unsafe path: %s\n", entryPath.c_str());
            ++skipped;
            continue;
        }

        const fs::path dest = outRoot / rel;
        std::string err;
        if (!ensureParent(dest, err)) {
            std::fprintf(stderr, "mkdir failed for %s: %s\n", dest.c_str(), err.c_str());
            ++failed;
            continue;
        }

        auto data = vfs.read(rel);
        if (!data) {
            data = vfs.read(entryPath);
        }
        if (!data) {
            std::fprintf(stderr, "read failed: %s\n", entryPath.c_str());
            ++failed;
            continue;
        }

        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if (!out) {
            std::fprintf(stderr, "write failed: %s\n", dest.c_str());
            ++failed;
            continue;
        }
        if (!data->empty()) {
            out.write(reinterpret_cast<const char*>(data->data()), (std::streamsize)data->size());
            if (!out) {
                std::fprintf(stderr, "write failed: %s\n", dest.c_str());
                ++failed;
                continue;
            }
        }
        ++written;
    }

    std::fprintf(stderr, "extracted %zu file(s) to %s", written, outRoot.c_str());
    if (skipped) std::fprintf(stderr, " (%zu skipped)", skipped);
    if (failed) std::fprintf(stderr, " (%zu failed)", failed);
    std::fputc('\n', stderr);

    return failed ? 1 : 0;
}
