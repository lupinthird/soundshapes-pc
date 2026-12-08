#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class Vfs;

namespace ss {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

// ---- byte helpers
inline uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
inline uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
void putLe16(Bytes& b, uint16_t v);
void putLe32(Bytes& b, uint32_t v);
void putBe16(Bytes& b, uint16_t v);
void putBe32(Bytes& b, uint32_t v);

// ---- files
std::optional<Bytes> readFile(const fs::path& path);
bool writeFile(const fs::path& path, const void* data, size_t size, std::string& err);
inline bool writeFile(const fs::path& path, const Bytes& b, std::string& err) {
    return writeFile(path, b.data(), b.size(), err);
}
inline bool writeFile(const fs::path& path, const std::string& s, std::string& err) {
    return writeFile(path, s.data(), s.size(), err);
}
std::string hexEncode(const uint8_t* data, size_t size);
bool hexDecode(std::string_view hex, Bytes& out);

// ---- zlib
bool zInflate(const uint8_t* data, size_t size, Bytes& out);
Bytes zDeflate(const uint8_t* data, size_t size, int level = 9);
bool looksLikeZlib(const uint8_t* data, size_t size);

// ---- PNG (libpng)
struct Image {
    int width = 0;
    int height = 0;
    bool indexed = false;                         // pixels are palette indices
    std::vector<uint8_t> pixels;                  // indices (w*h) or RGBA (w*h*4)
    std::vector<std::array<uint8_t, 4>> palette;  // RGBA entries for indexed images
};
bool decodePng(const uint8_t* data, size_t size, Image& image, std::string& err);
bool encodePng(const Image& image, Bytes& out, std::string& err);
bool writePng(const fs::path& path, const Image& image, std::string& err);

// ---- JSON (order-preserving; numbers keep their source text)
struct Json {
    Json();
    ~Json();
    Json(const Json&);
    Json(Json&&) noexcept;
    Json& operator=(const Json&);
    Json& operator=(Json&&) noexcept;

    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    std::string text;  // number token or string value
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    static Json of(bool v) { Json j; j.type = Type::Bool; j.boolean = v; return j; }
    static Json of(int64_t v) { Json j; j.type = Type::Number; j.text = std::to_string(v); return j; }
    static Json of(int v) { return of((int64_t)v); }
    static Json of(uint32_t v) { return of((int64_t)v); }
    static Json of(double v);
    static Json of(const std::string& v) { Json j; j.type = Type::String; j.text = v; return j; }
    static Json of(const char* v) { return of(std::string(v)); }
    static Json array() { Json j; j.type = Type::Array; return j; }
    static Json object() { Json j; j.type = Type::Object; return j; }

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isNumber() const { return type == Type::Number; }
    const Json* find(std::string_view key) const;
    Json& set(const std::string& key, Json value);
    void push(Json value) { items.push_back(std::move(value)); }
    double number(double fallback = 0) const;
    int64_t integer(int64_t fallback = 0) const;
    std::string str(const std::string& fallback = "") const { return type == Type::String ? text : fallback; }
};
bool parseJson(std::string_view text, Json& out, std::string& err);
std::string dumpJson(const Json& value, int indent = 4);  // indent 0: compact
bool jsonEqual(const Json& a, const Json& b);             // numbers compared by value

// ---- asset sources: files on disk first, then mounted archives and overlays
struct AssetOptions {
    std::string psarc;                   // base archive; empty: auto-discover
    std::vector<std::string> patches;    // explicit patch archives
    std::vector<std::string> assetDirs;  // --assets overlays
};
// Consumes --psarc/--patch/--assets options from args.
bool takeAssetOptions(std::vector<std::string>& args, AssetOptions& options, std::string& err);
class AssetSource {
public:
    explicit AssetSource(AssetOptions options);
    ~AssetSource();
    // Reads `path` from disk if such a file exists, otherwise from the mounts.
    std::optional<Bytes> read(const std::string& path);
    // Reads `path` from the mounted archives/overlays only.
    std::optional<Bytes> readMounted(const std::string& path);
    bool existsMounted(const std::string& path);
    Vfs* vfs();
    const std::string& error() const { return error_; }
private:
    AssetOptions options_;
    std::unique_ptr<Vfs> vfs_;
    bool tried_ = false;
    std::string error_;
};

// ---- command-line helpers
std::optional<std::string> takeOption(std::vector<std::string>& args, const std::string& name);
std::vector<std::string> takeOptions(std::vector<std::string>& args, const std::string& name);
bool takeFlag(std::vector<std::string>& args, const std::string& name);
bool rejectUnknownOptions(const std::vector<std::string>& args);
std::string lower(std::string s);
bool endsWith(std::string_view s, std::string_view suffix);
bool startsWith(std::string_view s, std::string_view prefix);
int fail(const std::string& message);

// ---- commands
int cmdFsa(std::vector<std::string> args);
int cmdPalette(std::vector<std::string> args);
int cmdAudio(std::vector<std::string> args);
int cmdLevel(std::vector<std::string> args);
int cmdPsarc(std::vector<std::string> args);
int cmdInstrument(std::vector<std::string> args);

}  // namespace ss
