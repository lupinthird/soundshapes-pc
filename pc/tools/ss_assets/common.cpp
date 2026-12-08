#include "common.hpp"

#include "vfs.hpp"

#include <png.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <iterator>
#include <system_error>

namespace ss {

// Instantiate the recursive pair/vector members only after Json is complete.
Json::Json() = default;
Json::~Json() = default;
Json::Json(const Json&) = default;
Json::Json(Json&&) noexcept = default;
Json& Json::operator=(const Json&) = default;
Json& Json::operator=(Json&&) noexcept = default;

void putLe16(Bytes& b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void putLe32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 255); }
void putBe16(Bytes& b, uint16_t v) { b.push_back(v >> 8); b.push_back(v & 255); }
void putBe32(Bytes& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back((v >> (8 * i)) & 255); }

std::optional<Bytes> readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return data;
}

bool writeFile(const fs::path& path, const void* data, size_t size, std::string& err) {
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    if (ec) {
        err = "cannot create " + path.parent_path().string() + ": " + ec.message();
        return false;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (out && size) out.write(static_cast<const char*>(data), (std::streamsize)size);
    if (!out) {
        err = "cannot write " + path.string();
        return false;
    }
    return true;
}

std::string hexEncode(const uint8_t* data, size_t size) {
    static const char* digits = "0123456789abcdef";
    std::string s;
    s.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        s.push_back(digits[data[i] >> 4]);
        s.push_back(digits[data[i] & 15]);
    }
    return s;
}

bool hexDecode(std::string_view hex, Bytes& out) {
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        c = (char)std::tolower((unsigned char)c);
        return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    if (hex.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int a = nibble(hex[i]), b = nibble(hex[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back((uint8_t)(a << 4 | b));
    }
    return true;
}

// ---------------------------------------------------------------- zlib

bool looksLikeZlib(const uint8_t* data, size_t size) {
    return size >= 2 && (data[0] & 15) == 8 && (data[0] >> 4) <= 7 && ((data[0] << 8) | data[1]) % 31 == 0;
}

bool zInflate(const uint8_t* data, size_t size, Bytes& out) {
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) return false;
    zs.next_in = const_cast<Bytef*>(data);
    zs.avail_in = (uInt)size;
    out.clear();
    uint8_t buf[65536];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = buf;
        zs.avail_out = sizeof buf;
        rc = inflate(&zs, Z_NO_FLUSH);
        out.insert(out.end(), buf, buf + (sizeof buf - zs.avail_out));
        if (rc == Z_BUF_ERROR && zs.avail_in == 0) break;
    }
    inflateEnd(&zs);
    return rc == Z_STREAM_END;
}

Bytes zDeflate(const uint8_t* data, size_t size, int level) {
    uLongf bound = compressBound((uLong)size);
    Bytes out(bound);
    if (compress2(out.data(), &bound, data, (uLong)size, level) != Z_OK) return {};
    out.resize(bound);
    return out;
}

// ---------------------------------------------------------------- PNG

namespace {
struct PngReadState {
    const uint8_t* data;
    size_t size;
    size_t pos;
};
void pngRead(png_structp png, png_bytep out, png_size_t n) {
    auto* s = static_cast<PngReadState*>(png_get_io_ptr(png));
    if (s->pos + n > s->size) png_error(png, "truncated PNG");
    std::memcpy(out, s->data + s->pos, n);
    s->pos += n;
}
void pngWrite(png_structp png, png_bytep in, png_size_t n) {
    auto* out = static_cast<Bytes*>(png_get_io_ptr(png));
    out->insert(out->end(), in, in + n);
}
void pngFlush(png_structp) {}
void pngError(png_structp png, png_const_charp message) {
    auto* err = static_cast<std::string*>(png_get_error_ptr(png));
    if (err) *err = message;
    png_longjmp(png, 1);
}
void pngWarning(png_structp, png_const_charp) {}
}  // namespace

