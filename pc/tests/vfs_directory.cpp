#include "vfs.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() /
        ("ss_vfs_directory_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const std::string sample = "Platformer/sounds/ColinWorld/toyFactory/C4V1.wav";
    fs::create_directories((root / sample).parent_path() / "nested");
    fs::create_directories(root / "Platformer/sounds/ColinWorld/toyFactoryExtra");
    std::ofstream(root / sample) << "sample";
    std::ofstream(root / "Platformer/sounds/ColinWorld/toyFactory/nested/D4V1.wav") << "nested";
    std::ofstream(root / "Platformer/sounds/ColinWorld/toyFactoryExtra/E4V1.wav") << "other";

    Vfs vfs;
    bool ok = vfs.mountDirectory(root.string());
    for (const char* directory : {
             "Platformer/sounds/ColinWorld/toyFactory",
             "Platformer/sounds//ColinWorld/toyFactory",
             "/platformer/SOUNDS///colinworld/TOYFACTORY///",
             "Platformer\\sounds\\\\ColinWorld\\toyFactory\\"}) {
        const auto files = vfs.listDirectory(directory);
        if (files != std::vector<std::string>{sample} || !vfs.read(files.front())) {
            std::fprintf(stderr, "Incorrect instrument directory listing for '%s'\n", directory);
            ok = false;
        }
    }
    if (!vfs.listDirectory("Platformer/sounds/missing").empty()) {
        std::fputs("Missing directory returned files\n", stderr);
        ok = false;
    }

    const auto community = root / "community";
    fs::create_directories(community);
    std::ofstream(community / "OLD.ZML") << "<element key=\"bpm\" value=\"100\"/>";
    if (!vfs.mountCommunityLevels(community.string()) ||
        vfs.readText("__community_levels/old.xml.z") != std::optional<std::string>("<element key=\"bpm\" value=\"100\"/>")) {
        std::fputs("Community .xml.z level did not resolve to its .ZML file\n", stderr);
        ok = false;
    }
    fs::remove_all(root);
    return ok ? 0 : 1;
}
