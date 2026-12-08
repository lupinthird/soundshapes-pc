#include "common.hpp"

#include <cstdio>
#include <string>
#include <utility>

int main() {
    const std::string source = R"({"name":"example","frames":[{"duration":0.125},null],"enabled":true})";
    ss::Json original;
    std::string error;
    if (!ss::parseJson(source, original, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    ss::Json copy = original;
    ss::Json moved = std::move(copy);
    copy = original;
    ss::Json assigned;
    assigned = std::move(copy);
    if (ss::dumpJson(moved, 0) != source || !ss::jsonEqual(original, assigned)) {
        std::fprintf(stderr, "Recursive JSON copy/move roundtrip failed\n");
        return 1;
    }
    moved.set("name", ss::Json::of("changed"));
    if (original.find("name")->str() != "example") {
        std::fprintf(stderr, "JSON copy shares mutable members\n");
        return 1;
    }
    return 0;
}