// Kept out of decodePng's setjmp frame so its vector growth is not clobbered.
[[gnu::noinline]] static bool readPngLayout(png_structp png, png_infop info, Image& image, std::vector<png_bytep>& rows,
                                               std::string& err) {
    png_read_info(png, info);
    const int colorType = png_get_color_type(png, info);
    const int depth = png_get_bit_depth(png, info);
    image = Image{};
    image.width = (int)png_get_image_width(png, info);
    image.height = (int)png_get_image_height(png, info);
    if (colorType == PNG_COLOR_TYPE_PALETTE) {
        image.indexed = true;
        if (depth < 8) png_set_packing(png);
        png_colorp plte = nullptr;
        int count = 0;
        png_get_PLTE(png, info, &plte, &count);
        png_bytep trns = nullptr;
        int trnsCount = 0;
        png_get_tRNS(png, info, &trns, &trnsCount, nullptr);
        for (int i = 0; i < count; ++i)
            image.palette.push_back({plte[i].red, plte[i].green, plte[i].blue,
                                     (uint8_t)(i < trnsCount ? trns[i] : 255)});
    } else {
        if (depth == 16) png_set_strip_16(png);
        if (depth < 8 && colorType == PNG_COLOR_TYPE_GRAY) png_set_expand_gray_1_2_4_to_8(png);
        if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
        if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
        png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    }
    png_read_update_info(png, info);
    const size_t rowBytes = png_get_rowbytes(png, info);
    const size_t expected = (size_t)image.width * (image.indexed ? 1 : 4);
    if (rowBytes != expected) {
        err = "unsupported PNG layout";
        return false;
    }
    image.pixels.resize(rowBytes * image.height);
    rows.resize(image.height);
    for (int y = 0; y < image.height; ++y) rows[y] = image.pixels.data() + rowBytes * y;
    return true;
}

bool decodePng(const uint8_t* data, size_t size, Image& image, std::string& err) {
    if (size < 8 || png_sig_cmp(data, 0, 8)) {
        err = "not a PNG";
        return false;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, &err, pngError, pngWarning);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        err = "libpng init failed";
        return false;
    }
    PngReadState state{data, size, 0};
    std::vector<png_bytep> rows;
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }
    png_set_read_fn(png, &state, pngRead);
    if (!readPngLayout(png, info, image, rows, err)) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }
    png_read_image(png, rows.data());
    png_read_end(png, nullptr);
    png_destroy_read_struct(&png, &info, nullptr);
    return true;
}

namespace {
struct PngTables {
    std::vector<png_color> plte;
    std::vector<png_byte> trns;
    int lastTranslucent = -1;
    std::vector<png_const_bytep> rows;
};

// libpng's longjmp target; all vector growth happens in encodePng.
[[gnu::noinline]] bool writePngStream(const Image& image, const PngTables& t, Bytes& out, std::string& err) {
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, &err, pngError, pngWarning);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!info) {
        png_destroy_write_struct(&png, nullptr);
        err = "libpng init failed";
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    png_set_write_fn(png, &out, pngWrite, pngFlush);
    png_set_IHDR(png, info, image.width, image.height, 8,
                 image.indexed ? PNG_COLOR_TYPE_PALETTE : PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (image.indexed) {
        png_set_PLTE(png, info, t.plte.data(), (int)t.plte.size());
        if (t.lastTranslucent >= 0) png_set_tRNS(png, info, t.trns.data(), t.lastTranslucent + 1, nullptr);
    }
    png_write_info(png, info);
    png_write_image(png, const_cast<png_bytepp>(t.rows.data()));
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    return true;
}
}  // namespace

bool encodePng(const Image& image, Bytes& out, std::string& err) {
    out.clear();
    PngTables t;
    if (image.indexed)
        for (size_t i = 0; i < image.palette.size(); ++i) {
            const auto& c = image.palette[i];
            t.plte.push_back({c[0], c[1], c[2]});
            t.trns.push_back(c[3]);
            if (c[3] != 255) t.lastTranslucent = (int)i;
        }
    const size_t rowBytes = (size_t)image.width * (image.indexed ? 1 : 4);
    for (int y = 0; y < image.height; ++y) t.rows.push_back(image.pixels.data() + rowBytes * y);
    out.reserve(rowBytes * image.height / 2 + 1024);
    return writePngStream(image, t, out, err);
}

bool writePng(const fs::path& path, const Image& image, std::string& err) {
    Bytes data;
    return encodePng(image, data, err) && writeFile(path, data, err);
}

