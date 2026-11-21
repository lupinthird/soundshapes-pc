#include "../src/vfs.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <zlib.h>
#include <unistd.h>

int main() {
    char name[] = "/tmp/soundshapes-community-XXXXXX";
    const char* directory = mkdtemp(name);
    if (!directory) return 1;
    const std::filesystem::path root(directory);
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::filesystem::remove(root / "Stage.ZSN");
            std::filesystem::remove(root / "Stage.PNG");
            std::filesystem::remove(root / "bad.zsn");
            std::filesystem::remove(root / "plain.zsn");
            std::filesystem::remove(root);
        }
    } cleanup{root};
    const std::string json = R"({"entities":[{"entType":"test"}],"bpm":100})";
    uLongf size = compressBound(json.size());
    std::vector<unsigned char> data(size);
    if (compress2(data.data(), &size, (const Bytef*)json.data(), json.size(), Z_BEST_COMPRESSION) != Z_OK)
        return 1;
    data.resize(size);
    auto write = [&](const char* file, const char* bytes, size_t count) {
        std::ofstream out(root / file, std::ios::binary);
        out.write(bytes, count);
        return (bool)out;
    };
    if (!write("Stage.ZSN", (const char*)data.data(), data.size()) ||
        !write("Stage.PNG", "png", 3) || !write("bad.zsn", "\x78\x9c\x01", 3) ||
        !write("plain.zsn", json.data(), json.size())) return 1;

    Vfs vfs;
    if (vfs.mountCommunityLevels((root / "missing").string()) ||
        !vfs.mountCommunityLevels(root.string())) return 1;
    const std::string path = "__community_levels/stage.json.z";
    if (!vfs.exists(path) || vfs.readText(path) != json ||
        vfs.read(path) != data || !vfs.exists("__community_levels/stage.png") ||
        vfs.readText("__community_levels/bad.json.z") ||
        vfs.readText("__community_levels/plain.json.z") ||
        vfs.exists("__community_levels/missing.json.z") ||
        vfs.exists("__community_levels/../Stage.ZSN") ||
        vfs.read("__community_levels/../Stage.ZSN") ||
        vfs.read("__community_levels/Stage.json")) return 1;
    return 0;
}