// ---------------------------------------------------------------- JSON

Json Json::of(double v) {
    Json j;
    j.type = Type::Number;
    if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 1e15) {
        j.text = std::to_string((int64_t)v);
    } else {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.9g", std::isfinite(v) ? v : 0.0);
        j.text = buf;
    }
    return j;
}

const Json* Json::find(std::string_view key) const {
    for (const auto& [k, v] : members)
        if (k == key) return &v;
    return nullptr;
}

Json& Json::set(const std::string& key, Json value) {
    type = Type::Object;
    for (auto& [k, v] : members)
        if (k == key) return v = std::move(value);
    members.emplace_back(key, std::move(value));
    return members.back().second;
}

double Json::number(double fallback) const {
    return type == Type::Number ? std::strtod(text.c_str(), nullptr) : fallback;
}

int64_t Json::integer(int64_t fallback) const {
    return type == Type::Number ? (int64_t)std::llround(number()) : fallback;
}

namespace {
struct JsonParser {
    std::string_view s;
    size_t i = 0;
    std::string err;
    int depth = 0;

    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool failAt(const char* what) {
        if (err.empty()) err = std::string(what) + " at byte " + std::to_string(i);
        return false;
    }
    static void utf8(std::string& o, uint32_t cp) {
        if (cp < 0x80) o.push_back((char)cp);
        else if (cp < 0x800) { o.push_back((char)(0xc0 | cp >> 6)); o.push_back((char)(0x80 | (cp & 63))); }
        else if (cp < 0x10000) {
            o.push_back((char)(0xe0 | cp >> 12));
            o.push_back((char)(0x80 | ((cp >> 6) & 63)));
            o.push_back((char)(0x80 | (cp & 63)));
        } else {
            o.push_back((char)(0xf0 | cp >> 18));
            o.push_back((char)(0x80 | ((cp >> 12) & 63)));
            o.push_back((char)(0x80 | ((cp >> 6) & 63)));
            o.push_back((char)(0x80 | (cp & 63)));
        }
    }
    bool hex4(uint32_t& v) {
        if (i + 4 > s.size()) return failAt("bad \\u escape");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return failAt("bad \\u escape");
        }
        return true;
    }
    bool string(std::string& o) {
        if (s[i] != '"') return failAt("expected string");
        ++i;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') {
                o.push_back(c);
                continue;
            }
            if (i >= s.size()) break;
            c = s[i++];
            switch (c) {
            case 'n': o.push_back('\n'); break;
            case 't': o.push_back('\t'); break;
            case 'r': o.push_back('\r'); break;
            case 'b': o.push_back('\b'); break;
            case 'f': o.push_back('\f'); break;
            case 'u': {
                uint32_t cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xd800 && cp < 0xdc00 && i + 1 < s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    i += 2;
                    uint32_t lo;
                    if (!hex4(lo)) return false;
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                }
                utf8(o, cp);
                break;
            }
            default: o.push_back(c);
            }
        }
        if (i >= s.size()) return failAt("unterminated string");
        ++i;
        return true;
    }
    bool value(Json& v) {
        ws();
        if (i >= s.size()) return failAt("unexpected end");
        if (++depth > 512) return failAt("nesting too deep");
        bool ok = true;
        const char c = s[i];
        if (c == '{') {
            v = Json::object();
            ++i;
            ws();
            if (i < s.size() && s[i] == '}') ++i;
            else
                for (;;) {
                    ws();
                    std::string key;
                    if (i >= s.size() || !string(key)) { ok = failAt("expected key"); break; }
                    ws();
                    if (i >= s.size() || s[i] != ':') { ok = failAt("expected ':'"); break; }
                    ++i;
                    Json item;
                    if (!value(item)) { ok = false; break; }
                    v.members.emplace_back(std::move(key), std::move(item));
                    ws();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == '}') { ++i; break; }
                    ok = failAt("expected ',' or '}'");
                    break;
                }
        } else if (c == '[') {
            v = Json::array();
            ++i;
            ws();
            if (i < s.size() && s[i] == ']') ++i;
            else
                for (;;) {
                    Json item;
                    if (!value(item)) { ok = false; break; }
                    v.items.push_back(std::move(item));
                    ws();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == ']') { ++i; break; }
                    ok = failAt("expected ',' or ']'");
                    break;
                }
        } else if (c == '"') {
            v = Json::of("");
            ok = string(v.text);
        } else if (s.substr(i, 4) == "true") {
            v = Json::of(true);
            i += 4;
        } else if (s.substr(i, 5) == "false") {
            v = Json::of(false);
            i += 5;
        } else if (s.substr(i, 4) == "null") {
            v = Json{};
            i += 4;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            const size_t start = i;
            ++i;
            while (i < s.size() && (std::isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' ||
                                    s[i] == 'E' || s[i] == '+' || s[i] == '-'))
                ++i;
            v = Json{};
            v.type = Json::Type::Number;
            v.text = std::string(s.substr(start, i - start));
            char* end = nullptr;
            std::strtod(v.text.c_str(), &end);
            if (!end || *end) ok = failAt("bad number");
        } else {
            ok = failAt("unexpected character");
        }
        --depth;
        return ok;
    }
};

void escapeJson(std::string& o, const std::string& s) {
    o.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                o += buf;
            } else {
                o.push_back((char)c);
            }
        }
    }
    o.push_back('"');
}

void dump(std::string& o, const Json& v, int indent, int level) {
    auto newline = [&](int lvl) {
        if (!indent) return;
        o.push_back('\n');
        o.append((size_t)indent * lvl, ' ');
    };
    switch (v.type) {
    case Json::Type::Null: o += "null"; break;
    case Json::Type::Bool: o += v.boolean ? "true" : "false"; break;
    case Json::Type::Number: o += v.text; break;
    case Json::Type::String: escapeJson(o, v.text); break;
    case Json::Type::Array: {
        o.push_back('[');
        // Short arrays of scalars stay on one line.
        bool flat = v.items.size() <= 16;
        for (const auto& item : v.items) flat = flat && (item.type != Json::Type::Array && item.type != Json::Type::Object);
        for (size_t k = 0; k < v.items.size(); ++k) {
            if (k) o += flat && indent ? ", " : ",";
            if (!flat) newline(level + 1);
            dump(o, v.items[k], indent, level + 1);
        }
        if (!flat && !v.items.empty()) newline(level);
        o.push_back(']');
        break;
    }
    case Json::Type::Object:
        o.push_back('{');
        for (size_t k = 0; k < v.members.size(); ++k) {
            if (k) o.push_back(',');
            newline(level + 1);
            escapeJson(o, v.members[k].first);
            o += indent ? ": " : ":";
            dump(o, v.members[k].second, indent, level + 1);
        }
        if (!v.members.empty()) newline(level);
        o.push_back('}');
        break;
    }
}
}  // namespace

bool parseJson(std::string_view text, Json& out, std::string& err) {
    JsonParser p;
    p.s = text;
    // Tolerate a UTF-8 byte-order mark and trailing NULs written by some savers.
    if (text.substr(0, 3) == "\xef\xbb\xbf") p.i = 3;
    if (!p.value(out)) {
        err = p.err;
        return false;
    }
    p.ws();
    while (p.i < text.size() && text[p.i] == '\0') ++p.i;
    if (p.i != text.size()) {
        err = "trailing data at byte " + std::to_string(p.i);
        return false;
    }
    return true;
}

std::string dumpJson(const Json& value, int indent) {
    std::string o;
    dump(o, value, indent, 0);
    if (indent) o.push_back('\n');
    return o;
}

bool jsonEqual(const Json& a, const Json& b) {
    if (a.type != b.type) return false;
    switch (a.type) {
    case Json::Type::Null: return true;
    case Json::Type::Bool: return a.boolean == b.boolean;
    case Json::Type::Number: return a.text == b.text || a.number() == b.number();
    case Json::Type::String: return a.text == b.text;
    case Json::Type::Array:
        if (a.items.size() != b.items.size()) return false;
        for (size_t i = 0; i < a.items.size(); ++i)
            if (!jsonEqual(a.items[i], b.items[i])) return false;
        return true;
    case Json::Type::Object:
        if (a.members.size() != b.members.size()) return false;
        for (size_t i = 0; i < a.members.size(); ++i)
            if (a.members[i].first != b.members[i].first || !jsonEqual(a.members[i].second, b.members[i].second))
                return false;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- assets

bool takeAssetOptions(std::vector<std::string>& args, AssetOptions& options, std::string& err) {
    if (auto v = takeOption(args, "--psarc")) options.psarc = *v;
    for (auto& v : takeOptions(args, "--patch")) options.patches.push_back(v);
    for (auto& v : takeOptions(args, "--assets")) options.assetDirs.push_back(v);
    for (const auto& a : args)
        if (a == "--psarc" || a == "--patch" || a == "--assets") {
            err = a + " needs a value";
            return false;
        }
    return true;
}

AssetSource::AssetSource(AssetOptions options) : options_(std::move(options)) {}
AssetSource::~AssetSource() = default;

namespace {
std::string discoverArchive() {
    if (const char* env = std::getenv("SS_PSARC"); env && *env) return env;
    std::vector<fs::path> roots = {fs::current_path()};
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) roots.push_back(exe.parent_path());
    for (fs::path root : roots) {
        for (int up = 0; up < 4 && !root.empty(); ++up) {
            const fs::path candidate = root / "gamedata/NPUA80543/USRDIR/game_data.psarc";
            if (fs::exists(candidate, ec)) return candidate.string();
            if (root == root.parent_path()) break;
            root = root.parent_path();
        }
    }
    return {};
}
}  // namespace

Vfs* AssetSource::vfs() {
    if (tried_) return vfs_.get();
    tried_ = true;
    std::string base = options_.psarc.empty() ? discoverArchive() : options_.psarc;
    auto vfs = std::make_unique<Vfs>();
    if (base.empty()) {
        if (options_.assetDirs.empty()) {
            error_ = "no game archive found; pass --psarc PATH or set SS_PSARC";
            return nullptr;
        }
        for (const auto& dir : options_.assetDirs)
            if (!vfs->mountDirectory(dir)) {
                error_ = "failed to mount asset directory: " + dir;
                return nullptr;
            }
    } else if (!vfs->mountAssets(base, options_.patches, options_.assetDirs, true, error_)) {
        return nullptr;
    }
    vfs_ = std::move(vfs);
    return vfs_.get();
}

std::optional<Bytes> AssetSource::read(const std::string& path) {
    std::error_code ec;
    if (fs::is_regular_file(path, ec)) return readFile(path);
    return readMounted(path);
}

std::optional<Bytes> AssetSource::readMounted(const std::string& path) {
    Vfs* v = vfs();
    return v ? v->read(path) : std::nullopt;
}

bool AssetSource::existsMounted(const std::string& path) {
    Vfs* v = vfs();
    return v && v->exists(path);
}

// ---------------------------------------------------------------- args

std::optional<std::string> takeOption(std::vector<std::string>& args, const std::string& name) {
    std::optional<std::string> value;
    for (size_t i = 0; i < args.size();) {
        if (args[i] == name && i + 1 < args.size()) {
            value = args[i + 1];
            args.erase(args.begin() + i, args.begin() + i + 2);
        } else if (startsWith(args[i], name + "=")) {
            value = args[i].substr(name.size() + 1);
            args.erase(args.begin() + i);
        } else {
            ++i;
        }
    }
    return value;
}

std::vector<std::string> takeOptions(std::vector<std::string>& args, const std::string& name) {
    std::vector<std::string> values;
    while (auto v = takeOption(args, name)) values.push_back(*v);
    return values;
}

bool takeFlag(std::vector<std::string>& args, const std::string& name) {
    auto it = std::find(args.begin(), args.end(), name);
    if (it == args.end()) return false;
    args.erase(it);
    return true;
}

bool rejectUnknownOptions(const std::vector<std::string>& args) {
    for (const auto& a : args)
        if (a.size() > 1 && a[0] == '-' && a != "-") {
            std::fprintf(stderr, "ss_assets: unknown option %s\n", a.c_str());
            return false;
        }
    return true;
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool endsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

bool startsWith(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

int fail(const std::string& message) {
    std::fprintf(stderr, "ss_assets: %s\n", message.c_str());
    return 1;
}

}  // namespace ss
