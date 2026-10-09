#include "host.hpp"
#include "fsa.hpp"

#include <SDL3/SDL.h>
#include <png.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

struct Aff {
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    void mul(float x, float y, float& ox, float& oy) const {
        ox = a * x + b * y + tx;
        oy = c * x + d * y + ty;
    }
    Aff applied(const Aff& o) const {
        Aff r;
        r.a = a * o.a + b * o.c;
        r.b = a * o.b + b * o.d;
        r.tx = a * o.tx + b * o.ty + tx;
        r.c = c * o.a + d * o.c;
        r.d = c * o.b + d * o.d;
        r.ty = c * o.tx + d * o.ty + ty;
        return r;
    }
};

struct Glyph {
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    float w = 0.5f, h = 1, adv = 0.5f, bx = 0, yo = 0;
};

struct Font {
    int tex = 0;
    int imgW = 1, imgH = 1;
    float pixels = 256;
    std::unordered_map<int, Glyph> glyphs;
};

struct RecTri {
    int tex = 0;
    DrawVert v[3];
    float left = -1, right = 1, bottom = -1, top = 1;
};

struct DList {
    std::vector<Aff> mats{Aff{}};
    std::vector<std::array<float, 4>> colors{{{1, 1, 1, 1}}};
    std::vector<RecTri> tris;
    bool consumed = false;
    bool dirty = false;
    bool staticCapture = false;
    float lineWidth = 0.01f;
};

struct Shape {
    int type = 0;
    int quality = 0;
    std::vector<float> xy;
};

struct ShapeItem {
    bool box = false;
    int id = 0;
    double r = 0, w = 0, h = 0, x = 0, y = 0, rot = 0;
    std::vector<float> poly;
};

struct ShapeDef {
    std::vector<ShapeItem> items;
    bool sensor = false;
    double mass = 1;
    int category = 1;
};

struct Body {
    int id = 0;
    double x = 0, y = 0, vx = 0, vy = 0, ang = 0;
    double maxSpeed = 1e6;
    bool sensor = false;
    double mass = 1;
    int category = -1;
    int mask = -1;
    std::vector<ShapeItem> shapes;
    int entity = 0;
};

struct EntityRec {
    int id = 0;
    std::string type;
    std::vector<Body> bodies;
    Value behavior;
    bool enabled = true;
    bool alive = true;
    bool invisible = false;
    bool collected = false;
    bool stamp = false;
    bool placed = false;
    double placedX = 0, placedY = 0;
};

struct Anim {
    std::vector<int> frames;
    std::vector<std::vector<uint8_t>> index;
    std::vector<int> frameW;
    std::vector<int> frameH;
    uint8_t pal[16][4]{};
    std::string path;
    int cur = 0;
    int srcW = 1;
    int srcH = 1;
    double acc = 0;
    bool playing = true;
    bool once = false;
    bool indexed = false;
};

struct Vec2 {
    double x = 0, y = 0;
};

struct App::Detail {
    std::vector<DList> lists{DList{}};
    Font font;
    bool aspectView = true;
    double camX = 0, camY = 0, camZ = 0;
    int wokenSX = 1 << 30;
    int wokenSY = 1 << 30;
    std::unordered_map<int, bool> down;
    float padX = 0, padY = 0, padRX = 0, padRY = 0;
    std::unordered_map<std::string, std::array<float, 3>> colours;
    int colourScheme = 1;
    std::unordered_map<std::string, Sample> sounds;
    std::mt19937 rng{1};
    int nextEnt = 1;
    int nextBody = 1;
    int nextShape = 1;
    int nextProc = 1;
    std::unordered_map<int, std::shared_ptr<EntityRec>> entities;
    std::unordered_map<int, Value> entityValues;
    std::vector<std::pair<int, int>> collisions;
    struct Contact {
        int self = 0;
        int other = 0;
        double nx = 0, ny = 1;
        int selfShape = 0;
        int otherShape = 0;
        double px = 0, py = 0;
    };
    std::vector<Contact> contacts;
    std::unordered_set<unsigned long long> touching;
    Value active;
    std::vector<Value> stack;
    std::unordered_map<std::string, Value> processes;
    std::unordered_set<std::string> loadingScripts;
    bool building = false;
    int buildType = 0;
    std::vector<float> buildXY;
    double simMs = 0;
    bool seqRunning = false;
    int seqStep = -1;
    double seqAcc = 0;
    std::vector<std::vector<Value>> seqTriggers{32};
    bool paused = false;
    bool inputEnabled = true;
    bool modal = false;
    bool drawEntities = false;
    int soundsPlayed = 0;
    double viewScale = 1;
    std::unordered_map<std::string, int> keyCode;
    std::vector<Anim> anims;
    int codeSeq = 1;
};

bool levelHasStarted(const App& app);
bool readVec(const Value& v, double& x, double& y);

namespace {

// 120 BPM and eight steps per quarter note. Two steps fill one editor cell,
// so the 16-cell tutorial bar lasts two seconds.
constexpr double kSeqMsPerStep = 62.5;

// Bitmap pixels are square. The console draws the same frame 4/3 as wide and
// 2/3 as tall (960-wide layout, pixels twice as wide as they are tall).
int spriteDisplayW(int px) { return px > 1 ? px * 4 / 3 : px; }
int spriteDisplayH(int px) { return px > 1 ? px * 2 / 3 : px; }

void ensureGlobalScript(App& app, const std::string& name);
Value callMethod(App& app, const Value& obj, const char* name, const std::vector<Value>& args);
Value nativeFn(NativeFn fn);

double argN(const std::vector<Value>& a, size_t i, double d = 0) { return i < a.size() ? a[i].asNumber() : d; }
int argI(const std::vector<Value>& a, size_t i, int d = 0) { return i < a.size() ? (int)a[i].asInt() : d; }
std::string argS(const std::vector<Value>& a, size_t i) {
    if (i >= a.size()) return {};
    if (a[i].type == Value::Type::Str) return a[i].str;
    return {};
}
bool plotXY(const std::vector<Value>& b, float& x, float& y) {
    if (!b.empty() && b[0].type == Value::Type::Native && b[0].native && b[0].native->payload && b[0].native->typeName == "vector") {
        auto v = std::static_pointer_cast<Vec2>(b[0].native->payload);
        x = (float)v->x;
        y = (float)v->y;
        return true;
    }
    if (b.size() >= 2) {
        x = (float)argN(b, 0);
        y = (float)argN(b, 1);
        return true;
    }
    return false;
}
bool argB(const std::vector<Value>& a, size_t i, bool d = false) {
    return i < a.size() ? a[i].truthy() : d;
}

int keyOf(App& app, const char* name) {
    auto it = app.detail->keyCode.find(name);
    if (it != app.detail->keyCode.end()) return it->second;
    int id = app.detail->codeSeq++;
    app.detail->keyCode[name] = id;
    app.vm.setGlobal(name, Value::integer(id));
    return id;
}

bool keyDown(App& app, int code) {
    auto it = app.detail->down.find(code);
    return it != app.detail->down.end() && it->second;
}

Value makeVec(double x, double y);

Value vecBinary(BinOp op, const Vec2& self, const Value& other, bool reversed) {
    Vec2 o{other.type == Value::Type::Native && other.native && other.native->payload
               ? std::static_pointer_cast<Vec2>(other.native->payload)->x
               : 0,
           other.type == Value::Type::Native && other.native && other.native->payload
               ? std::static_pointer_cast<Vec2>(other.native->payload)->y
               : 0};
    bool otherVec = other.type == Value::Type::Native && other.native && other.native->typeName == "vector";
    double s = other.asNumber();
    if (op == BinOp::Add && otherVec) return makeVec(self.x + o.x, self.y + o.y);
    if (op == BinOp::Sub) {
        if (reversed && otherVec) return makeVec(o.x - self.x, o.y - self.y);
        if (otherVec) return makeVec(self.x - o.x, self.y - o.y);
        if (reversed) return makeVec(s - self.x, s - self.y);
        return makeVec(self.x - s, self.y - s);
    }
    if (op == BinOp::Mul) return makeVec(self.x * s, self.y * s);
    if (op == BinOp::Div) {
        if (reversed) return Value::nul();
        if (s == 0) return makeVec(0, 0);
        return makeVec(self.x / s, self.y / s);
    }
    return Value::nul();
}

Value makeVec(double x, double y) {
    auto n = makeNative("vector");
    n->payload = std::make_shared<Vec2>(Vec2{x, y});
    n->getter = [](VM&, const Value& self, const std::string& name) -> Value {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        if (name == "x") return Value::floating(v->x);
        if (name == "y") return Value::floating(v->y);
        return Value::nul();
    };
    n->setter = [](VM&, const Value& self, const std::string& name, const Value& val) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        if (name == "x") v->x = val.asNumber();
        if (name == "y") v->y = val.asNumber();
    };
    n->binaryOp = [](VM&, BinOp op, const Value& self, const Value& other, bool reversed, Value& out) {
        if (self.native->typeName != "vector") return false;
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        if (op == BinOp::Add || op == BinOp::Sub || op == BinOp::Mul || op == BinOp::Div) {
            Value r = vecBinary(op, *v, other, reversed);
            if (r.isNull() && op != BinOp::Add) return false;
            if (r.isNull()) return false;
            out = r;
            return true;
        }
        return false;
    };
    n->methods["length"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        return Value::floating(std::hypot(v->x, v->y));
    };
    n->methods["distance"] = [](VM&, const Value& self, const std::vector<Value>& args) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        double ox = 0, oy = 0;
        if (!args.empty() && args[0].type == Value::Type::Native && args[0].native && args[0].native->payload) {
            auto o = std::static_pointer_cast<Vec2>(args[0].native->payload);
            ox = o->x;
            oy = o->y;
        }
        return Value::floating(std::hypot(ox - v->x, oy - v->y));
    };
    n->methods["getVectorToPoint"] = [](VM&, const Value& self, const std::vector<Value>& args) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        double ox = 0, oy = 0;
        if (!args.empty() && args[0].type == Value::Type::Native && args[0].native && args[0].native->payload) {
            auto o = std::static_pointer_cast<Vec2>(args[0].native->payload);
            ox = o->x;
            oy = o->y;
        }
        return makeVec(ox - v->x, oy - v->y);
    };
    n->methods["getNormalized"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        double len = std::hypot(v->x, v->y);
        if (len == 0) return makeVec(0, 0);
        return makeVec(v->x / len, v->y / len);
    };
    n->methods["getLeftNormal"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        return makeVec(-v->y, v->x);
    };
    n->methods["getRightNormal"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        return makeVec(v->y, -v->x);
    };
    n->methods["getVectorToPointNormalized"] = [](VM&, const Value& self, const std::vector<Value>& args) {
        auto v = std::static_pointer_cast<Vec2>(self.native->payload);
        double ox = 0, oy = 0;
        if (!args.empty() && args[0].type == Value::Type::Native && args[0].native && args[0].native->payload) {
            auto o = std::static_pointer_cast<Vec2>(args[0].native->payload);
            ox = o->x;
            oy = o->y;
        }
        double dx = ox - v->x, dy = oy - v->y;
        double len = std::hypot(dx, dy);
        if (len == 0) return makeVec(0, 0);
        return makeVec(dx / len, dy / len);
    };
    return Value::makeNative(n);
}

bool loadPng(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, data, size)) return false;
    image.format = PNG_FORMAT_RGBA;
    rgba.resize(PNG_IMAGE_SIZE(image));
    if (!png_image_finish_read(&image, nullptr, rgba.data(), 0, nullptr)) {
        png_image_free(&image);
        return false;
    }
    w = (int)image.width;
    h = (int)image.height;
    return true;
}

void skipWs(const std::string& s, size_t& i) {
    while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
}

Value parseJson(VM& vm, const std::string& s, size_t& i);

Value parseJson(VM& vm, const std::string& s, size_t& i) {
    skipWs(s, i);
    if (i >= s.size()) return Value::nul();
    char c = s[i];
    if (c == '"') {
        ++i;
        std::string o;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                ++i;
                if (s[i] == 'n') o.push_back('\n');
                else if (s[i] == 't') o.push_back('\t');
                else o.push_back(s[i]);
            } else o.push_back(s[i]);
            ++i;
        }
        if (i < s.size()) ++i;
        return Value::string(o);
    }
    if (c == '{') {
        ++i;
        auto t = makeTable();
        skipWs(s, i);
        if (i < s.size() && s[i] == '}') {
            ++i;
            return Value::makeTable(t);
        }
        while (i < s.size()) {
            Value k = parseJson(vm, s, i);
            skipWs(s, i);
            if (i < s.size() && s[i] == ':') ++i;
            Value v = parseJson(vm, s, i);
            t->set(k.type == Value::Type::Str ? k : Value::string(vm.stringify(k)), v);
            skipWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') ++i;
            break;
        }
        return Value::makeTable(t);
    }
    if (c == '[') {
        ++i;
        auto t = makeTable();
        int64_t n = 0;
        skipWs(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return Value::makeTable(t);
        }
        while (i < s.size()) {
            t->set(Value::integer(n++), parseJson(vm, s, i));
            skipWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == ']') ++i;
            break;
        }
        return Value::makeTable(t);
    }
    if (s.compare(i, 4, "true") == 0) {
        i += 4;
        return Value::boolean(true);
    }
    if (s.compare(i, 5, "false") == 0) {
        i += 5;
        return Value::boolean(false);
    }
    if (s.compare(i, 4, "null") == 0) {
        i += 4;
        return Value::nul();
    }
    size_t start = i;
    if (c == '-' || std::isdigit((unsigned char)c)) {
        ++i;
        bool flt = false;
        while (i < s.size() && (std::isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
            if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') flt = true;
            ++i;
        }
        std::string num = s.substr(start, i - start);
        if (flt) return Value::floating(std::strtod(num.c_str(), nullptr));
        return Value::integer(std::strtoll(num.c_str(), nullptr, 10));
    }
    return Value::nul();
}

void writeJson(std::ostream& o, const Value& v, std::unordered_set<const Table*>& stack) {
    switch (v.type) {
    case Value::Type::Null: o << "null"; break;
    case Value::Type::Int: o << v.i; break;
    case Value::Type::Float: o << v.f; break;
    case Value::Type::Str: {
        o << '"';
        for (char c : v.str) {
            if (c == '"' || c == '\\') o << '\\' << c;
            else if (c == '\n') o << "\\n";
            else o << c;
        }
        o << '"';
        break;
    }
    case Value::Type::Table: {
        if (!v.table || stack.count(v.table.get())) {
            o << "null";
            break;
        }
        stack.insert(v.table.get());
        bool array = true;
        for (size_t i = 0; i < v.table->entries.size(); ++i) {
            if (v.table->entries[i].key.type != Value::Type::Int || v.table->entries[i].key.i != (int64_t)i) array = false;
        }
        if (array) {
            o << '[';
            for (size_t i = 0; i < v.table->entries.size(); ++i) {
                if (i) o << ',';
                writeJson(o, v.table->entries[i].val, stack);
            }
            o << ']';
        } else {
            o << '{';
            bool first = true;
            for (auto& e : v.table->entries) {
                if (!first) o << ',';
                first = false;
                Value key = e.key.type == Value::Type::Str ? e.key : Value::string(std::to_string(e.key.asInt()));
                writeJson(o, key, stack);
                o << ':';
                writeJson(o, e.val, stack);
            }
            o << '}';
        }
        stack.erase(v.table.get());
        break;
    }
    default: o << "null"; break;
    }
}

Value parseValueToken(const std::string& v) {
    if (v.empty()) return Value::string(v);
    char* end = nullptr;
    if (v.find('.') != std::string::npos || v.find('e') != std::string::npos || v.find('E') != std::string::npos) {
        double d = std::strtod(v.c_str(), &end);
        if (end && *end == 0) return Value::floating(d);
    } else {
        long long n = std::strtoll(v.c_str(), &end, 10);
        if (end && *end == 0 && end != v.c_str()) return Value::integer(n);
    }
    return Value::string(v);
}

struct XmlP {
    const std::string& s;
    size_t i = 0;
    void skip() {
        while (i < s.size()) {
            if (std::isspace((unsigned char)s[i])) {
                ++i;
                continue;
            }
            if (s.compare(i, 4, "<!--") == 0) {
                i += 4;
                while (i + 2 < s.size() && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) ++i;
                i = std::min(i + 3, s.size());
                continue;
            }
            break;
        }
    }
};

bool readTag(XmlP& p, std::string& name, std::unordered_map<std::string, std::string>& attr, bool& closing, bool& self) {
    p.skip();
    if (p.i >= p.s.size() || p.s[p.i] != '<') return false;
    ++p.i;
    closing = false;
    self = false;
    if (p.i < p.s.size() && p.s[p.i] == '/') {
        closing = true;
        ++p.i;
    }
    name.clear();
    while (p.i < p.s.size() && (std::isalnum((unsigned char)p.s[p.i]) || p.s[p.i] == '_' || p.s[p.i] == ':')) name.push_back(p.s[p.i++]);
    attr.clear();
    while (p.i < p.s.size() && p.s[p.i] != '>' && p.s[p.i] != '/') {
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        if (p.i < p.s.size() && (p.s[p.i] == '>' || p.s[p.i] == '/')) break;
        std::string k;
        while (p.i < p.s.size() && (std::isalnum((unsigned char)p.s[p.i]) || p.s[p.i] == '_' || p.s[p.i] == ':')) k.push_back(p.s[p.i++]);
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        if (p.i < p.s.size() && p.s[p.i] == '=') ++p.i;
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        std::string v;
        if (p.i < p.s.size() && (p.s[p.i] == '"' || p.s[p.i] == '\'')) {
            char q = p.s[p.i++];
            while (p.i < p.s.size() && p.s[p.i] != q) v.push_back(p.s[p.i++]);
            if (p.i < p.s.size()) ++p.i;
        }
        if (!k.empty()) attr[k] = v;
    }
    if (p.i < p.s.size() && p.s[p.i] == '/') {
        self = true;
        ++p.i;
    }
    if (p.i < p.s.size() && p.s[p.i] == '>') ++p.i;
    return !name.empty();
}

Value parseXmlChildren(XmlP& p);

Value parseXmlChildren(XmlP& p) {
    auto table = makeTable();
    int64_t next = 0;
    for (;;) {
        p.skip();
        if (p.i >= p.s.size()) break;
        if (p.s[p.i] != '<') break;
        if (p.i + 1 < p.s.size() && p.s[p.i + 1] == '/') break;
        std::string name;
        std::unordered_map<std::string, std::string> attr;
        bool closing = false, self = false;
        size_t mark = p.i;
        if (!readTag(p, name, attr, closing, self)) break;
        if (closing) {
            p.i = mark;
            break;
        }
        Value child = Value::nul();
        if (name == "element") child = parseValueToken(attr["value"]);
        else if (name == "tableElement") child = self ? Value::makeTable(makeTable()) : parseXmlChildren(p);
        else {
            if (!self) {
                std::string dummy;
                std::unordered_map<std::string, std::string> da;
                bool c = false, sf = false;
                while (p.i < p.s.size()) {
                    size_t m2 = p.i;
                    if (!readTag(p, dummy, da, c, sf)) break;
                    if (c && dummy == name) break;
                    if (!c && !sf) {
                        while (p.i < p.s.size() && !(p.s[p.i] == '<' && p.i + 1 < p.s.size() && p.s[p.i + 1] == '/')) ++p.i;
                    }
                    (void)m2;
                }
            }
            continue;
        }
        if (!self && name == "tableElement") {
            std::string en;
            std::unordered_map<std::string, std::string> ea;
            bool c = false, sf = false;
            readTag(p, en, ea, c, sf);
        }
        if (attr.count("key")) table->set(Value::string(attr["key"]), child);
        else table->set(Value::integer(next++), child);
    }
    return Value::makeTable(table);
}

Value parseXml(const std::string& text) {
    XmlP p{text, 0};
    return parseXmlChildren(p);
}

DList& dlist(App& app, int idx) {
    if (idx < 0) idx = 0;
    if ((int)app.detail->lists.size() <= idx) app.detail->lists.resize(idx + 1);
    return app.detail->lists[idx];
}

void viewRect(const App& app, float& left, float& right, float& bottom, float& top);
Value loadTexturePath(App& app, const std::string& path);

void tri(App& app, int li, int tex, float x0, float y0, float x1, float y1, float x2, float y2, float u0, float v0,
         float u1, float v1, float u2, float v2) {
    auto& L = dlist(app, li);
    const Aff& m = L.mats.back();
    auto c = L.colors.back();
    auto pt = [&](float x, float y, float u, float v) {
        DrawVert vert;
        m.mul(x, y, vert.x, vert.y);
        vert.r = c[0];
        vert.g = c[1];
        vert.b = c[2];
        vert.a = c[3];
        vert.u = u;
        vert.v = v;
        return vert;
    };
    RecTri rec;
    rec.tex = tex;
    rec.v[0] = pt(x0, y0, u0, v0);
    rec.v[1] = pt(x1, y1, u1, v1);
    rec.v[2] = pt(x2, y2, u2, v2);
    viewRect(app, rec.left, rec.right, rec.bottom, rec.top);
    if (li == 0) app.draw.addTriangles(tex, {rec.v[0], rec.v[1], rec.v[2]}, rec.left, rec.right, rec.bottom, rec.top);
    else {
        L.tris.push_back(rec);
        L.dirty = true;
    }
}

void quad(App& app, int li, int tex, const float* xy, const float* uv) {
    tri(app, li, tex, xy[0], xy[1], xy[2], xy[3], xy[4], xy[5], uv[0], uv[1], uv[2], uv[3], uv[4], uv[5]);
    tri(app, li, tex, xy[0], xy[1], xy[4], xy[5], xy[6], xy[7], uv[0], uv[1], uv[4], uv[5], uv[6], uv[7]);
}

void emitShape(App& app, int li, const Shape& sh) {
    const auto& xy = sh.xy;
    auto emitLine = [&](float x0, float y0, float x1, float y1) {
        float dx = x1 - x0, dy = y1 - y0;
        float len = std::hypot(dx, dy);
        if (len < 1e-6f) return;
        float w = dlist(app, li).lineWidth * 0.5f;
        float nx = -dy / len * w, ny = dx / len * w;
        float q[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
        float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
        quad(app, li, 0, q, uv);
    };
    auto emitTri = [&](size_t i) {
        tri(app, li, 0, xy[i], xy[i + 1], xy[i + 2], xy[i + 3], xy[i + 4], xy[i + 5], 0, 0, 1, 0, 1, 1);
    };
    if (sh.type == 6) {
        for (size_t i = 0; i + 7 < xy.size(); i += 8) {
            float q[8] = {xy[i], xy[i + 1], xy[i + 2], xy[i + 3], xy[i + 4], xy[i + 5], xy[i + 6], xy[i + 7]};
            float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
            quad(app, li, 0, q, uv);
        }
    } else if (sh.type == 0) {
        for (size_t i = 0; i + 3 < xy.size(); i += 4) emitLine(xy[i], xy[i + 1], xy[i + 2], xy[i + 3]);
    } else if (sh.type == 1 || sh.type == 2) {
        for (size_t i = 0; i + 3 < xy.size(); i += 2) emitLine(xy[i], xy[i + 1], xy[i + 2], xy[i + 3]);
        if (sh.type == 2 && xy.size() >= 4) emitLine(xy[xy.size() - 2], xy[xy.size() - 1], xy[0], xy[1]);
    } else if (sh.type == 3) {
        for (size_t i = 0; i + 5 < xy.size(); i += 6) emitTri(i);
    } else if (sh.type == 4 && xy.size() >= 6) {
        for (size_t i = 0; i + 5 < xy.size(); i += 2) emitTri(i);
    } else if (sh.type == 5 && xy.size() >= 6) {
        for (size_t i = 2; i + 3 < xy.size(); i += 2)
            tri(app, li, 0, xy[0], xy[1], xy[i], xy[i + 1], xy[i + 2], xy[i + 3], 0, 0, 1, 0, 1, 1);
    }
}

Value makeShapeValue(App& app, const std::shared_ptr<Shape>& sh) {
    auto o = makeNative("shape");
    o->payload = sh;
    o->methods["plotVertex"] = [sh](VM&, const Value&, const std::vector<Value>& b) {
        float x = 0, y = 0;
        if (!plotXY(b, x, y)) return Value::nul();
        sh->xy.push_back(x);
        sh->xy.push_back(y);
        return Value::nul();
    };
    o->methods["endShape"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    o->methods["draw"] = [&app, sh](VM&, const Value&, const std::vector<Value>&) {
        emitShape(app, 0, *sh);
        return Value::nul();
    };
    o->methods["getQuality"] = [sh](VM&, const Value&, const std::vector<Value>&) { return Value::integer(sh->quality); };
    o->methods["reset"] = [sh](VM&, const Value&, const std::vector<Value>&) {
        sh->xy.clear();
        return Value::nul();
    };
    o->methods["setAsFilledCircle"] = [sh](VM&, const Value&, const std::vector<Value>& a) {
        float r = (float)argN(a, 0, 1);
        int unique = std::max(3, sh->quality - 2);
        sh->type = 5;
        sh->xy.clear();
        sh->xy.push_back(0);
        sh->xy.push_back(0);
        for (int i = 0; i <= unique; ++i) {
            float ang = (float)i / (float)unique * 6.2831853f;
            sh->xy.push_back(std::cos(ang) * r);
            sh->xy.push_back(std::sin(ang) * r);
        }
        return Value::nul();
    };
    o->methods["plotVertices"] = [&app, sh](VM&, const Value&, const std::vector<Value>& a) {
        int n = (int)sh->xy.size() / 2;
        int from = argI(a, 0, 0);
        int to = argI(a, 1, n - 1);
        if (from < 0) from = 0;
        if (to >= n) to = n - 1;
        for (int i = from; i <= to; ++i) {
            app.detail->buildXY.push_back(sh->xy[(size_t)i * 2]);
            app.detail->buildXY.push_back(sh->xy[(size_t)i * 2 + 1]);
        }
        return Value::nul();
    };
    return Value::makeNative(o);
}

void bindDraw(App& app, const std::shared_ptr<Native>& n, int li) {
    n->methods["pushMatrix"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto& L = dlist(app, li);
        L.mats.push_back(L.mats.back());
        return Value::nul();
    };
    n->methods["popMatrix"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto& L = dlist(app, li);
        if (L.mats.size() > 1) L.mats.pop_back();
        return Value::nul();
    };
    n->methods["translate"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        Aff t;
        float x = 0, y = 0;
        if (!plotXY(a, x, y)) {
            x = (float)argN(a, 0);
            y = (float)argN(a, 1);
        }
        t.tx = x;
        t.ty = y;
        auto& L = dlist(app, li);
        // New transform is local: it applies before the matrix already on the stack.
        L.mats.back() = L.mats.back().applied(t);
        return Value::nul();
    };
    n->methods["scale"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        Aff s;
        s.a = (float)argN(a, 0, 1);
        s.d = (float)argN(a, 1, s.a);
        auto& L = dlist(app, li);
        L.mats.back() = L.mats.back().applied(s);
        return Value::nul();
    };
    n->methods["rotateZ"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        float ang = (float)argN(a, 0);
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "vector" && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            ang = (float)std::atan2(v->y, v->x);
        }
        float co = std::cos(ang), si = std::sin(ang);
        Aff r;
        r.a = co;
        r.b = -si;
        r.c = si;
        r.d = co;
        auto& L = dlist(app, li);
        L.mats.back() = L.mats.back().applied(r);
        return Value::nul();
    };
    n->methods["rotate"] = n->methods["rotateZ"];
    n->methods["pushAttributes"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto& L = dlist(app, li);
        L.colors.push_back(L.colors.back());
        return Value::nul();
    };
    n->methods["popAttributes"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto& L = dlist(app, li);
        if (L.colors.size() > 1) L.colors.pop_back();
        return Value::nul();
    };
    n->methods["setColour"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        auto& c = dlist(app, li).colors.back();
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "colour" && a[0].native->payload) {
            auto rgb = std::static_pointer_cast<std::array<float, 4>>(a[0].native->payload);
            c = *rgb;
            return Value::nul();
        }
        if (!a.empty() && a[0].type == Value::Type::Str) {
            auto it = app.detail->colours.find(a[0].str);
            if (it != app.detail->colours.end()) {
                float alpha = a.size() > 1 ? (float)argN(a, 1, 1) : 1.f;
                c = {it->second[0], it->second[1], it->second[2], alpha};
                return Value::nul();
            }
        }
        c[0] = (float)argN(a, 0, 1);
        c[1] = (float)argN(a, 1, 1);
        c[2] = (float)argN(a, 2, 1);
        c[3] = (float)argN(a, 3, 1);
        return Value::nul();
    };
    n->methods["setColor"] = n->methods["setColour"];
    n->methods["setInterpolatedColour"] = n->methods["setColour"];
    n->methods["clear"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto c = dlist(app, li).colors.back();
        app.draw.addClear(c[0], c[1], c[2], c[3]);
        return Value::nul();
    };
    n->methods["clearDepthBuffer"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    n->methods["clearStencilBuffer"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    n->methods["setLineWidth"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        dlist(app, li).lineWidth = (float)argN(a, 0, 0.01);
        return Value::nul();
    };
    n->methods["beginShape"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->building = true;
        app.detail->buildType = argI(a, 0);
        app.detail->buildXY.clear();
        auto sh = std::make_shared<Shape>();
        sh->type = app.detail->buildType;
        return makeShapeValue(app, sh);
    };
    n->methods["plotVertex"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        float x = 0, y = 0;
        if (!plotXY(a, x, y)) return Value::nul();
        app.detail->buildXY.push_back(x);
        app.detail->buildXY.push_back(y);
        return Value::nul();
    };
    n->methods["endShape"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        auto sh = std::make_shared<Shape>();
        sh->type = app.detail->buildType;
        sh->xy = app.detail->buildXY;
        app.detail->buildXY.clear();
        app.detail->building = false;
        emitShape(app, li, *sh);
        return makeShapeValue(app, sh);
    };
    n->methods["drawShape"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        if (a.empty() || a[0].type != Value::Type::Native || !a[0].native || !a[0].native->payload) return Value::nul();
        if (a[0].native->typeName != "shape") return Value::nul();
        emitShape(app, li, *std::static_pointer_cast<Shape>(a[0].native->payload));
        return Value::nul();
    };
    n->methods["draw"] = n->methods["drawShape"];
    n->methods["drawAnimation"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        if (a.empty() || a[0].type != Value::Type::Native || !a[0].native || a[0].native->typeName != "animation")
            return Value::nul();
        int id = a[0].native->tag;
        if (id < 0 || id >= (int)app.detail->anims.size()) return Value::nul();
        auto& an = app.detail->anims[(size_t)id];
        if (an.frames.empty()) return Value::nul();
        int tex = an.frames[(size_t)(an.cur % (int)an.frames.size())];
        if (tex <= 0) return Value::nul();
        // Callers translate to the bottom left and scale by the animation size.
        float xy[8] = {0, 0, 1, 0, 1, 1, 0, 1};
        float uv[8] = {0, 1, 1, 1, 1, 0, 0, 0};
        quad(app, li, tex, xy, uv);
        return Value::nul();
    };
    n->methods["drawTextureByHandle"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        int tex = 0;
        bool wantedTex = false;
        std::string path;
        std::vector<float> nums;
        nums.reserve(8);
        for (const auto& arg : a) {
            if (arg.type == Value::Type::Str) {
                if (path.empty() && arg.str.find('/') != std::string::npos) path = arg.str;
                continue;
            }
            if (arg.type == Value::Type::Native && arg.native) {
                if (arg.native->typeName == "texture") {
                    wantedTex = true;
                    tex = arg.native->tag;
                    if (path.empty() && arg.native->fields.count("path")) path = arg.native->fields["path"].str;
                }
                continue;
            }
            if (arg.type == Value::Type::Int || arg.type == Value::Type::Float) nums.push_back((float)arg.asNumber());
        }
        float xy[8], uv[8] = {0, 1, 1, 1, 1, 0, 0, 0};
        if (nums.size() >= 8) {
            for (int k = 0; k < 8; ++k) xy[k] = nums[k];
        } else if (nums.size() >= 4) {
            float x = nums[0], y = nums[1], w = nums[2], h = nums[3];
            float q[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
            std::copy(q, q + 8, xy);
        } else return Value::nul();
        if (tex <= 0 && !path.empty()) {
            Value loaded = loadTexturePath(app, path);
            if (loaded.type == Value::Type::Native && loaded.native && loaded.native->tag > 0) tex = loaded.native->tag;
            wantedTex = true;
        }
        if (levelHasStarted(app) && path.find("loadingScreens/") != std::string::npos) return Value::nul();
        if (tex <= 0 && (wantedTex || !path.empty())) return Value::nul();
        quad(app, li, tex, xy, uv);
        return Value::nul();
    };
    n->methods["drawTexture"] = n->methods["drawTextureByHandle"];
    n->methods["callDrawList"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        if (a.empty() || a[0].type != Value::Type::Native || !a[0].native) return Value::nul();
        int child = a[0].native->tag;
        if (child < 0 || child >= (int)app.detail->lists.size() || child == li) return Value::nul();
        auto& src = app.detail->lists[(size_t)child];
        auto& dst = dlist(app, li);
        src.consumed = true;
        const Aff& m = dst.mats.back();
        float left, right, bottom, top;
        viewRect(app, left, right, bottom, top);
        for (const auto& t : src.tris) {
            RecTri o = t;
            for (int k = 0; k < 3; ++k) {
                float x, y;
                m.mul(t.v[k].x, t.v[k].y, x, y);
                o.v[k].x = x;
                o.v[k].y = y;
            }
            o.left = left;
            o.right = right;
            o.bottom = bottom;
            o.top = top;
            if (li == 0) app.draw.addTriangles(o.tex, {o.v[0], o.v[1], o.v[2]}, left, right, bottom, top);
            else dst.tris.push_back(o);
        }
        if (li != 0) dst.dirty = true;
        return Value::nul();
    };
    n->methods["print"] = [&app, li](VM&, const Value&, const std::vector<Value>& a) {
        // print(x, y, z, text, size, align) places one run.
        // print(left, right, bottom, top, text, size, align) wraps into that box.
        // "^^" is a forced line break in the tutorial strings.
        bool boxed = a.size() >= 5 && a[4].type == Value::Type::Str;
        float left = 0, right = 0, boxBottom = 0, boxTop = 0, x = 0, y = 0;
        std::string text;
        float size = 0.04f;
        int align = 0;
        if (boxed) {
            left = (float)argN(a, 0);
            right = (float)argN(a, 1);
            boxBottom = (float)argN(a, 2);
            boxTop = (float)argN(a, 3);
            text = a[4].str;
            if (a.size() > 5 && a[5].type != Value::Type::Table) size = (float)argN(a, 5, size);
            if (a.size() > 6 && a[6].type != Value::Type::Table) align = argI(a, 6);
        } else {
            x = (float)argN(a, 0);
            y = (float)argN(a, 1);
            size_t ti = 2;
            while (ti < a.size() && a[ti].type != Value::Type::Str) ++ti;
            if (ti < a.size()) text = a[ti].str;
            if (ti + 1 < a.size() && a[ti + 1].type != Value::Type::Table) size = (float)argN(a, ti + 1, size);
            if (ti + 2 < a.size() && a[ti + 2].type != Value::Type::Table) align = argI(a, ti + 2);
        }
        Value info;
        if (!a.empty() && a.back().type == Value::Type::Table) info = a.back();
        bool drawText = true;
        if (info.table) {
            Value sd = info.table->get(Value::string("shouldDraw"));
            if (!sd.isNull() && !sd.truthy()) drawText = false;
        }
        auto advOf = [&](unsigned char ch) {
            auto it = app.detail->font.glyphs.find(ch);
            return (it == app.detail->font.glyphs.end() ? 0.5f : it->second.adv) * size;
        };
        auto widthOf = [&](const std::string& s) {
            float w = 0;
            for (unsigned char ch : s) w += advOf(ch);
            return w;
        };
        std::vector<std::string> lines;
        float maxW = boxed ? right - left : 0;
        auto pushWrapped = [&](const std::string& para) {
            if (maxW <= size) {
                lines.push_back(para);
                return;
            }
            std::string cur;
            float w = 0;
            auto flush = [&] {
                lines.push_back(cur);
                cur.clear();
                w = 0;
            };
            size_t i = 0;
            while (i < para.size()) {
                size_t j = para.find(' ', i);
                if (j == std::string::npos) j = para.size();
                std::string word = para.substr(i, j - i);
                float ww = widthOf(word);
                if (!cur.empty() && w + ww > maxW) flush();
                if (ww > maxW) {
                    for (unsigned char ch : word) {
                        float aw = advOf(ch);
                        if (!cur.empty() && w + aw > maxW) flush();
                        cur.push_back((char)ch);
                        w += aw;
                    }
                } else {
                    cur += word;
                    w += ww;
                }
                if (j < para.size()) {
                    float sw = advOf(' ');
                    if (!cur.empty() && w + sw > maxW) flush();
                    else {
                        cur.push_back(' ');
                        w += sw;
                    }
                    i = j + 1;
                } else i = j;
            }
            if (!cur.empty() || lines.empty()) lines.push_back(cur);
        };
        size_t at = 0;
        while (at <= text.size()) {
            size_t br = text.find("^^", at);
            if (br == std::string::npos) {
                pushWrapped(text.substr(at));
                break;
            }
            pushWrapped(text.substr(at, br - at));
            at = br + 2;
        }
        if (lines.empty()) lines.push_back("");
        int nlines = (int)lines.size();
        float widest = 0;
        for (auto& ln : lines) widest = std::max(widest, widthOf(ln));
        float blockTop = boxed ? (boxTop == 0 && boxBottom == 0 ? nlines * size : boxTop) : y + size;
        float blockBottom = boxed ? (boxTop == 0 && boxBottom == 0 ? 0 : boxTop - nlines * size) : y - (nlines - 1) * size;
        float anchor = boxed ? (left + right) * 0.5f : x;
        float pen0 = boxed ? left : x;
        if (!boxed && align == 1) pen0 = x - widest * 0.5f;
        if (!boxed && align == 2) pen0 = x - widest;
        if (boxed && align == 1) pen0 = anchor - widest * 0.5f;
        if (boxed && align == 2) pen0 = right - widest;
        if (info.table) {
            info.table->set(Value::string("left"), Value::floating(boxed && align == 1 ? anchor - widest * 0.5f : pen0));
            info.table->set(Value::string("right"), Value::floating((boxed && align == 1 ? anchor - widest * 0.5f : pen0) + widest));
            info.table->set(Value::string("bottom"), Value::floating(blockBottom));
            info.table->set(Value::string("top"), Value::floating(blockTop));
            info.table->set(Value::string("numLines"), Value::integer(nlines));
        }
        if (!drawText) return Value::floating(size);
        int tex = app.detail->font.tex;
        for (int li2 = 0; li2 < nlines; ++li2) {
            float baseline = boxed ? blockTop - (li2 + 1) * size : y - li2 * size;
            float lineW = widthOf(lines[li2]);
            float pen = boxed ? (align == 1 ? anchor - lineW * 0.5f : align == 2 ? right - lineW : left) : pen0;
            if (!boxed && align == 1) pen = x - lineW * 0.5f;
            if (!boxed && align == 2) pen = x - lineW;
            for (unsigned char ch : lines[li2]) {
                auto it = app.detail->font.glyphs.find(ch);
                Glyph g;
                if (it != app.detail->font.glyphs.end()) g = it->second;
                else {
                    g.w = 0.4f;
                    g.h = 0.8f;
                    g.adv = 0.5f;
                }
                float gx = pen + g.bx * size;
                float gy = baseline + g.yo * size;
                float q[8] = {gx, gy, gx + g.w * size, gy, gx + g.w * size, gy + g.h * size, gx, gy + g.h * size};
                float uv[8] = {g.u0, g.v1, g.u1, g.v1, g.u1, g.v0, g.u0, g.v0};
                if (tex) quad(app, li, tex, q, uv);
                pen += g.adv * size;
            }
        }
        return Value::floating(size);
    };
    n->methods["printUntranslated"] = n->methods["print"];
    n->methods["setFontRenderAttributes"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    n->methods["reset"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        bool capture = dlist(app, li).staticCapture;
        dlist(app, li) = DList{};
        dlist(app, li).staticCapture = capture;
        return Value::nul();
    };
    n->methods["setupAspectRatioOrthoView"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        app.detail->aspectView = true;
        return Value::nul();
    };
    n->methods["setupOrthoView"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        app.detail->aspectView = false;
        return Value::nul();
    };
    n->methods["setupWorldView"] = n->methods["setupOrthoView"];
    auto attr = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    n->methods["setAttrDepthTest"] = attr;
    n->methods["setAttrDepthWrite"] = attr;
    n->methods["setAttrBlend"] = attr;
    n->methods["setAttrAlphaTest"] = attr;
    n->methods["setAttrCull"] = attr;
    n->methods["setAttrScissor"] = attr;
    n->methods["drawStaticSurface"] = [&app, li](VM&, const Value&, const std::vector<Value>&) {
        float left, right, bottom, top;
        viewRect(app, left, right, bottom, top);
        auto& dst = dlist(app, li);
        for (size_t i = 0; i < app.detail->lists.size(); ++i) {
            if ((int)i == li) continue;
            auto& src = app.detail->lists[i];
            if (!src.staticCapture || src.tris.empty()) continue;
            if (li == 0) {
                for (const auto& t : src.tris)
                    app.draw.addTriangles(t.tex, {t.v[0], t.v[1], t.v[2]}, left, right, bottom, top);
            } else {
                for (auto t : src.tris) {
                    t.left = left;
                    t.right = right;
                    t.bottom = bottom;
                    t.top = top;
                    dst.tris.push_back(t);
                }
                dst.dirty = true;
            }
            src.consumed = true;
        }
        return Value::nul();
    };
    n->methods["flushStaticSurface"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
}

Value makeDrawList(App& app, bool staticCapture) {
    int idx = (int)app.detail->lists.size();
    DList list;
    list.staticCapture = staticCapture;
    app.detail->lists.push_back(std::move(list));
    auto n = makeNative("DrawList");
    n->tag = idx;
    bindDraw(app, n, idx);
    return Value::makeNative(n);
}

void recolorAnim(App& app, Anim& anim) {
    for (size_t i = 0; i < anim.frames.size() && i < anim.index.size(); ++i) {
        if (anim.index[i].empty()) continue;
        int w = i < anim.frameW.size() ? anim.frameW[i] : anim.srcW;
        int h = i < anim.frameH.size() ? anim.frameH[i] : anim.srcH;
        std::vector<uint8_t> rgba;
        applyIndexedPalette(rgba, anim.index[i], w, h, anim.pal);
        if (app.headless || !app.draw.ready()) continue;
        app.draw.replace(anim.frames[i], rgba.data(), w, h);
    }
}

bool colourOf(const App& app, const std::string& name, float& r, float& g, float& b) {
    auto it = app.detail->colours.find(name);
    if (it == app.detail->colours.end()) return false;
    r = it->second[0];
    g = it->second[1];
    b = it->second[2];
    return true;
}

void schemePalette(uint8_t pal[16][4], float fr, float fg, float fb, float orr, float og, float ob) {
    auto put = [&](int i, float r, float g, float b, float a) {
        auto ch = [](float v) {
            if (v < 0) v = 0;
            if (v > 1) v = 1;
            return (uint8_t)(v * 255.f + 0.5f);
        };
        pal[i][0] = ch(r);
        pal[i][1] = ch(g);
        pal[i][2] = ch(b);
        pal[i][3] = ch(a);
    };
    auto lerp = [&](int i, float t) { put(i, fr + (orr - fr) * t, fg + (og - fg) * t, fb + (ob - fb) * t, 1); };
    put(0, 0, 0, 0, 0);
    put(1, fr, fg, fb, 1);
    lerp(2, 0.12f);
    lerp(3, 0.28f);
    lerp(4, 0.5f);
    lerp(5, 0.75f);
    put(6, orr, og, ob, 1);
    lerp(7, 0.9f);
    put(8, fr, fg, fb, 1);
    put(9, fr, fg, fb, 1);
    lerp(10, 0.4f);
    for (int i = 11; i < 16; ++i) lerp(i, (i - 11) / 4.f);
}

Anim* animById(App& app, int id) {
    if (id < 0 || id >= (int)app.detail->anims.size()) return nullptr;
    return &app.detail->anims[(size_t)id];
}

Anim* animFromArg(App& app, const Value& v) {
    if (v.type == Value::Type::Native && v.native && v.native->typeName == "animation") return animById(app, v.native->tag);
    if (v.type != Value::Type::Str || v.str.empty()) return nullptr;
    std::string want = v.str;
    for (char& c : want)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    for (auto& an : app.detail->anims) {
        std::string got = an.path;
        for (char& c : got)
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (!got.empty() && (got == want || (got.size() >= want.size() && got.compare(got.size() - want.size(), want.size(), want) == 0)))
            return &an;
    }
    return nullptr;
}

void paintPaletteIndex(App& app, Anim& anim, int index, float r, float g, float b, float a) {
    if (index < 0 || index > 15) return;
    auto ch = [](float v) {
        if (v < 0) v = 0;
        if (v > 1) v = 1;
        return (uint8_t)(v * 255.f + 0.5f);
    };
    anim.pal[index][0] = ch(r);
    anim.pal[index][1] = ch(g);
    anim.pal[index][2] = ch(b);
    anim.pal[index][3] = ch(a);
    if (anim.indexed) recolorAnim(app, anim);
}

int uploadRgba(App& app, const std::vector<uint8_t>& rgba, int w, int h) {
    if (app.headless || !app.draw.ready()) {
        static int fake = 1;
        return fake++;
    }
    return app.draw.upload(rgba.data(), w, h);
}

Value makeTexture(App& app, int handle, int w, int h, const std::string& path = {}) {
    auto n = makeNative("texture");
    n->tag = handle;
    n->fields["width"] = Value::integer(w);
    n->fields["height"] = Value::integer(h);
    n->fields["path"] = Value::string(path);
    n->methods["getDimensions"] = [w, h](VM&, const Value&, const std::vector<Value>&) { return makeVec(w, h); };
    n->methods["getResizeFactor"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(1); };
    n->methods["getWidth"] = [w](VM&, const Value&, const std::vector<Value>&) { return Value::integer(w); };
    n->methods["getHeight"] = [h](VM&, const Value&, const std::vector<Value>&) { return Value::integer(h); };
    return Value::makeNative(n);
}

std::string resolveAssetPath(App& app, const std::string& path) {
    if (path.empty() || app.vfs.exists(path)) return path;
    auto slash = path.find_last_of('/');
    std::string localized = slash == std::string::npos ? "en/" + path : path.substr(0, slash + 1) + "en/" + path.substr(slash + 1);
    auto ps3 = [](const std::string& p) -> std::string {
        if (p.rfind("Platformer/", 0) != 0) return {};
        return "PS3_Platformer/" + p.substr(std::string("Platformer/").size());
    };
    if (app.vfs.exists(localized)) return localized;
    if (std::string alt = ps3(path); !alt.empty() && app.vfs.exists(alt)) return alt;
    if (std::string alt = ps3(localized); !alt.empty() && app.vfs.exists(alt)) return alt;
    return path;
}

Value loadTexturePath(App& app, const std::string& path) {
    std::string resolved = resolveAssetPath(app, path);
    auto bytes = app.vfs.read(resolved);
    if (!bytes) {
        app.vm.logOnce("missing texture " + path);
        return makeTexture(app, 0, 0, 0);
    }
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!loadPng(bytes->data(), bytes->size(), rgba, w, h)) return makeTexture(app, 0, 0, 0);
    int handle = uploadRgba(app, rgba, w, h);
    return makeTexture(app, handle, w, h, resolved);
}

void loadTtfFont(App& app, const std::string& path) {
    auto bytes = app.vfs.read(path);
    if (!bytes) return;
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library)) return;
    FT_Face face = nullptr;
    if (FT_New_Memory_Face(library, bytes->data(), (FT_Long)bytes->size(), 0, &face)) {
        FT_Done_FreeType(library);
        return;
    }
    const int px = 64;
    const int atlas = 1024;
    FT_Set_Pixel_Sizes(face, 0, px);
    std::vector<uint8_t> rgba((size_t)atlas * atlas * 4, 0);
    int penX = 2, penY = 2, rowH = 0;
    app.detail->font.glyphs.clear();
    app.detail->font.pixels = (float)px;
    app.detail->font.imgW = atlas;
    app.detail->font.imgH = atlas;
    for (int code = 32; code < 127; ++code) {
        if (FT_Load_Char(face, code, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot slot = face->glyph;
        int w = (int)slot->bitmap.width;
        int h = (int)slot->bitmap.rows;
        if (penX + w + 2 > atlas) {
            penX = 2;
            penY += rowH + 2;
            rowH = 0;
        }
        if (penY + h + 2 > atlas) break;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint8_t a = slot->bitmap.buffer[y * slot->bitmap.pitch + x];
                size_t di = (size_t)((penY + y) * atlas + (penX + x)) * 4;
                rgba[di] = rgba[di + 1] = rgba[di + 2] = 255;
                rgba[di + 3] = a;
            }
        }
        Glyph g;
        g.u0 = penX / (float)atlas;
        g.v0 = penY / (float)atlas;
        g.u1 = (penX + w) / (float)atlas;
        g.v1 = (penY + h) / (float)atlas;
        g.w = w / (float)px;
        g.h = h / (float)px;
        g.adv = (slot->advance.x / 64.f) / px;
        g.bx = slot->bitmap_left / (float)px;
        g.yo = (slot->bitmap_top - h) / (float)px;
        app.detail->font.glyphs[code] = g;
        penX += w + 2;
        rowH = std::max(rowH, h);
    }
    app.detail->font.tex = uploadRgba(app, rgba, atlas, atlas);
    FT_Done_Face(face);
    FT_Done_FreeType(library);
}

void loadFont(App& app, const std::string& jsonPath) {
    auto text = app.vfs.readText(jsonPath);
    if (!text) return;
    size_t i = 0;
    Value root = parseJson(app.vm, *text, i);
    if (root.type != Value::Type::Table || !root.table) return;
    if (auto px = root.table->get(Value::string("pixelsize")); !px.isNull()) app.detail->font.pixels = (float)px.asNumber();
    Value pages = root.table->get(Value::string("pages"));
    if (pages.type != Value::Type::Table || pages.table->entries.empty()) return;
    Value page = pages.table->entries[0].val;
    if (page.type != Value::Type::Table) return;
    std::string image = page.table->get(Value::string("image")).str;
    std::string dir = jsonPath;
    auto slash = dir.find_last_of('/');
    if (slash != std::string::npos) image = dir.substr(0, slash + 1) + image;
    Value tex = loadTexturePath(app, image);
    app.detail->font.tex = tex.native ? tex.native->tag : 0;
    app.detail->font.imgW = tex.native ? (int)tex.native->fields["width"].asInt() : 1;
    app.detail->font.imgH = tex.native ? (int)tex.native->fields["height"].asInt() : 1;
    if (app.detail->font.imgW <= 0) app.detail->font.imgW = 1;
    if (app.detail->font.imgH <= 0) app.detail->font.imgH = 1;
    if (!app.detail->font.tex) {
        // courierFont_00.png is not in the archive. Keep the FreeType atlas;
        // the JSON uvs are pixel coordinates into that missing page.
        loadTtfFont(app, "courierFont.ttf");
        return;
    }
    Value chars = page.table->get(Value::string("characters"));
    if (chars.type != Value::Type::Table) return;
    app.detail->font.glyphs.clear();
    for (auto& e : chars.table->entries) {
        if (e.val.type != Value::Type::Table) continue;
        auto& t = *e.val.table;
        Glyph g;
        int code = (int)t.get(Value::string("charCode")).asInt();
        g.w = (float)t.get(Value::string("width")).asNumber();
        g.h = (float)t.get(Value::string("height")).asNumber();
        g.adv = (float)t.get(Value::string("advance")).asNumber();
        g.bx = (float)t.get(Value::string("bearingX")).asNumber();
        g.yo = (float)t.get(Value::string("yOfs")).asNumber();
        float u0 = (float)t.get(Value::string("u0")).asNumber();
        float v0 = (float)t.get(Value::string("v0")).asNumber();
        float u1 = (float)t.get(Value::string("u1")).asNumber();
        float v1 = (float)t.get(Value::string("v1")).asNumber();
        g.u0 = u0 / app.detail->font.imgW;
        g.u1 = u1 / app.detail->font.imgW;
        g.v0 = v0 / app.detail->font.imgH;
        g.v1 = v1 / app.detail->font.imgH;
        app.detail->font.glyphs[code] = g;
    }
}

void loadColours(App& app) {
    auto text = app.vfs.readText("Platformer/colours.dat");
    if (!text) return;
    std::istringstream in(*text);
    std::string name;
    float r, g, b;
    while (in >> name >> r >> g >> b) app.detail->colours[name] = {r, g, b};
}

Value makeStubCall(const std::string& label) {
    auto n = makeNative(label);
    n->call = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); };
    n->getter = [label](VM& vm, const Value&, const std::string& name) {
        vm.logOnce("unimplemented " + label + "." + name);
        return makeStubCall(label);
    };
    return Value::makeNative(n);
}

bool bodiesCollide(const Body* a, const Body* b) {
    auto bits = [](int v) { return v < 0 ? 0xFFFF : v; };
    return (bits(a->mask) & bits(b->category)) != 0 && (bits(b->mask) & bits(a->category)) != 0;
}

int groundStyleOf(const EntityRec& e) {
    if (e.behavior.type != Value::Type::Table || !e.behavior.table) return -1;
    Value cd = e.behavior.table->get(Value::string("configureData"));
    if (cd.type != Value::Type::Table || !cd.table) return -1;
    Value st = cd.table->get(Value::string("style"));
    if (st.isNull()) return -1;
    return (int)st.asNumber();
}

// Positive outside a CCW polygon, negative inside. pad lets a point that sits on a
// shared edge still count as covered.
bool pointNearConvex(const std::vector<std::pair<double, double>>& v, double x, double y, double pad) {
    if (v.size() < 3) return false;
    double maxOut = -1e9;
    for (size_t i = 0; i < v.size(); ++i) {
        double x1 = v[i].first, y1 = v[i].second;
        auto n = v[(i + 1) % v.size()];
        double ex = n.first - x1, ey = n.second - y1;
        double len = std::hypot(ex, ey);
        if (len < 1e-8) continue;
        double ox = ey / len, oy = -ex / len;
        double sd = (x - x1) * ox + (y - y1) * oy;
        if (sd > maxOut) maxOut = sd;
    }
    return maxOut <= pad;
}

void stepPhysics(App& app, double dtMs) {
    if (dtMs > 50) dtMs = 50;
    app.detail->collisions.clear();
    app.detail->contacts.clear();
    struct Circ {
        double x, y, r, ox, oy;
        Body* body;
        bool sensor;
        int shape = 0;
    };
    struct BoxC {
        Body* body;
        double wx, wy, hw, hh, ang;
        bool sensor;
        int shape = 0;
    };
    std::vector<Circ> circs;
    std::vector<BoxC> boxes;
    for (auto& [id, ent] : app.detail->entities) {
        if (!ent->alive) continue;
        for (auto& b : ent->bodies) {
            double sp = std::hypot(b.vx, b.vy);
            if (sp > b.maxSpeed && sp > 0) {
                b.vx = b.vx / sp * b.maxSpeed;
                b.vy = b.vy / sp * b.maxSpeed;
            }
            // Script speeds are units per millisecond (maxSpeedX is SW/51).
            b.x += b.vx * dtMs;
            b.y += b.vy * dtMs;
            if (b.shapes.empty()) circs.push_back({b.x, b.y, 0.25, 0, 0, &b, b.sensor, 0});
            double bc = std::cos(b.ang), bs = std::sin(b.ang);
            for (auto& s : b.shapes) {
                if (s.poly.size() >= 6) continue;
                if (s.box) {
                    boxes.push_back({&b, b.x + s.x * bc - s.y * bs, b.y + s.x * bs + s.y * bc, std::max(0.05, s.w * 0.5),
                                      std::max(0.05, s.h * 0.5), b.ang + s.rot, b.sensor, s.id});
                    continue;
                }
                double r = s.r;
                if (r <= 0) r = 0.2;
                circs.push_back({b.x + s.x, b.y + s.y, r, s.x, s.y, &b, b.sensor, s.id});
            }
        }
    }
    for (size_t i = 0; i < circs.size(); ++i) {
        for (size_t j = i + 1; j < circs.size(); ++j) {
            if (circs[i].body == circs[j].body) continue;
            if (circs[i].body->entity == circs[j].body->entity) continue;
            if (!bodiesCollide(circs[i].body, circs[j].body)) continue;
            double dx = circs[j].x - circs[i].x;
            double dy = circs[j].y - circs[i].y;
            double dist = std::hypot(dx, dy);
            double need = circs[i].r + circs[j].r;
            if (dist >= need) continue;
            app.detail->collisions.push_back({circs[i].body->entity, circs[j].body->entity});
            // Hang reads this contact. The normal points out of the surface toward the dynamic body.
            if (circs[i].body->mass > 0 || circs[j].body->mass > 0) {
                auto& dyn = (circs[i].body->mass > 0) ? circs[i] : circs[j];
                auto& surf = (circs[i].body->mass > 0) ? circs[j] : circs[i];
                double sx = dyn.x - surf.x, sy = dyn.y - surf.y;
                double sl = std::hypot(sx, sy);
                double cnx = sl > 1e-6 ? sx / sl : 0;
                double cny = sl > 1e-6 ? sy / sl : 1;
                app.detail->contacts.push_back({dyn.body->entity, surf.body->entity, cnx, cny, dyn.shape, surf.shape,
                                                 surf.x + cnx * surf.r, surf.y + cny * surf.r});
            }
            if (circs[i].sensor || circs[j].sensor) continue;
            double nx = dist > 1e-6 ? dx / dist : 1;
            double ny = dist > 1e-6 ? dy / dist : 0;
            double pen = need - dist;
            double im1 = circs[i].body->mass <= 0 ? 0 : 1.0 / circs[i].body->mass;
            double im2 = circs[j].body->mass <= 0 ? 0 : 1.0 / circs[j].body->mass;
            double sum = im1 + im2;
            if (sum == 0) continue;
            circs[i].body->x -= nx * pen * (im1 / sum);
            circs[i].body->y -= ny * pen * (im1 / sum);
            circs[j].body->x += nx * pen * (im2 / sum);
            circs[j].body->y += ny * pen * (im2 / sum);
            double rel = (circs[j].body->vx - circs[i].body->vx) * nx + (circs[j].body->vy - circs[i].body->vy) * ny;
            if (rel < 0) {
                circs[i].body->vx += nx * rel * (im1 / sum);
                circs[i].body->vy += ny * rel * (im1 / sum);
                circs[j].body->vx -= nx * rel * (im2 / sum);
                circs[j].body->vy -= ny * rel * (im2 / sum);
            }
        }
    }
    struct Poly {
        Body* body;
        bool sensor;
        int shape = 0;
        int style = -1;
        std::vector<std::pair<double, double>> v;
    };
    std::vector<Poly> polys;
    for (auto& [id, ent] : app.detail->entities) {
        if (!ent->alive) continue;
        for (auto& b : ent->bodies) {
            double bc = std::cos(b.ang), bs = std::sin(b.ang);
            for (auto& s : b.shapes) {
                if (s.poly.size() < 6) continue;
                Poly p;
                p.body = &b;
                p.sensor = b.sensor;
                p.shape = s.id;
                auto entIt = app.detail->entities.find(b.entity);
                if (entIt != app.detail->entities.end()) p.style = groundStyleOf(*entIt->second);
                for (size_t i = 0; i + 1 < s.poly.size(); i += 2) {
                    double lx = s.poly[i], ly = s.poly[i + 1];
                    p.v.push_back({b.x + lx * bc - ly * bs, b.y + lx * bs + ly * bc});
                }
                if (p.v.size() >= 3) polys.push_back(std::move(p));
            }
        }
    }
    for (auto& c : circs) {
        for (auto& p : polys) {
            if (c.body == p.body || c.body->entity == p.body->entity || p.v.size() < 3) continue;
            if (!bodiesCollide(c.body, p.body)) continue;
            double cx = c.body->x + c.ox;
            double cy = c.body->y + c.oy;
            bool inside = true;
            double nearestEdge = -1e9, enx = 0, eny = 1;
            double closest = 1e9, qx = cx, qy = cy;
            for (size_t i = 0; i < p.v.size(); ++i) {
                double x1 = p.v[i].first, y1 = p.v[i].second;
                auto n = p.v[(i + 1) % p.v.size()];
                double ex = n.first - x1, ey = n.second - y1;
                double len2 = ex * ex + ey * ey;
                if (len2 < 1e-12) continue;
                double len = std::sqrt(len2);
                if (ex * (cy - y1) - ey * (cx - x1) < 0) inside = false;
                double ox = ey / len, oy = -ex / len;
                double signedDist = (cx - x1) * ox + (cy - y1) * oy;
                if (signedDist > nearestEdge) {
                    nearestEdge = signedDist;
                    enx = ox;
                    eny = oy;
                }
                double t = ((cx - x1) * ex + (cy - y1) * ey) / len2;
                if (t < 0) t = 0;
                else if (t > 1) t = 1;
                double px = x1 + ex * t, py = y1 + ey * t;
                double d = std::hypot(cx - px, cy - py);
                if (d < closest) {
                    closest = d;
                    qx = px;
                    qy = py;
                }
            }
            double nx, ny, pen;
            if (inside) {
                nx = enx;
                ny = eny;
                pen = c.r - nearestEdge;
            } else {
                // The tutorial ceiling clears the ball by about 0.03. A wider skin kills it on the red box.
                if (closest >= c.r + 0.01) continue;
                if (closest < 1e-8) {
                    nx = enx;
                    ny = eny;
                } else {
                    nx = (cx - qx) / closest;
                    ny = (cy - qy) / closest;
                }
                pen = c.r - closest;
            }
            if (pen < -0.01) continue;
            // A fire face that is buried in safe ground still shares an edge with the
            // ramp. Touching that edge is not a hit the player can see.
            if (p.style == 2 || p.style == 3) {
                bool buried = false;
                for (auto& q : polys) {
                    if (&q == &p || q.style < 0 || q.style == 2 || q.style == 3) continue;
                    if (pointNearConvex(q.v, qx, qy, 0.08)) {
                        buried = true;
                        break;
                    }
                }
                if (buried) continue;
            }
            app.detail->collisions.push_back({c.body->entity, p.body->entity});
            if (c.body->mass > 0)
                app.detail->contacts.push_back({c.body->entity, p.body->entity, nx, ny, c.shape, p.shape, qx, qy});
            if (pen <= 0 || c.sensor || p.sensor) continue;
            double im1 = c.body->mass <= 0 ? 0 : 1.0 / c.body->mass;
            double im2 = p.body->mass <= 0 ? 0 : 1.0 / p.body->mass;
            double sum = im1 + im2;
            if (sum == 0) continue;
            c.body->x += nx * pen * (im1 / sum);
            c.body->y += ny * pen * (im1 / sum);
            p.body->x -= nx * pen * (im2 / sum);
            p.body->y -= ny * pen * (im2 / sum);
            double rel = (c.body->vx - p.body->vx) * nx + (c.body->vy - p.body->vy) * ny;
            if (rel < 0) {
                c.body->vx -= nx * rel * (im1 / sum);
                c.body->vy -= ny * rel * (im1 / sum);
                p.body->vx += nx * rel * (im2 / sum);
                p.body->vy += ny * rel * (im2 / sum);
            }
        }
    }
    for (auto& c : circs) {
        for (auto& box : boxes) {
            if (c.body == box.body || c.body->entity == box.body->entity) continue;
            if (!bodiesCollide(c.body, box.body)) continue;
            double cx = c.body->x + c.ox;
            double cy = c.body->y + c.oy;
            double dx = cx - box.wx, dy = cy - box.wy;
            double ca = std::cos(box.ang), sa = std::sin(box.ang);
            double lx = dx * ca + dy * sa;
            double ly = -dx * sa + dy * ca;
            double clx = std::clamp(lx, -box.hw, box.hw);
            double cly = std::clamp(ly, -box.hh, box.hh);
            double lnx = 0, lny = 1;
            double pen = -1;
            if (std::fabs(lx - clx) < 1e-9 && std::fabs(ly - cly) < 1e-9) {
                double left = lx + box.hw, right = box.hw - lx, down = ly + box.hh, up = box.hh - ly;
                double m = left;
                lnx = -1;
                lny = 0;
                if (right < m) {
                    m = right;
                    lnx = 1;
                    lny = 0;
                }
                if (down < m) {
                    m = down;
                    lnx = 0;
                    lny = -1;
                }
                if (up < m) {
                    m = up;
                    lnx = 0;
                    lny = 1;
                }
                pen = m + c.r;
            } else {
                double ex = lx - clx, ey = ly - cly;
                double dist = std::hypot(ex, ey);
                if (dist >= c.r + 0.01) continue;
                if (dist < 1e-8) {
                    lnx = 0;
                    lny = 1;
                } else {
                    lnx = ex / dist;
                    lny = ey / dist;
                }
                pen = c.r - dist;
            }
            if (pen < -0.01) continue;
            double nx = ca * lnx - sa * lny;
            double ny = sa * lnx + ca * lny;
            double wpx = box.wx + ca * clx - sa * cly;
            double wpy = box.wy + sa * clx + ca * cly;
            app.detail->collisions.push_back({c.body->entity, box.body->entity});
            if (c.body->mass > 0)
                app.detail->contacts.push_back({c.body->entity, box.body->entity, nx, ny, c.shape, box.shape, wpx, wpy});
            if (pen <= 0 || c.sensor || box.sensor) continue;
            double im1 = c.body->mass <= 0 ? 0 : 1.0 / c.body->mass;
            double im2 = box.body->mass <= 0 ? 0 : 1.0 / box.body->mass;
            double sum = im1 + im2;
            if (sum == 0) continue;
            c.body->x += nx * pen * (im1 / sum);
            c.body->y += ny * pen * (im1 / sum);
            box.body->x -= nx * pen * (im2 / sum);
            box.body->y -= ny * pen * (im2 / sum);
            double rel = (c.body->vx - box.body->vx) * nx + (c.body->vy - box.body->vy) * ny;
            if (rel < 0) {
                c.body->vx -= nx * rel * (im1 / sum);
                c.body->vy -= ny * rel * (im1 / sum);
                box.body->vx += nx * rel * (im2 / sum);
                box.body->vy += ny * rel * (im2 / sum);
            }
        }
    }
}

Value entityValue(App& app, int id) {
    auto it = app.detail->entityValues.find(id);
    if (it == app.detail->entityValues.end()) return Value::nul();
    return it->second;
}

Value makeBodyNative(App& app, const std::shared_ptr<EntityRec>& ent, int bodyId);
Value makeIterator(App& app, std::vector<int> ids);

bool pointInPoly(const std::vector<std::pair<float, float>>& w, double x, double y) {
    if (w.size() < 3) return false;
    bool in = false;
    for (size_t i = 0, j = w.size() - 1; i < w.size(); j = i++) {
        double yi = w[i].second, yj = w[j].second;
        double xi = w[i].first, xj = w[j].first;
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / ((yj - yi) == 0 ? 1e-9 : (yj - yi)) + xi)) in = !in;
    }
    return in;
}

// Scale and rotate rebuild the mesh. The outline and the tutorial both use
// configureData.pos plus the corner offsets. Drawing the physics poly instead
// leaves the stamp to the left of that box when the rebuilt body and the
// corners disagree.
bool groundWorldCorners(const EntityRec& e, std::vector<std::pair<float, float>>& world) {
    world.clear();
    if (e.type.find("Ground") == std::string::npos && e.type.find("Wall") == std::string::npos) return false;
    if (e.behavior.type != Value::Type::Table || !e.behavior.table) return false;
    Value cdv = e.behavior.table->get(Value::string("configureData"));
    if (cdv.type != Value::Type::Table || !cdv.table) return false;
    Value pxv = cdv.table->get(Value::string("posX"));
    Value pyv = cdv.table->get(Value::string("posY"));
    if ((pxv.type != Value::Type::Int && pxv.type != Value::Type::Float) ||
        (pyv.type != Value::Type::Int && pyv.type != Value::Type::Float))
        return false;
    const char* xs[] = {"ax", "bx", "cx", "dx"};
    const char* ys[] = {"ay", "by", "cy", "dy"};
    std::vector<std::pair<double, double>> corners;
    for (int i = 0; i < 4; ++i) {
        Value x = e.behavior.table->get(Value::string(xs[i]));
        Value y = e.behavior.table->get(Value::string(ys[i]));
        if ((x.type != Value::Type::Int && x.type != Value::Type::Float) ||
            (y.type != Value::Type::Int && y.type != Value::Type::Float))
            break;
        corners.push_back({x.asNumber(), y.asNumber()});
    }
    if (corners.size() < 3) return false;
    double cx = 0, cy = 0;
    for (auto& c : corners) {
        cx += c.first;
        cy += c.second;
    }
    cx /= (double)corners.size();
    cy /= (double)corners.size();
    double maxR = 0;
    for (auto& c : corners) maxR = std::max(maxR, std::hypot(c.first - cx, c.second - cy));
    bool alreadyWorld = std::hypot(cx, cy) > maxR + 0.5;
    double px = pxv.asNumber(), py = pyv.asNumber();
    for (auto& c : corners) {
        if (alreadyWorld) world.push_back({(float)c.first, (float)c.second});
        else world.push_back({(float)(px + c.first), (float)(py + c.second)});
    }
    return true;
}

// Place a polygon in world space. A mesh whose centroid is far from both the
// origin and the body is already in world space; recentering it onto a stale
// body (the usual result of a scale or rotate that rebuilds the body) slides
// the graphic off the outline.
void appendPolyWorld(const Body& b, const std::vector<float>& poly, std::vector<std::pair<float, float>>& w) {
    if (poly.size() < 6) return;
    double cx = 0, cy = 0;
    int n = 0;
    for (size_t i = 0; i + 1 < poly.size(); i += 2) {
        cx += poly[i];
        cy += poly[i + 1];
        ++n;
    }
    if (!n) return;
    cx /= n;
    cy /= n;
    double maxR = 0;
    for (size_t i = 0; i + 1 < poly.size(); i += 2)
        maxR = std::max(maxR, std::hypot(poly[i] - cx, poly[i + 1] - cy));
    bool local = std::hypot(cx, cy) <= maxR + 0.5;
    bool peel = !local && std::hypot(b.x - cx, b.y - cy) <= maxR + 0.5;
    float bc = std::cos((float)b.ang), bs = std::sin((float)b.ang);
    for (size_t i = 0; i + 1 < poly.size(); i += 2) {
        float lx = poly[i], ly = poly[i + 1];
        if (!local && !peel) {
            w.push_back({lx, ly});
            continue;
        }
        if (peel) {
            lx -= (float)cx;
            ly -= (float)cy;
        }
        w.push_back({(float)b.x + lx * bc - ly * bs, (float)b.y + lx * bs + ly * bc});
    }
}

Value makePhysics(App& app, const std::shared_ptr<EntityRec>& ent) {
    auto n = makeNative("PhysicsData");
    n->payload = ent;
    n->methods["createBody"] = [&app, ent](VM&, const Value&, const std::vector<Value>& a) {
        // Ground configure builds one body and does not remove the previous one.
        // Stretch calls it every frame, so appending leaves a trail of copies and
        // the older bodies make the next move jump farther than the stick.
        if (ent->type.find("Ground") != std::string::npos || ent->type.find("Wall") != std::string::npos) ent->bodies.clear();
        Body b;
        b.id = app.detail->nextBody++;
        b.entity = ent->id;
        if (!a.empty() && a[0].type == Value::Type::Table && a[0].table) {
            Value x = a[0].table->get(Value::string("x"));
            Value y = a[0].table->get(Value::string("y"));
            Value ang = a[0].table->get(Value::string("angle"));
            if (!x.isNull()) b.x = x.asNumber();
            if (!y.isNull()) b.y = y.asNumber();
            if (!ang.isNull()) b.ang = ang.asNumber();
        }
        // configure() rebuilds the body from StandardBodyDef, which can lag the
        // position the move already wrote into configureData. The outline and the
        // tutorial both follow configureData, so the rebuilt body has to as well.
        if ((ent->type.find("Ground") != std::string::npos || ent->type.find("Wall") != std::string::npos) &&
            ent->behavior.type == Value::Type::Table && ent->behavior.table) {
            Value cd = ent->behavior.table->get(Value::string("configureData"));
            if (cd.type == Value::Type::Table && cd.table) {
                Value px = cd.table->get(Value::string("posX"));
                Value py = cd.table->get(Value::string("posY"));
                if (px.type == Value::Type::Int || px.type == Value::Type::Float) b.x = px.asNumber();
                if (py.type == Value::Type::Int || py.type == Value::Type::Float) b.y = py.asNumber();
            }
        }
        ent->bodies.push_back(b);
        return Value::integer(b.id);
    };
    n->methods["getBody"] = [&app, ent](VM&, const Value&, const std::vector<Value>& a) {
        int id = argI(a, 0);
        return makeBodyNative(app, ent, id);
    };
    n->methods["getNumBodies"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        return Value::integer((int)ent->bodies.size());
    };
    n->methods["setIsCollidable"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        bool on = a.empty() || a[0].truthy();
        for (auto& b : ent->bodies) b.sensor = !on;
        return Value::nul();
    };
    auto shapeBounds = [](const Body& b, const ShapeItem& s, double& minx, double& miny, double& maxx, double& maxy) {
        auto grow = [&](double x, double y) {
            minx = std::min(minx, x);
            miny = std::min(miny, y);
            maxx = std::max(maxx, x);
            maxy = std::max(maxy, y);
        };
        if (s.poly.size() >= 6) {
            std::vector<std::pair<float, float>> w;
            appendPolyWorld(b, s.poly, w);
            for (auto& p : w) grow(p.first, p.second);
            return;
        }
        if (s.box) {
            double hw = std::fabs(s.w) * 0.5, hh = std::fabs(s.h) * 0.5;
            double c = std::cos(b.ang + s.rot), sn = std::sin(b.ang + s.rot);
            for (double sx : {-hw, hw})
                for (double sy : {-hh, hh}) grow(b.x + s.x + sx * c - sy * sn, b.y + s.y + sx * sn + sy * c);
            return;
        }
        double bc = std::cos(b.ang), bs = std::sin(b.ang);
        double r = s.r > 0.05 ? s.r : 0.2;
        double cx = b.x + s.x * bc - s.y * bs;
        double cy = b.y + s.x * bs + s.y * bc;
        grow(cx - r, cy - r);
        grow(cx + r, cy + r);
    };
    auto entityBounds = [shapeBounds](const EntityRec& e, double& minx, double& miny, double& maxx, double& maxy) {
        minx = miny = 1e9;
        maxx = maxy = -1e9;
        std::vector<std::pair<float, float>> corners;
        if (groundWorldCorners(e, corners)) {
            for (auto& p : corners) {
                minx = std::min(minx, (double)p.first);
                miny = std::min(miny, (double)p.second);
                maxx = std::max(maxx, (double)p.first);
                maxy = std::max(maxy, (double)p.second);
            }
            return;
        }
        bool any = false;
        for (auto& b : e.bodies) {
            if (b.shapes.empty()) {
                minx = std::min(minx, b.x);
                miny = std::min(miny, b.y);
                maxx = std::max(maxx, b.x);
                maxy = std::max(maxy, b.y);
                any = true;
                continue;
            }
            for (auto& s : b.shapes) {
                shapeBounds(b, s, minx, miny, maxx, maxy);
                any = true;
            }
        }
        if (!any) minx = miny = maxx = maxy = 0;
    };
    auto stampAnchor = [](const EntityRec& e, double& x, double& y) {
        bool note = e.type.find("Note") != std::string::npos || e.type.find("Melody") != std::string::npos;
        if (!note || e.placed || e.behavior.type != Value::Type::Table || !e.behavior.table) return false;
        if (!e.stamp && !e.behavior.table->get(Value::string("isStamp")).truthy()) return false;
        Value cd = e.behavior.table->get(Value::string("configureData"));
        if (cd.type != Value::Type::Table || !cd.table) return false;
        x = cd.table->get(Value::string("posX")).asNumber();
        y = cd.table->get(Value::string("posY")).asNumber();
        return true;
    };
    n->methods["getMinPos"] = [ent, entityBounds, stampAnchor](VM&, const Value&, const std::vector<Value>&) {
        double x, y;
        if (stampAnchor(*ent, x, y)) return makeVec(x, y);
        double minx, miny, maxx, maxy;
        entityBounds(*ent, minx, miny, maxx, maxy);
        return makeVec(minx, miny);
    };
    n->methods["getMaxPos"] = [ent, entityBounds, stampAnchor](VM&, const Value&, const std::vector<Value>&) {
        double x, y;
        if (stampAnchor(*ent, x, y)) return makeVec(x, y);
        double minx, miny, maxx, maxy;
        entityBounds(*ent, minx, miny, maxx, maxy);
        return makeVec(maxx, maxy);
    };
    n->methods["getAABB"] = [ent, entityBounds, stampAnchor](VM&, const Value&, const std::vector<Value>&) {
        double minx, miny, maxx, maxy;
        double x, y;
        if (stampAnchor(*ent, x, y)) {
            minx = maxx = x;
            miny = maxy = y;
        } else {
            entityBounds(*ent, minx, miny, maxx, maxy);
        }
        auto box = makeTable();
        box->set(Value::string("minx"), Value::floating(minx));
        box->set(Value::string("miny"), Value::floating(miny));
        box->set(Value::string("maxx"), Value::floating(maxx));
        box->set(Value::string("maxy"), Value::floating(maxy));
        return Value::makeTable(box);
    };
    n->methods["isPointWithin"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        double px = 0, py = 0;
        if (a.empty() || !readVec(a[0], px, py)) return Value::boolean(false);
        std::vector<std::pair<float, float>> corners;
        if (groundWorldCorners(*ent, corners)) return Value::boolean(pointInPoly(corners, px, py));
        for (auto& b : ent->bodies) {
            double bc = std::cos(b.ang), bs = std::sin(b.ang);
            for (auto& s : b.shapes) {
                if (s.poly.size() >= 6) {
                    std::vector<std::pair<float, float>> w;
                    appendPolyWorld(b, s.poly, w);
                    if (pointInPoly(w, px, py)) return Value::boolean(true);
                    continue;
                }
                if (s.box) {
                    double c = std::cos(b.ang + s.rot), sn = std::sin(b.ang + s.rot);
                    double dx = px - (b.x + s.x), dy = py - (b.y + s.y);
                    double lx = dx * c + dy * sn, ly = -dx * sn + dy * c;
                    if (std::fabs(lx) <= std::fabs(s.w) * 0.5 && std::fabs(ly) <= std::fabs(s.h) * 0.5) return Value::boolean(true);
                    continue;
                }
                double r = s.r > 0.05 ? s.r : 0.2;
                double cx = b.x + s.x * bc - s.y * bs;
                double cy = b.y + s.x * bs + s.y * bc;
                if (std::hypot(px - cx, py - cy) <= r) return Value::boolean(true);
            }
            if (b.shapes.empty() && std::hypot(px - b.x, py - b.y) <= 0.6) return Value::boolean(true);
        }
        return Value::boolean(false);
    };
    n->methods["getPos"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        if (ent->bodies.empty()) return makeVec(0, 0);
        return makeVec(ent->bodies[0].x, ent->bodies[0].y);
    };
    n->methods["setPos"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "vector" && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            ent->bodies[0].x = v->x;
            ent->bodies[0].y = v->y;
        } else {
            ent->bodies[0].x = argN(a, 0);
            ent->bodies[0].y = argN(a, 1);
        }
        return Value::nul();
    };
    n->methods["getVel"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        if (ent->bodies.empty()) return makeVec(0, 0);
        return makeVec(ent->bodies[0].vx, ent->bodies[0].vy);
    };
    n->methods["setSpeed"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        ent->bodies[0].vx = argN(a, 0);
        return Value::nul();
    };
    n->methods["setVel"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            ent->bodies[0].vx = v->x;
            ent->bodies[0].vy = v->y;
        }
        return Value::nul();
    };
    n->methods["setMaxSpeed"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        ent->bodies[0].maxSpeed = argN(a, 0, 1e6);
        return Value::nul();
    };
    n->methods["getRadius"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        if (ent->bodies.empty() || ent->bodies[0].shapes.empty()) return Value::floating(0.25);
        return Value::floating(ent->bodies[0].shapes[0].r > 0 ? ent->bodies[0].shapes[0].r : 0.25);
    };
    n->methods["setIsSensor"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        ent->bodies[0].sensor = argB(a, 0);
        return Value::nul();
    };
    n->methods["isSensor"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(!ent->bodies.empty() && ent->bodies[0].sensor);
    };
    n->methods["isColliding"] = [&app, ent](VM&, const Value&, const std::vector<Value>&) {
        for (auto& c : app.detail->collisions)
            if (c.first == ent->id || c.second == ent->id) return Value::boolean(true);
        return Value::boolean(false);
    };
    n->methods["getCollidingEntities"] = [&app, ent](VM&, const Value&, const std::vector<Value>&) {
        std::vector<int> ids;
        auto add = [&](int other) {
            if (other && std::find(ids.begin(), ids.end(), other) == ids.end()) ids.push_back(other);
        };
        for (auto& c : app.detail->contacts) {
            if (c.self == ent->id) add(c.other);
            else if (c.other == ent->id) add(c.self);
        }
        for (auto& c : app.detail->collisions) {
            if (c.first == ent->id) add(c.second);
            else if (c.second == ent->id) add(c.first);
        }
        return makeIterator(app, ids);
    };
    n->methods["getCollisionInfo"] = [&app, ent](VM&, const Value&, const std::vector<Value>& a) {
        int other = -1;
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native) other = a[0].native->tag;
        auto info = std::make_shared<App::Detail::Contact>();
        info->self = ent->id;
        info->other = other;
        info->ny = 1;
        bool hit = false;
        for (auto& c : app.detail->contacts) {
            if (c.self == ent->id && c.other == other) {
                *info = c;
                hit = true;
                break;
            }
            if (c.other == ent->id && c.self == other) {
                info->nx = -c.nx;
                info->ny = -c.ny;
                info->selfShape = c.otherShape;
                info->otherShape = c.selfShape;
                info->px = c.px;
                info->py = c.py;
                hit = true;
                break;
            }
        }
        auto o = makeNative("CollisionInfo");
        o->methods["getCollidingShapeIDList"] = [info](VM&, const Value&, const std::vector<Value>&) {
            auto it = std::make_shared<std::pair<std::vector<int>, size_t>>(std::vector<int>{}, 0);
            if (info->otherShape) it->first.push_back(info->otherShape);
            auto n = makeNative("iterator");
            n->payload = it;
            n->methods["isValid"] = [](VM&, const Value& self, const std::vector<Value>&) {
                auto iter = std::static_pointer_cast<std::pair<std::vector<int>, size_t>>(self.native->payload);
                return Value::boolean(iter->second < iter->first.size());
            };
            n->methods["goToNext"] = [](VM&, const Value& self, const std::vector<Value>&) {
                auto iter = std::static_pointer_cast<std::pair<std::vector<int>, size_t>>(self.native->payload);
                if (iter->second < iter->first.size()) ++iter->second;
                return Value::nul();
            };
            n->methods["get"] = [](VM&, const Value& self, const std::vector<Value>&) {
                auto iter = std::static_pointer_cast<std::pair<std::vector<int>, size_t>>(self.native->payload);
                if (iter->second >= iter->first.size()) return Value::nul();
                return Value::integer(iter->first[iter->second]);
            };
            return Value::makeNative(n);
        };
        o->methods["getShapeCollisionInfo"] = [info, hit](VM&, const Value&, const std::vector<Value>&) {
            auto s = makeNative("ShapeCollisionInfo");
            s->methods["getNumOfMyShapesColliding"] = [hit](VM&, const Value&, const std::vector<Value>&) {
                return Value::integer(hit ? 1 : 0);
            };
            s->methods["getMyContactShapeID"] = [info](VM&, const Value&, const std::vector<Value>&) { return Value::integer(info->selfShape); };
            s->methods["getContactNormal"] = [info](VM&, const Value&, const std::vector<Value>&) { return makeVec(info->nx, info->ny); };
            s->methods["getContactPos"] = [info](VM&, const Value&, const std::vector<Value>&) { return makeVec(info->px, info->py); };
            s->methods["getNumContacts"] = [hit](VM&, const Value&, const std::vector<Value>&) { return Value::integer(hit ? 1 : 0); };
            return Value::makeNative(s);
        };
        o->methods["isAllSensors"] = [hit](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(!hit); };
        o->methods["getFirstShapeCollisionInfo"] = o->methods["getShapeCollisionInfo"];
        o->methods["isBodyColliding"] = [&app, info, hit](VM&, const Value&, const std::vector<Value>& a) {
            if (!hit || a.empty() || a[0].type != Value::Type::Native || !a[0].native) return Value::boolean(false);
            int bodyId = a[0].native->tag;
            auto owns = [&](int entId, int shapeId) {
                auto entIt = app.detail->entities.find(entId);
                if (entIt == app.detail->entities.end()) return false;
                for (auto& b : entIt->second->bodies) {
                    if (b.id != bodyId) continue;
                    if (b.shapes.empty()) return true;
                    for (auto& s : b.shapes)
                        if (s.id == shapeId) return true;
                    return false;
                }
                return false;
            };
            return Value::boolean(owns(info->self, info->selfShape) || owns(info->other, info->otherShape));
        };
        return Value::makeNative(o);
    };
    n->methods["raycast"] = [&app, ent](VM&, const Value&, const std::vector<Value>& a) {
        double x = ent->bodies.empty() ? 0 : ent->bodies[0].x;
        double y = ent->bodies.empty() ? 0 : ent->bodies[0].y;
        double dx = argN(a, 0, 1), dy = argN(a, 1, 0);
        double best = 1e9;
        int hit = 0;
        for (auto& [id, other] : app.detail->entities) {
            if (id == ent->id || other->bodies.empty()) continue;
            double ox = other->bodies[0].x - x, oy = other->bodies[0].y - y;
            double t = ox * dx + oy * dy;
            if (t < 0 || t > best) continue;
            best = t;
            hit = id;
        }
        if (!hit) return Value::nul();
        auto info = makeTable();
        info->set(Value::string("entity"), entityValue(app, hit));
        info->set(Value::string("t"), Value::floating(best));
        return Value::makeTable(info);
    };
    n->methods["removeBody"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        int id = argI(a, 0, -1);
        if (id < 0) {
            ent->bodies.clear();
            return Value::nul();
        }
        ent->bodies.erase(std::remove_if(ent->bodies.begin(), ent->bodies.end(), [&](const Body& b) { return b.id == id; }),
                          ent->bodies.end());
        return Value::nul();
    };
    n->methods["putToSleep"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        if (!ent->bodies.empty()) {
            ent->bodies[0].vx = 0;
            ent->bodies[0].vy = 0;
        }
        return Value::nul();
    };
    n->methods["setAsCircle"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->bodies.empty()) ent->bodies.push_back(Body{});
        ShapeItem s;
        s.r = argN(a, 0, 0.25);
        ent->bodies[0].shapes = {s};
        return Value::nul();
    };
    return Value::makeNative(n);
}

Value makeBodyNative(App& app, const std::shared_ptr<EntityRec>& ent, int bodyId) {
    auto n = makeNative("body");
    n->tag = bodyId;
    n->payload = ent;
    auto find = [ent, bodyId]() -> Body* {
        for (auto& b : ent->bodies)
            if (b.id == bodyId) return &b;
        if (!ent->bodies.empty()) return &ent->bodies[0];
        return nullptr;
    };
    n->methods["appendShapes"] = [find, &app](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b || a.empty() || a[0].type != Value::Type::Native || !a[0].native || !a[0].native->payload) return Value::nul();
        auto def = std::static_pointer_cast<ShapeDef>(a[0].native->payload);
        b->shapes = def->items;
        for (auto& s : b->shapes)
            if (s.id == 0) s.id = app.detail->nextShape++;
        b->sensor = def->sensor;
        b->mass = def->mass;
        return Value::nul();
    };
    n->methods["setPos"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b) return Value::nul();
        double nx, ny;
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "vector" && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            nx = v->x;
            ny = v->y;
        } else {
            nx = argN(a, 0);
            ny = argN(a, 1);
        }
        b->x = nx;
        b->y = ny;
        return Value::nul();
    };
    n->methods["getPos"] = [find](VM&, const Value&, const std::vector<Value>&) {
        Body* b = find();
        if (!b) return makeVec(0, 0);
        return makeVec(b->x, b->y);
    };
    n->methods["setVel"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b) return Value::nul();
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            b->vx = v->x;
            b->vy = v->y;
        }
        return Value::nul();
    };
    n->methods["getVel"] = [find](VM&, const Value&, const std::vector<Value>&) {
        Body* b = find();
        return makeVec(b ? b->vx : 0, b ? b->vy : 0);
    };
    n->methods["setIsSensor"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        if (Body* b = find()) b->sensor = argB(a, 0);
        return Value::nul();
    };
    n->methods["setIsCollidable"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        if (Body* b = find()) b->sensor = a.empty() ? false : !a[0].truthy();
        return Value::nul();
    };
    n->methods["setCollisionCategory"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        if (Body* b = find()) b->category = argI(a, 0, -1);
        return Value::nul();
    };
    n->methods["setMaxSpeed"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        if (Body* b = find()) b->maxSpeed = argN(a, 0, 1e6);
        return Value::nul();
    };
    n->methods["setCategoriesToCollideWith"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        if (Body* b = find()) b->mask = argI(a, 0, -1);
        return Value::nul();
    };
    n->methods["getDir"] = [find](VM&, const Value&, const std::vector<Value>&) {
        Body* b = find();
        if (!b) return makeVec(1, 0);
        return makeVec(std::cos(b->ang), std::sin(b->ang));
    };
    n->methods["setDir"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b) return Value::nul();
        double ang = 0;
        if (!a.empty() && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "vector" && a[0].native->payload) {
            auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
            ang = std::hypot(v->x, v->y) > 1e-6 ? std::atan2(v->y, v->x) : v->x;
        } else if (a.size() >= 2) {
            ang = std::atan2(argN(a, 1), argN(a, 0));
        } else {
            ang = argN(a, 0);
        }
        double sp = std::hypot(b->vx, b->vy);
        b->ang = ang;
        b->vx = std::cos(ang) * sp;
        b->vy = std::sin(ang) * sp;
        return Value::nul();
    };
    n->methods["getRadius"] = [find](VM&, const Value&, const std::vector<Value>&) {
        Body* b = find();
        double r = 0.5;
        if (b) {
            for (auto& s : b->shapes) r = std::max(r, s.r > 0 ? s.r : std::max(std::fabs(s.w), std::fabs(s.h)) * 0.5);
        }
        return Value::floating(r);
    };
    n->methods["getEntity"] = [&app, ent](VM&, const Value&, const std::vector<Value>&) { return entityValue(app, ent->id); };
    n->methods["getObjectID"] = [find](VM&, const Value&, const std::vector<Value>&) {
        Body* b = find();
        return Value::integer(b ? b->id : 0);
    };
    n->methods["doesRotationResponse"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(false); };
    n->methods["getShapeObjectID"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b || b->shapes.empty()) return Value::integer(0);
        int i = std::max(0, argI(a, 0, 0));
        if (i >= (int)b->shapes.size()) i = 0;
        return Value::integer(b->shapes[i].id);
    };
    n->methods["setSpeed"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b) return Value::nul();
        double sp = argN(a, 0);
        b->vx = std::cos(b->ang) * sp;
        b->vy = std::sin(b->ang) * sp;
        return Value::nul();
    };
    n->methods["thrust"] = [find](VM&, const Value&, const std::vector<Value>& a) {
        Body* b = find();
        if (!b) return Value::nul();
        double acc = argN(a, 0);
        b->vx += std::cos(b->ang) * acc;
        b->vy += std::sin(b->ang) * acc;
        return Value::nul();
    };
    n->methods["putToSleep"] = [find](VM&, const Value&, const std::vector<Value>&) {
        if (Body* b = find()) {
            b->vx = 0;
            b->vy = 0;
        }
        return Value::nul();
    };
    return Value::makeNative(n);
}

Value makeEntityNative(App& app, const std::shared_ptr<EntityRec>& ent) {
    auto n = makeNative("entity");
    n->payload = ent;
    n->tag = ent->id;
    n->methods["getObjectID"] = [ent](VM&, const Value&, const std::vector<Value>&) { return Value::integer(ent->id); };
    n->methods["getType"] = [ent](VM&, const Value&, const std::vector<Value>&) { return Value::string(ent->type); };
    n->methods["getTypeName"] = n->methods["getType"];
    n->methods["getPhysicsData"] = [&app, ent](VM&, const Value&, const std::vector<Value>&) { return makePhysics(app, ent); };
    n->methods["isEditable"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        if (ent->behavior.type == Value::Type::Table && ent->behavior.table) {
            Value v = ent->behavior.table->get(Value::string("editable"));
            if (!v.isNull()) return Value::boolean(v.truthy());
        }
        return Value::boolean(true);
    };
    n->methods["setIsEditable"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        if (ent->behavior.type == Value::Type::Table && ent->behavior.table)
            ent->behavior.table->set(Value::string("editable"), Value::boolean(argB(a, 0, true)));
        return Value::nul();
    };
    n->methods["isEnabled"] = [ent](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(ent->enabled); };
    n->methods["setIsEnabled"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        ent->enabled = argB(a, 0, true);
        return Value::nul();
    };
    n->methods["isInvisible"] = [ent](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(ent->invisible); };
    n->methods["setIsInvisible"] = [ent](VM&, const Value&, const std::vector<Value>& a) {
        ent->invisible = argB(a, 0);
        return Value::nul();
    };
    n->methods["tagForDeletion"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        ent->alive = false;
        return Value::nul();
    };
    n->methods["isTaggedForDeletion"] = [ent](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(!ent->alive); };
    n->methods["isInView"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); };
    n->methods["loadAnimation"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        Value video = vm.getGlobal("Video");
        return vm.call(vm.memberGet(video, "loadAnimation"), a);
    };
    n->methods["playSoundWithMixer"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 1);
        if (path.empty()) path = argS(a, 0);
        double note = a.size() > 2 ? argN(a, 2, 60) : 60;
        bool muted = a.size() > 3 && a[3].truthy();
        float vol = (float)argN(a, 4, 1);
        if (muted) vol = 0;
        Value audio = vm.getGlobal("Audio");
        return vm.call(vm.memberGet(audio, "playSound"), {Value::string(path), Value::floating(note), Value::floating(0), Value::floating(0), Value::floating(vol)});
    };
    n->methods["isPlayer"] = [ent](VM&, const Value&, const std::vector<Value>&) {
        const std::string& t = ent->type;
        bool player = t == "Platformer_Player" || (t.size() > 7 && t.ends_with("_Player"));
        return Value::boolean(player);
    };
    n->methods["setIsWizard"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    n->setter = [ent](VM&, const Value&, const std::string& name, const Value& v) {
        if (ent->behavior.type == Value::Type::Table && ent->behavior.table) {
            ent->behavior.table->set(Value::string(name), v);
            return;
        }
    };
    n->getterFinal = true;
    n->getter = [&app, ent](VM& vm, const Value& self, const std::string& name) -> Value {
        if (name == "PhysicsData" || name == "physics") return makePhysics(app, ent);
        if (ent->behavior.type == Value::Type::Table && ent->behavior.table) {
            Value m = ent->behavior.table->get(Value::string(name));
            if (m.type == Value::Type::Func) {
                auto b = makeNative("function");
                Value behavior = ent->behavior;
                b->call = [m, behavior](VM& vm2, const Value&, const std::vector<Value>& args) { return vm2.call(m, args, behavior); };
                return Value::makeNative(b);
            }
            if (!m.isNull()) return m;
        }
        return Value::nul();
    };
    return Value::makeNative(n);
}

bool editorStamping(const App& app) {
    auto marked = [](const Value& p) {
        if (p.type != Value::Type::Table || !p.table) return false;
        return p.table->get(Value::string("isCreatingStamp")).truthy() || p.table->get(Value::string("isStamping")).truthy();
    };
    for (auto& p : app.detail->processes)
        if (marked(p.second)) return true;
    for (auto& p : app.detail->stack)
        if (marked(p)) return true;
    return false;
}

Value createEntity(App& app, const std::string& type) {
    ensureGlobalScript(app, type);
    auto ent = std::make_shared<EntityRec>();
    ent->id = app.detail->nextEnt++;
    ent->type = type;
    ent->stamp = editorStamping(app);
    Value native = makeEntityNative(app, ent);
    // Register after the constructor. deleteAllOfType runs during construction and
    // would otherwise tag this entity, so the goal never simulates.
    app.detail->entityValues[ent->id] = native;
    Value fn = app.vm.getGlobal(type);
    if (fn.type == Value::Type::Func) {
        ent->behavior = app.vm.call(fn, {native});
        if (ent->behavior.type == Value::Type::Table && ent->behavior.table &&
            ent->behavior.table->get(Value::string("playSoundWithMixer")).isNull()) {
            if (ent->behavior.table->get(Value::string("playSound")).isNull()) {
                ent->behavior.table->set(Value::string("playSound"), nativeFn([](VM& vm, const Value&, const std::vector<Value>& a) {
                                             std::string path = argS(a, 0);
                                             double note = a.size() > 1 ? argN(a, 1, 60) : 60;
                                             float pan = (float)argN(a, 3, 0);
                                             float vol = (float)argN(a, 4, 1);
                                             Value audio = vm.getGlobal("Audio");
                                             return vm.call(vm.memberGet(audio, "playSound"),
                                                             {Value::string(path), Value::floating(note), Value::floating(argN(a, 2, 0)), Value::floating(pan), Value::floating(vol)});
                                         }));
            }
            ent->behavior.table->set(Value::string("playSoundWithMixer"), nativeFn([](VM& vm, const Value&, const std::vector<Value>& a) {
                                         std::string path = argS(a, 1);
                                         if (path.empty()) path = argS(a, 0);
                                         double note = a.size() > 2 ? argN(a, 2, 60) : 60;
                                         bool muted = a.size() > 3 && a[3].truthy();
                                         float vol = (float)argN(a, 4, 1);
                                         if (muted) vol = 0.f;
                                         Value audio = vm.getGlobal("Audio");
                                         return vm.call(vm.memberGet(audio, "playSound"),
                                                         {Value::string(path), Value::floating(note), Value::floating(0), Value::floating(0), Value::floating(vol)});
                                     }));
        }
        callMethod(app, native, "constructor", {});
    } else app.vm.logOnce("unimplemented entity " + type);
    app.detail->entities[ent->id] = ent;
    return native;
}

Value makeIterator(App& app, std::vector<int> ids) {
    struct Iter {
        std::vector<int> ids;
        size_t i = 0;
    };
    auto it = std::make_shared<Iter>();
    it->ids = std::move(ids);
    auto n = makeNative("iterator");
    n->payload = it;
    n->methods["isValid"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto iter = std::static_pointer_cast<Iter>(self.native->payload);
        return Value::boolean(iter->i < iter->ids.size());
    };
    n->methods["goToNext"] = [](VM&, const Value& self, const std::vector<Value>&) {
        auto iter = std::static_pointer_cast<Iter>(self.native->payload);
        if (iter->i < iter->ids.size()) ++iter->i;
        return Value::nul();
    };
    n->methods["get"] = [&app](VM&, const Value& self, const std::vector<Value>&) {
        auto iter = std::static_pointer_cast<Iter>(self.native->payload);
        if (iter->i >= iter->ids.size()) return Value::nul();
        return entityValue(app, iter->ids[iter->i]);
    };
    return Value::makeNative(n);
}

void registerKeys(App& app) {
    const char* names[] = {
        "KEYBOARD_UP", "KEYBOARD_DOWN", "KEYBOARD_LEFT", "KEYBOARD_RIGHT", "KEYBOARD_SPACE", "KEYBOARD_ENTER",
        "KEYBOARD_ESCAPE", "KEYBOARD_TAB", "KEYBOARD_BACKSPACE", "KEYBOARD_LEFTSHIFT", "KEYBOARD_RIGHTSHIFT",
        "KEYBOARD_LEFTCONTROL", "KEYBOARD_RIGHTCONTROL", "KEYBOARD_LEFTALT", "KEYBOARD_A", "KEYBOARD_B",
        "KEYBOARD_C", "KEYBOARD_D", "KEYBOARD_E", "KEYBOARD_F", "KEYBOARD_G", "KEYBOARD_H", "KEYBOARD_I",
        "KEYBOARD_J", "KEYBOARD_K", "KEYBOARD_L", "KEYBOARD_M", "KEYBOARD_N", "KEYBOARD_O", "KEYBOARD_P",
        "KEYBOARD_Q", "KEYBOARD_R", "KEYBOARD_S", "KEYBOARD_T", "KEYBOARD_U", "KEYBOARD_V", "KEYBOARD_W",
        "KEYBOARD_X", "KEYBOARD_Y", "KEYBOARD_Z", "KEYBOARD_0", "KEYBOARD_1", "KEYBOARD_2", "KEYBOARD_3",
        "KEYBOARD_4", "KEYBOARD_5", "KEYBOARD_6", "KEYBOARD_7", "KEYBOARD_8", "KEYBOARD_9", "KEYBOARD_F1",
        "KEYBOARD_F2", "KEYBOARD_F3", "KEYBOARD_F4", "KEYBOARD_F5", "KEYBOARD_F6", "KEYBOARD_F9", "KEYBOARD_F11",
        "JOYSTICK0_UP", "JOYSTICK0_DOWN", "JOYSTICK0_LEFT", "JOYSTICK0_RIGHT", "JOYSTICK0_CROSS", "JOYSTICK0_CIRCLE",
        "JOYSTICK0_SQUARE", "JOYSTICK0_TRIANGLE", "JOYSTICK0_L1", "JOYSTICK0_R1", "JOYSTICK0_L2", "JOYSTICK0_R2",
        "JOYSTICK0_START", "JOYSTICK0_SELECT", "JOYSTICK0_ACCEPT", "JOYSTICK0_CANCEL", "JOYSTICK0_LS_UP",
        "JOYSTICK0_LS_DOWN", "JOYSTICK0_LS_LEFT", "JOYSTICK0_LS_RIGHT", "JOYSTICK0_RS_UP", "JOYSTICK0_RS_DOWN"};
    for (const char* n : names) keyOf(app, n);
    for (int i = 0; i < 16; ++i) {
        std::string button = "JOYSTICK0_BUTTON" + std::to_string(i);
        keyOf(app, button.c_str());
    }
}

void setDown(App& app, const char* name, bool down) { app.detail->down[keyOf(app, name)] = down; }

Value callMethod(App& app, const Value& obj, const char* name, const std::vector<Value>& args) {
    Value fn = app.vm.memberGet(obj, name);
    if (fn.isNull()) return Value::nul();
    return app.vm.call(fn, args, obj);
}

Value nativeFn(NativeFn fn) {
    auto n = makeNative("function");
    n->call = std::move(fn);
    return Value::makeNative(n);
}

bool callableValue(const Value& fn) {
    return fn.type == Value::Type::Func || (fn.type == Value::Type::Native && fn.native && fn.native->call);
}

Value tableField(const Value& row, const char* name) {
    if (row.type != Value::Type::Table || !row.table) return Value::nul();
    return row.table->get(Value::string(name));
}

void rowsOf(const Value& table, std::vector<Value>& rows) {
    rows.clear();
    if (table.type != Value::Type::Table || !table.table) return;
    std::vector<std::pair<double, Value>> indexed;
    bool numeric = false;
    for (auto& e : table.table->entries) {
        if (e.val.type != Value::Type::Table) continue;
        if (e.key.type == Value::Type::Int || e.key.type == Value::Type::Float) {
            numeric = true;
            indexed.push_back({e.key.asNumber(), e.val});
        }
    }
    if (numeric) {
        std::sort(indexed.begin(), indexed.end(), [](auto& a, auto& b) { return a.first < b.first; });
        for (auto& e : indexed) rows.push_back(e.second);
        return;
    }
    for (auto& e : table.table->entries)
        if (e.val.type == Value::Type::Table) rows.push_back(e.val);
}

// SauceBase.draw was moved into the engine. Record idle (or pulsing) frames
// into the entity draw list; static lists keep those triangles for the blit.
void redrawSauceBase(App& app, const Value& ent) {
    if (ent.type != Value::Type::Table || !ent.table) return;
    std::vector<Value> pulses;
    rowsOf(app.vm.memberGet(ent, "pulseAnimData"), pulses);
    bool pulsePlaying = false;
    for (auto& row : pulses) {
        Value anim = tableField(row, "anim");
        Value playing = app.vm.call(app.vm.memberGet(anim, "isPlaying"), {}, anim);
        if (playing.truthy()) {
            pulsePlaying = true;
            break;
        }
    }
    bool edited = false;
    Value editFn = app.vm.memberGet(ent, "isBeingEdited");
    if (callableValue(editFn)) edited = app.vm.call(editFn, {}, ent).truthy();
    int sid = app.detail->colourScheme;
    Value cached = ent.table->get(Value::string("cachedSchemeID"));
    Value lastPulse = ent.table->get(Value::string("lastDrawPulsePlaying"));
    if (!edited && !cached.isNull() && (int)cached.asInt() == sid && !lastPulse.isNull() && lastPulse.truthy() == pulsePlaying) return;
    app.vm.memberSet(ent, "cachedSchemeID", Value::integer(sid));
    app.vm.memberSet(ent, "lastDrawPulsePlaying", Value::boolean(pulsePlaying));

    Value dl = app.vm.memberGet(ent, "drawList");
    if (dl.isNull()) return;
    callMethod(app, dl, "reset", {});
    callMethod(app, dl, "pushMatrix", {});
    Value pb = app.vm.memberGet(ent, "mainpb");
    Value pos = app.vm.call(app.vm.memberGet(pb, "getPos"), {}, pb);
    Value dir = app.vm.call(app.vm.memberGet(pb, "getDir"), {}, pb);
    callMethod(app, dl, "translate", {pos, app.vm.memberGet(ent, "z")});
    callMethod(app, dl, "rotateZ", {dir});

    std::vector<Value> rows;
    rowsOf(pulsePlaying ? app.vm.memberGet(ent, "pulseAnimData") : app.vm.memberGet(ent, "idleAnimData"), rows);
    Value origin = app.vm.memberGet(ent, "bottomLeftRegistration_pos");
    bool bottomLeft = !origin.isNull();
    Value centered = app.vm.getGlobal("ENTITYBASE_DrawAnimationCentered");
    for (auto& row : rows) {
        Value anim = tableField(row, "anim");
        if (anim.isNull()) continue;
        Value c1 = tableField(row, "colour1");
        Value c2 = tableField(row, "colour2");
        Value width = tableField(row, "animWidth");
        Value height = tableField(row, "animHeight");
        if (bottomLeft) {
            callMethod(app, dl, "pushMatrix", {});
            callMethod(app, dl, "translate", {origin, tableField(row, "zofs")});
            callMethod(app, dl, "scale", {width, height});
            app.vm.call(app.vm.getGlobal("COLOURSCHEME_SetAnimationPaletteColour"), {anim, c1, c2});
            callMethod(app, dl, "drawAnimation", {anim});
            callMethod(app, dl, "popMatrix", {});
        } else if (callableValue(centered)) {
            app.vm.call(centered, {tableField(row, "ofsX"), tableField(row, "ofsY"), tableField(row, "zofs"), width, height, anim, c1, c2, dl});
        }
    }
    callMethod(app, dl, "popMatrix", {});
}

Value duplicateValue(const Value& v, std::unordered_map<const Table*, Value>& seen) {
    if (v.type != Value::Type::Table || !v.table) return v;
    auto found = seen.find(v.table.get());
    if (found != seen.end()) return found->second;
    auto copy = makeTable();
    Value out = Value::makeTable(copy);
    seen[v.table.get()] = out;
    for (auto& e : v.table->entries) copy->set(duplicateValue(e.key, seen), duplicateValue(e.val, seen));
    return out;
}

void markProcessInited(const Value& table) {
    if (table.type != Value::Type::Table || !table.table) return;
    table.table->set(Value::string("_hostInited"), Value::boolean(true));
    for (const char* key : {"Process", "_process"}) {
        Value p = table.table->get(Value::string(key));
        if (p.type == Value::Type::Native && p.native) p.native->fields["inited"] = Value::boolean(true);
    }
}

bool processIsInited(const Value& table) {
    return table.type == Value::Type::Table && table.table && table.table->get(Value::string("_hostInited")).truthy();
}

// init() returning false means "not finished, call again". Null or true means done.
void tryInitProcess(App& app, const Value& table) {
    if (table.type != Value::Type::Table || !table.table || processIsInited(table)) return;
    Value initFn = app.vm.memberGet(table, "init");
    bool callable = initFn.type == Value::Type::Func || (initFn.type == Value::Type::Native && initFn.native && initFn.native->call);
    if (!callable) {
        markProcessInited(table);
        return;
    }
    Value result = app.vm.call(initFn, {}, table);
    bool retry = (result.type == Value::Type::Int && result.i == 0) || (result.type == Value::Type::Float && result.f == 0.0);
    if (!retry) markProcessInited(table);
}

void pumpProcessInits(App& app) {
    for (int pass = 0; pass < 8; ++pass) {
        std::vector<Value> stack = app.detail->stack;
        bool pending = false;
        for (auto& proc : stack) {
            if (processIsInited(proc)) continue;
            pending = true;
            tryInitProcess(app, proc);
        }
        if (!pending) break;
    }
}

void dispatchEntityKey(App& app, const char* keyName, bool down) {
    Value code = Value::integer(keyOf(app, keyName));
    std::vector<int> ids;
    for (auto& e : app.detail->entities)
        if (e.second && e.second->alive) ids.push_back(e.first);
    for (int id : ids) {
        auto it = app.detail->entities.find(id);
        if (it == app.detail->entities.end() || !it->second->alive) continue;
        callMethod(app, entityValue(app, id), down ? "onKeyPress" : "onKeyRelease", {code});
    }
}

void dispatchProcessKey(App& app, const char* keyName, bool down) {
    Value code = Value::integer(keyOf(app, keyName));
    auto callable = [](const Value& fn) {
        return fn.type == Value::Type::Func || (fn.type == Value::Type::Native && fn.native && fn.native->call);
    };
    // Snapshot first. A handler can push or terminate processes while we walk.
    std::vector<Value> procs = app.detail->stack;
    for (int i = (int)procs.size() - 1; i >= 0; --i) {
        const Value& proc = procs[(size_t)i];
        if (down) {
            Value press = app.vm.memberGet(proc, "onKeyPress");
            Value typed = app.vm.memberGet(proc, "onKeyType");
            if (callable(press)) app.vm.call(press, {code}, proc);
            if (callable(typed)) app.vm.call(typed, {code}, proc);
        } else {
            Value release = app.vm.memberGet(proc, "onKeyRelease");
            if (callable(release)) app.vm.call(release, {code}, proc);
        }
    }
    // Tutorial paging lines set entityMenuChangePage in onBegin, but update() can
    // restore it to false before the player presses L1/R1. menu.gm skips changePage
    // when the flag is false, so page the open toolbox directly in that case.
    if (down && (std::strcmp(keyName, "JOYSTICK0_L1") == 0 || std::strcmp(keyName, "JOYSTICK0_R1") == 0)) {
        auto mainIt = app.detail->processes.find("Platformer_Main");
        if (mainIt != app.detail->processes.end() && mainIt->second.type == Value::Type::Table && mainIt->second.table) {
            std::string mode = mainIt->second.table->get(Value::string("mode")).str;
            if (mode == "edit" || mode == "editPlay" || mode == "trophyEdit") {
                bool allowPage = false;
                Value tf = mainIt->second.table->get(Value::string("tutorialFlags"));
                if (tf.type == Value::Type::Table && tf.table)
                    allowPage = tf.table->get(Value::string("entityMenuChangePage")).truthy();
                if (!allowPage) {
                    Value menu;
                    for (auto& kv : app.detail->processes) {
                        if (kv.first.find("EntityMenu") != std::string::npos) {
                            menu = kv.second;
                            break;
                        }
                    }
                    if (menu.type == Value::Type::Table && menu.table && menu.table->get(Value::string("open")).truthy()) {
                        int dir = std::strcmp(keyName, "JOYSTICK0_L1") == 0 ? -1 : 1;
                        callMethod(app, menu, "changePage", {Value::integer(dir)});
                    }
                }
            }
        }
    }
}

void ensureGlobalScript(App& app, const std::string& name) {
    if (name.empty()) return;
    if (app.vm.getGlobal(name).type == Value::Type::Func) return;
    std::string path = name;
    for (char& c : path)
        if (c == '_') c = '/';
    path += ".gm";
    if (!app.vfs.exists(path)) {
        app.vm.logOnce("ERROR: Could not load script " + path);
        return;
    }
    if (!app.detail->loadingScripts.insert(path).second) return;
    auto text = app.vfs.readText(path);
    if (text) app.vm.execute(*text, path);
    app.detail->loadingScripts.erase(path);
}

void attachProcessMethods(App& app, const std::shared_ptr<Native>& proc, const Value& table) {
    if (proc->tag <= 0) proc->tag = app.detail->nextProc++;
    int procId = proc->tag;
    proc->methods["getObjectID"] = [procId](VM&, const Value&, const std::vector<Value>&) { return Value::integer(procId); };
    auto makeList = [&app](VM&, const Value&, const std::vector<Value>&) {
        int idx = (int)app.detail->lists.size();
        app.detail->lists.push_back(DList{});
        auto n = makeNative("DrawList");
        n->tag = idx;
        bindDraw(app, n, idx);
        return Value::makeNative(n);
    };
    proc->methods["setupPreDrawList"] = makeList;
    proc->methods["setupPostDrawList"] = makeList;
    proc->methods["stopFades"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    proc->methods["setIsUpdatesEntities"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    proc->methods["setFileArea"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    proc->methods["terminate"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        if (!app.detail->stack.empty()) app.detail->stack.pop_back();
        app.detail->modal = false;
        if (!app.detail->stack.empty()) app.detail->active = app.detail->stack.back();
        return Value::nul();
    };
    proc->methods["setIsStealsInputFocus"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    proc->methods["isInited"] = [](VM&, const Value& self, const std::vector<Value>&) {
        if (self.type == Value::Type::Table && self.table) return Value::boolean(self.table->get(Value::string("_hostInited")).truthy());
        if (self.type == Value::Type::Native && self.native) return Value::boolean(self.native->fields["inited"].truthy());
        return Value::boolean(false);
    };
    if (table.type != Value::Type::Table || !table.table) return;
    table.table->set(Value::string("_hostProcId"), Value::integer(proc->tag));
    for (auto& method : proc->methods) {
        if (!table.table->get(Value::string(method.first)).isNull()) continue;
        table.table->set(Value::string(method.first), nativeFn(method.second));
    }
}

void installPlatformerScreenMethods(App& app, const Value& table) {
    (void)app;
    if (table.type != Value::Type::Table || !table.table) return;
    auto missing = [&](const char* n) { return table.table->get(Value::string(n)).isNull(); };
    auto put = [&](const char* n, NativeFn fn) {
        if (missing(n)) table.table->set(Value::string(n), nativeFn(std::move(fn)));
    };
    auto cells = [](const Value& self, const char* field, double fallback) {
        if (self.type != Value::Type::Table || !self.table) return fallback;
        Value v = self.table->get(Value::string(field));
        return v.isNull() ? fallback : v.asNumber();
    };
    put("getNumCellsX", [cells](VM&, const Value& self, const std::vector<Value>&) {
        return Value::floating(cells(self, "numCellsX", 16));
    });
    put("getNumCellsY", [cells](VM&, const Value& self, const std::vector<Value>&) {
        return Value::floating(cells(self, "numCellsY", 9));
    });
    // The commented script formula is 16*4 by 9*4 (64 by 36). The screens saved in the
    // level (minScreenX/minScreenY) are a smaller 16:9 page: every single-page entity in
    // the tutorial lands in this span, and misses a 64-wide page. The camera uses this
    // same width, so one page fills the view.
    const double pageW = 39.0365;
    const double pageH = pageW * 9.0 / 16.0;
    put("getScreenWidth", [pageW](VM&, const Value&, const std::vector<Value>&) { return Value::floating(pageW); });
    put("getScreenHeight", [pageH](VM&, const Value&, const std::vector<Value>&) { return Value::floating(pageH); });
    auto screenIndex = [](VM& vm, const Value& self, const std::vector<Value>& a, const char* widthName) {
        Value fn = self.type == Value::Type::Table && self.table ? self.table->get(Value::string(widthName)) : Value::nul();
        double span = vm.call(fn, {}, self).asNumber();
        if (span == 0) return Value::integer(0);
        double x = a.empty() ? 0 : a[0].asNumber();
        return Value::integer((int64_t)std::floor(x / span));
    };
    put("getScreenX", [screenIndex](VM& vm, const Value& self, const std::vector<Value>& a) {
        return screenIndex(vm, self, a, "getScreenWidth");
    });
    put("getScreenY", [screenIndex](VM& vm, const Value& self, const std::vector<Value>& a) {
        return screenIndex(vm, self, a, "getScreenHeight");
    });
    put("setCurrentScreenX", [](VM&, const Value& self, const std::vector<Value>& a) {
        if (self.type == Value::Type::Table && self.table)
            self.table->set(Value::string("currentScreenX"), a.empty() ? Value::integer(0) : a[0]);
        return Value::nul();
    });
    put("setCurrentScreenY", [](VM&, const Value& self, const std::vector<Value>& a) {
        if (self.type == Value::Type::Table && self.table)
            self.table->set(Value::string("currentScreenY"), a.empty() ? Value::integer(0) : a[0]);
        return Value::nul();
    });
    put("getCurrentScreenX", [](VM&, const Value& self, const std::vector<Value>&) {
        if (self.type != Value::Type::Table || !self.table) return Value::integer(0);
        Value v = self.table->get(Value::string("currentScreenX"));
        return v.isNull() ? Value::integer(0) : v;
    });
    put("getCurrentScreenY", [](VM&, const Value& self, const std::vector<Value>&) {
        if (self.type != Value::Type::Table || !self.table) return Value::integer(0);
        Value v = self.table->get(Value::string("currentScreenY"));
        return v.isNull() ? Value::integer(0) : v;
    });
}

Value startProcess(App& app, const std::string& name, bool replace) {
    ensureGlobalScript(app, name);
    Value fn = app.vm.getGlobal(name);
    auto proc = makeNative("Process");
    proc->fields["name"] = Value::string(name);
    Value native = Value::makeNative(proc);
    Value table = Value::nul();
    if (fn.type == Value::Type::Func) table = app.vm.call(fn, {native});
    else app.vm.logOnce("unimplemented process " + name);
    if (table.isNull()) table = native;
    attachProcessMethods(app, proc, table);
    if (replace) app.detail->stack.clear();
    app.detail->stack.push_back(table);
    app.detail->processes[name] = table;
    app.detail->active = table;
    if (name == "Platformer_Main") installPlatformerScreenMethods(app, table);
    callMethod(app, table, "constructor", {});
    return table;
}

void viewRect(const App& app, float& left, float& right, float& bottom, float& top) {
    float ar = app.screenH ? (float)app.screenW / (float)app.screenH : 16.f / 9.f;
    float scale = (float)app.detail->viewScale;
    if (scale < 0.05f) scale = 1.f;
    float visW, visH;
    if (app.detail->aspectView) {
        visH = 1.f / scale;
        visW = visH * ar;
    } else {
        // CameraHelper.gm: visibleWidth = 4 * z * sin(atan2(0.5, 1)).
        const float sintheta = 0.44721359f;
        float z = (float)std::fabs(app.detail->camZ);
        if (z > 1e-4f) {
            visW = 4.f * z * sintheta / scale;
            visH = visW / ar;
        } else {
            visH = 16.f / scale;
            visW = visH * ar;
        }
    }
    float hw = visW * 0.5f;
    float hh = visH * 0.5f;
    float cx = app.detail->aspectView ? 0.f : (float)app.detail->camX;
    float cy = app.detail->aspectView ? 0.f : (float)app.detail->camY;
    left = cx - hw;
    right = cx + hw;
    bottom = cy - hh;
    top = cy + hh;
}

void drawScreenText(App& app, float x, float y, float size, const std::string& text) {
    auto n = makeNative("tmp");
    bindDraw(app, n, 0);
    n->methods["print"](app.vm, Value::nul(),
                        {Value::floating(x), Value::floating(y), Value::floating(0), Value::string(text), Value::floating(size),
                         Value::integer(0)});
}

void drawScreenChrome(App& app, float left, float right, float bottom, float top) {
    if (!app.helpOpen && !app.consoleOpen) return;
    if (app.detail->font.glyphs.empty()) loadFont(app, "courierFont.json");
    auto& L = dlist(app, 0);
    auto savedM = L.mats;
    auto savedC = L.colors;
    L.mats = {Aff{}};
    if (L.colors.empty()) L.colors.push_back({1, 1, 1, 1});
    float vh = std::max(0.001f, top - bottom);
    float size = vh * 0.034f;
    float pad = vh * 0.02f;
    float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
    if (app.helpOpen) {
        float barTop = bottom + size * 2.7f;
        L.colors.back() = {0.f, 0.f, 0.f, 0.72f};
        float q[8] = {left, bottom, right, bottom, right, barTop, left, barTop};
        quad(app, 0, 0, q, uv);
        L.colors.back() = {1.f, 1.f, 1.f, 1.f};
        drawScreenText(app, left + pad, bottom + pad + size * 1.15f, size, "Move: arrows or WASD     Resize screen: W and S");
        drawScreenText(app, left + pad, bottom + pad, size,
                       "Move: arrows or WASD    Jump: X, Space, or A    Screens: right stick or IJKL    F3 editor");
    }
    if (app.consoleOpen) {
        float barBottom = top - pad - size * 16.f;
        L.colors.back() = {0.f, 0.f, 0.f, 0.55f};
        float q[8] = {left, barBottom, right, barBottom, right, top, left, top};
        quad(app, 0, 0, q, uv);
        L.colors.back() = {1.f, 0.95f, 0.75f, 1.f};
        float y = top - pad - size;
        int shown = 0;
        for (int i = (int)app.console.size() - 1; i >= 0 && shown < 14; --i, ++shown) {
            drawScreenText(app, left + pad, y, size * 0.8f, app.console[i]);
            y -= size;
        }
    }
    L.mats = savedM;
    L.colors = savedC;
}

} // namespace

void hostNote(App& app, const std::string& line) {
    std::cout << line << "\n";
    app.console.push_back(line);
    if (app.console.size() > 400) app.console.erase(app.console.begin(), app.console.begin() + 200);
}

void hostInit(App& app) {
    app.detail = new App::Detail();
    app.vm.log = [&app](const std::string& s) { hostNote(app, s); };
}

void hostShutdown(App& app) {
    app.audio.close();
    app.draw.shutdown();
    delete app.detail;
    app.detail = nullptr;
}

bool hostBoot(App& app) {
    registerKeys(app);
    const char* noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int oct = 0; oct <= 8; ++oct) {
        for (int semi = 0; semi < 12; ++semi) {
            int midi = (oct + 1) * 12 + semi;
            std::string name = std::string(noteNames[semi]) + std::to_string(oct);
            if (name.find('#') != std::string::npos) continue;
            app.vm.setGlobal(name, Value::integer(midi));
        }
    }
    app.vm.setGlobal("_", nativeFn([](VM& vm, const Value&, const std::vector<Value>& a) {
                         if (a.empty()) return Value::string("");
                         return a[0].type == Value::Type::Str ? a[0] : Value::string(vm.stringify(a[0]));
                     }));
    app.vm.setGlobal("FILE_IsExists", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         std::string path = argS(a, 0);
                         if (path.empty()) return Value::boolean(false);
                         if (app.vfs.exists(path)) return Value::boolean(true);
                         std::string resolved = resolveAssetPath(app, path);
                         return Value::boolean(!resolved.empty() && resolved != path && app.vfs.exists(resolved));
                     }));
    app.vm.setGlobal("SAVEDATA_getSystemFreeSpaceQuota", nativeFn([](VM&, const Value&, const std::vector<Value>&) {
                         return Value::integer(1024 * 1024);
                     }));
    app.vm.setGlobal("SAVEDATA_setSaveSystemSafe", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); }));
    app.vm.setGlobal("SAVEDATA_doRequest", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); }));
    app.vm.setGlobal("SAVEDATA_isRequestDone", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); }));
    app.vm.setGlobal("OnlineCoordinator_IsOnline", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(false); }));
    app.vm.setGlobal("OnlineCoodrinator_isOnline", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(false); }));
    app.vm.setGlobal("OnlineCoordinator_IsOffline", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); }));
    app.vm.setGlobal("OnlineCoordinator_GetLastError", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); }));
    app.vm.setGlobal("OnlineCoordinator_GoOffline", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); }));
    app.vm.setGlobal("GAME_RegisterFunctionCallbacks", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); }));
    app.vm.setGlobal("SPLASHSCREEN_FinalizeSplashScreenAndGetResults", nativeFn([](VM&, const Value&, const std::vector<Value>&) {
                         auto t = makeTable();
                         t->set(Value::string("savedataResult"), Value::integer(0));
                         t->set(Value::string("SAVEDATARESULT_NOSAVE"), Value::integer(0));
                         t->set(Value::string("SAVEDATARESULT_NEWSAVE"), Value::integer(1));
                         t->set(Value::string("SAVEDATARESULT_NOTOC"), Value::integer(2));
                         t->set(Value::string("SAVEDATARESULT_OK"), Value::integer(3));
                         t->set(Value::string("SAVEDATARESULT_OK_TOCXML"), Value::integer(4));
                         return Value::makeTable(t);
                     }));
    {
        auto seq = makeNative("MainSequencer");
        seq->methods["stop"] = [&app](VM&, const Value&, const std::vector<Value>&) {
            app.detail->seqRunning = false;
            return Value::nul();
        };
        seq->methods["start"] = [&app](VM&, const Value&, const std::vector<Value>&) {
            app.detail->seqRunning = true;
            return Value::nul();
        };
        seq->methods["getBPM"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(120); };
        seq->methods["setBPM"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
        seq->methods["getCurrentStep"] = [&app](VM&, const Value&, const std::vector<Value>&) {
            return Value::integer(app.detail->seqStep);
        };
        seq->methods["gotoStep"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
            app.detail->seqStep = argI(a, 0, -1);
            app.detail->seqAcc = 0;
            return Value::nul();
        };
        seq->methods["getMSPerStep"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(kSeqMsPerStep); };
        seq->methods["getNumStepsPerPattern"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(32); };
        seq->methods["setNumStepsPerPattern"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
        seq->methods["clearTriggers"] = [&app](VM&, const Value&, const std::vector<Value>&) {
            for (auto& step : app.detail->seqTriggers) step.clear();
            return Value::nul();
        };
        seq->methods["setTrigger"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
            int step = argI(a, 0);
            if (step < 0) return Value::nul();
            if ((int)app.detail->seqTriggers.size() <= step) app.detail->seqTriggers.resize(step + 1);
            auto& slot = app.detail->seqTriggers[step];
            bool enable = a.size() < 3 || a[2].truthy();
            auto same = [](const Value& p, const Value& q) {
                return p.type == Value::Type::Native && q.type == Value::Type::Native && p.native == q.native;
            };
            if (!enable) {
                if (a.size() > 1) slot.erase(std::remove_if(slot.begin(), slot.end(), [&](const Value& v) { return same(v, a[1]); }), slot.end());
                return Value::nul();
            }
            if (a.size() > 1)
                for (auto& v : slot)
                    if (same(v, a[1])) return Value::nul();
            if (a.size() > 1) slot.push_back(a[1]);
            return Value::nul();
        };
        seq->methods["addTrigger"] = seq->methods["setTrigger"];
        app.vm.setGlobal("MainSequencer", Value::makeNative(seq));
    }
    auto stubType = [](const char* name) {
        std::string type = name;
        return nativeFn([type](VM&, const Value&, const std::vector<Value>&) { return Value::makeNative(makeNative(type)); });
    };
    app.vm.setGlobal("SEQUENCER", stubType("SEQUENCER"));
    app.vm.setGlobal("SEQUENCERACTION", stubType("SEQUENCERACTION"));
    app.vm.setGlobal("ENVELOPE", nativeFn([](VM&, const Value&, const std::vector<Value>&) {
                         struct Env {
                             std::vector<std::pair<double, double>> pts;
                             double time = 0;
                         };
                         auto env = std::make_shared<Env>();
                         auto o = makeNative("ENVELOPE");
                         o->payload = env;
                         o->methods["appendPoint"] = [env](VM&, const Value&, const std::vector<Value>& a) {
                             env->pts.push_back({argN(a, 0), argN(a, 1)});
                             return Value::nul();
                         };
                         o->methods["setTime"] = [env](VM&, const Value&, const std::vector<Value>& a) {
                             env->time = argN(a, 0);
                             return Value::nul();
                         };
                         o->methods["isDone"] = [env](VM&, const Value&, const std::vector<Value>&) {
                             double end = 0;
                             for (auto& p : env->pts) end = std::max(end, p.first);
                             return Value::boolean(env->pts.empty() || env->time >= end - 1e-4);
                         };
                         o->methods["getValue"] = [env](VM&, const Value&, const std::vector<Value>&) {
                             if (env->pts.empty()) return Value::floating(0);
                             if (env->time <= env->pts.front().first) return Value::floating(env->pts.front().second);
                             for (size_t i = 1; i < env->pts.size(); ++i) {
                                 if (env->time > env->pts[i].first) continue;
                                 double span = env->pts[i].first - env->pts[i - 1].first;
                                 double u = span == 0 ? 1 : (env->time - env->pts[i - 1].first) / span;
                                 double v = env->pts[i - 1].second + (env->pts[i].second - env->pts[i - 1].second) * u;
                                 return Value::floating(v);
                             }
                             return Value::floating(env->pts.back().second);
                         };
                         return Value::makeNative(o);
                     }));
    auto fillVerts = [](VM&, const Value&, const std::vector<Value>& a, bool triangle) {
        if (a.size() < 2 || a[0].type != Value::Type::Table || !a[0].table) return Value::nul();
        if (a[1].type != Value::Type::Table || !a[1].table) return Value::nul();
        auto num = [](const std::shared_ptr<Table>& t, const char* k, double& o) {
            if (!t) return false;
            Value v = t->get(Value::string(k));
            if (v.type != Value::Type::Int && v.type != Value::Type::Float) return false;
            o = v.asNumber();
            return true;
        };
        auto beh = a[1].table;
        Value cdv = beh->get(Value::string("configureData"));
        auto cd = cdv.type == Value::Type::Table ? cdv.table : nullptr;
        auto pick = [&](const char* k, double& o) { return num(beh, k, o) || num(cd, k, o); };
        double ax, ay, bx, by, cx, cy, dx = 0, dy = 0;
        if (!pick("ax", ax) || !pick("ay", ay) || !pick("bx", bx) || !pick("by", by) || !pick("cx", cx) || !pick("cy", cy))
            return Value::nul();
        bool hasD = !triangle && pick("dx", dx) && pick("dy", dy);
        double px = 0, py = 0;
        if (cd) {
            num(cd, "posX", px);
            num(cd, "posY", py);
        }
        std::vector<std::pair<double, double>> pts = {{px + ax, py + ay}, {px + bx, py + by}, {px + cx, py + cy}};
        if (hasD) pts.push_back({px + dx, py + dy});
        // Thickness 0 is the centerline the ground mesh uses. The tutorial outline
        // passes a positive inset and a negative outset so the stroke has width
        // and stays centered on that same centerline.
        double distIn = a.size() > 2 ? a[2].asNumber() : 0;
        if (std::fabs(distIn) > 1e-8 && pts.size() >= 3) {
            auto unit = [](double x, double y) {
                double len = std::hypot(x, y);
                if (len < 1e-8) return std::pair<double, double>{0, 0};
                return std::pair<double, double>{x / len, y / len};
            };
            std::vector<std::pair<double, double>> inset;
            int n = (int)pts.size();
            for (int i = 0; i < n; ++i) {
                auto prev = pts[(i + n - 1) % n];
                auto next = pts[(i + 1) % n];
                auto cur = pts[i];
                auto tn = unit(next.first - cur.first, next.second - cur.second);
                auto tp = unit(prev.first - cur.first, prev.second - cur.second);
                inset.push_back({cur.first + (tn.first + tp.first) * distIn, cur.second + (tn.second + tp.second) * distIn});
            }
            pts.swap(inset);
        }
        std::vector<Value> old;
        for (auto& e : a[0].table->entries) old.push_back(e.key);
        for (auto& k : old) a[0].table->set(k, Value::nul());
        for (size_t i = 0; i < pts.size(); ++i) a[0].table->set(Value::integer((int64_t)i), makeVec(pts[i].first, pts[i].second));
        return Value::nul();
    };
    app.vm.setGlobal("GAME_CalculateFillVerts", nativeFn([fillVerts](VM& vm, const Value& self, const std::vector<Value>& a) {
                         return fillVerts(vm, self, a, false);
                     }));
    app.vm.setGlobal("GAME_CalculateTriangleFillVerts", nativeFn([fillVerts](VM& vm, const Value& self, const std::vector<Value>& a) {
                         return fillVerts(vm, self, a, true);
                     }));
    app.vm.setGlobal("ENTITYLISTREFCONTAINER", stubType("ENTITYLISTREFCONTAINER"));
    struct Pulse {
        double birth = 31, sustain = 0, decay = 361;
        double elapsed = 0, value = 0;
        bool running = false;
        bool done = false;
        void advance(double ms) {
            if (!running) return;
            elapsed += ms;
            if (elapsed < birth) value = birth > 0 ? elapsed / birth : 1;
            else if (elapsed < birth + sustain) value = 1;
            else if (elapsed < birth + sustain + decay) {
                double t = elapsed - birth - sustain;
                value = decay > 0 ? 1.0 - t / decay : 0;
            } else {
                value = 0;
                running = false;
                done = true;
            }
        }
    };
    app.vm.setGlobal("PULSEPERC", nativeFn([](VM&, const Value&, const std::vector<Value>&) {
                         auto pulse = std::make_shared<Pulse>();
                         auto o = makeNative("PULSEPERC");
                         o->payload = pulse;
                         auto setTimes = [pulse](VM&, const Value&, const std::vector<Value>& a) {
                             pulse->birth = argN(a, 0, 31);
                             pulse->decay = argN(a, 1, 361);
                             pulse->sustain = 0;
                             return Value::nul();
                         };
                         o->methods["setByTime"] = setTimes;
                         o->methods["setByRate"] = setTimes;
                         o->methods["setSustainTime"] = [pulse](VM&, const Value&, const std::vector<Value>& a) {
                             pulse->sustain = argN(a, 0, 0);
                             return Value::nul();
                         };
                         o->methods["pulse"] = [pulse](VM&, const Value&, const std::vector<Value>&) {
                             pulse->elapsed = 0;
                             pulse->value = 0;
                             pulse->running = true;
                             pulse->done = false;
                             return Value::nul();
                         };
                         o->methods["reset"] = [pulse](VM&, const Value&, const std::vector<Value>&) {
                             pulse->elapsed = 0;
                             pulse->value = 0;
                             pulse->running = false;
                             pulse->done = true;
                             return Value::nul();
                         };
                         o->methods["update"] = [pulse](VM&, const Value&, const std::vector<Value>& a) {
                             pulse->advance(argN(a, 0, 0));
                             return Value::floating(pulse->value);
                         };
                         o->methods["getValue"] = [pulse](VM&, const Value&, const std::vector<Value>&) {
                             return Value::floating(pulse->value);
                         };
                         o->methods["isDone"] = [pulse](VM&, const Value&, const std::vector<Value>&) {
                             return Value::boolean(pulse->done);
                         };
                         return Value::makeNative(o);
                     }));
    auto formatMs = [](double ms) {
        if (ms < 0) ms = 0;
        int total = (int)(ms / 1000.0);
        int m = total / 60;
        int s = total % 60;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d:%02d", m, s);
        return Value::string(buf);
    };
    app.vm.setGlobal("STRINGHELPER_MakeTimeString", nativeFn([formatMs](VM&, const Value&, const std::vector<Value>& a) {
                         return formatMs(argN(a, 0, 0));
                     }));
    app.vm.setGlobal("STRINGHELPER_MakeTimeTable", nativeFn([formatMs](VM&, const Value&, const std::vector<Value>& a) {
                         return formatMs(argN(a, 0, 0));
                     }));
    app.vm.setGlobal("globals", nativeFn([](VM& vm, const Value&, const std::vector<Value>&) {
                         auto t = makeTable();
                         for (auto& g : vm.globals) t->set(Value::string(g.first), g.second);
                         return Value::makeTable(t);
                     }));
    app.vm.setGlobal("PRINTINFO", nativeFn([](VM&, const Value&, const std::vector<Value>&) {
                         auto t = makeTable();
                         t->set(Value::string("left"), Value::floating(0));
                         t->set(Value::string("right"), Value::floating(4));
                         t->set(Value::string("top"), Value::floating(0));
                         t->set(Value::string("bottom"), Value::floating(0));
                         return Value::makeTable(t);
                     }));
    app.vm.setGlobal("VIDEOHELPER_DrawFilledPolygon", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         auto sh = std::make_shared<Shape>();
                         sh->type = 5;
                         if (!a.empty() && a[0].type == Value::Type::Table && a[0].table) {
                             int n = a.size() > 1 ? (int)a[1].asNumber() : (int)a[0].table->entries.size();
                             for (int i = 0; i < n; ++i) {
                                 Value v = a[0].table->get(Value::integer(i));
                                 if (v.type != Value::Type::Native || !v.native || !v.native->payload) continue;
                                 if (v.native->typeName != "vector") continue;
                                 auto p = std::static_pointer_cast<Vec2>(v.native->payload);
                                 sh->xy.push_back((float)p->x);
                                 sh->xy.push_back((float)p->y);
                             }
                         }
                         auto o = makeNative("shape");
                         o->payload = sh;
                         return Value::makeNative(o);
                     }));
    auto shapeNative = [](std::shared_ptr<Shape> sh) {
        auto o = makeNative("shape");
        o->payload = sh;
        return Value::makeNative(o);
    };
    app.vm.setGlobal("VIDEOHELPER_DrawFilledCircle", nativeFn([shapeNative](VM&, const Value&, const std::vector<Value>& a) {
                         auto sh = std::make_shared<Shape>();
                         sh->type = 5;
                         float r = (float)argN(a, 3, argN(a, 2, 1));
                         if (r < 0.05f) r = 0.05f;
                         sh->xy.push_back(0);
                         sh->xy.push_back(0);
                         const int n = 16;
                         for (int i = 0; i <= n; ++i) {
                             float ang = (float)i / n * 6.2831853f;
                             sh->xy.push_back(std::cos(ang) * r);
                             sh->xy.push_back(std::sin(ang) * r);
                         }
                         return shapeNative(sh);
                     }));
    app.vm.setGlobal("VIDEOHELPER_DrawFilledDonut", nativeFn([shapeNative](VM&, const Value&, const std::vector<Value>& a) {
                         auto sh = std::make_shared<Shape>();
                         sh->type = 3;
                         float r = (float)argN(a, 3, 0.6f);
                         float th = (float)argN(a, 5, 0.2f);
                         float inner = std::max(0.02f, r - th * 0.5f);
                         float outer = r + th * 0.5f;
                         const int n = 16;
                         for (int i = 0; i < n; ++i) {
                             float a0 = (float)i / n * 6.2831853f;
                             float a1 = (float)(i + 1) / n * 6.2831853f;
                             float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
                             float ring[12] = {c0 * inner, s0 * inner, c0 * outer, s0 * outer, c1 * outer, s1 * outer,
                                               c0 * inner, s0 * inner, c1 * outer, s1 * outer, c1 * inner, s1 * inner};
                             sh->xy.insert(sh->xy.end(), ring, ring + 12);
                         }
                         return shapeNative(sh);
                     }));
    auto math1 = [](double (*fn)(double)) {
        return nativeFn([fn](VM&, const Value&, const std::vector<Value>& a) { return Value::floating(fn(a.empty() ? 0 : a[0].asNumber())); });
    };
    app.vm.setGlobal("MATH_ABS", math1(std::fabs));
    app.vm.setGlobal("MATH_FLOOR", math1(std::floor));
    app.vm.setGlobal("MATH_SQRT", math1(std::sqrt));
    app.vm.setGlobal("MATH_SIN", math1(std::sin));
    app.vm.setGlobal("MATH_COS", math1(std::cos));
    app.vm.setGlobal("MATH_ACOS", math1(std::acos));
    app.vm.setGlobal("MATH_EXP", math1(std::exp));
    app.vm.setGlobal("MATH_SIGN", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         double v = a.empty() ? 0 : a[0].asNumber();
                         return Value::integer(v < 0 ? -1 : v > 0 ? 1 : 0);
                     }));
    app.vm.setGlobal("MATH_INT", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::integer(a.empty() ? 0 : a[0].asInt());
                     }));
    app.vm.setGlobal("MATH_REAL", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(a.empty() ? 0 : a[0].asNumber());
                     }));
    app.vm.setGlobal("MATH_ROUND", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::integer((int64_t)std::llround(a.empty() ? 0 : a[0].asNumber()));
                     }));
    app.vm.setGlobal("MATH_MIN", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(std::min(argN(a, 0), argN(a, 1)));
                     }));
    app.vm.setGlobal("MATH_MAX", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(std::max(argN(a, 0), argN(a, 1)));
                     }));
    app.vm.setGlobal("MATH_MINI", app.vm.getGlobal("MATH_MIN"));
    app.vm.setGlobal("MATH_MAXI", app.vm.getGlobal("MATH_MAX"));
    app.vm.setGlobal("MATH_MOD", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         double b = argN(a, 1);
                         return Value::floating(b == 0 ? 0 : std::fmod(argN(a, 0), b));
                     }));
    app.vm.setGlobal("MATH_POW", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(std::pow(argN(a, 0), argN(a, 1)));
                     }));
    app.vm.setGlobal("MATH_ATAN2", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(std::atan2(argN(a, 0), argN(a, 1)));
                     }));
    app.vm.setGlobal("MATH_SIN_POW", app.vm.getGlobal("MATH_SIN"));
    app.vm.setGlobal("MATH_COS_POW", app.vm.getGlobal("MATH_COS"));
    app.vm.setGlobal("MATHUTIL_GETINRANGE", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(std::clamp(argN(a, 0), argN(a, 1), argN(a, 2)));
                     }));
    auto expDecay = [](double rate, double dt) {
        double x = -rate * dt;
        if (x < -40) x = -40;
        return std::exp(x);
    };
    app.vm.setGlobal("MATHUTIL_CalculateExponentialDecay", nativeFn([expDecay](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(expDecay(argN(a, 0), argN(a, 1)));
                     }));
    auto vecArg = [](const Value& v, double& x, double& y) {
        if (v.type == Value::Type::Native && v.native && v.native->typeName == "vector" && v.native->payload) {
            auto p = std::static_pointer_cast<Vec2>(v.native->payload);
            x = p->x;
            y = p->y;
            return true;
        }
        return false;
    };
    app.vm.setGlobal("MATHUTIL_GetAngleRad", nativeFn([vecArg](VM&, const Value&, const std::vector<Value>& a) {
                         double x = 1, y = 0;
                         if (!a.empty()) vecArg(a[0], x, y);
                         return Value::floating(std::atan2(y, x));
                     }));
    app.vm.setGlobal("MATHUTIL_Rotate", nativeFn([vecArg](VM&, const Value&, const std::vector<Value>& a) {
                         double x = 0, y = 0;
                         if (!a.empty()) vecArg(a[0], x, y);
                         double ang = a.size() > 1 ? a[1].asNumber() : 0;
                         double c = std::cos(ang), s = std::sin(ang);
                         return makeVec(x * c - y * s, x * s + y * c);
                     }));
    app.vm.setGlobal("MATHUTIL_GetSignedAngleDistance", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         double from = argN(a, 0), to = argN(a, 1);
                         double d = std::fmod(to - from, 6.283185307179586);
                         if (d > 3.141592653589793) d -= 6.283185307179586;
                         if (d < -3.141592653589793) d += 6.283185307179586;
                         return Value::floating(d);
                     }));
    app.vm.setGlobal("MATHUTIL_GetRadiansBetween", nativeFn([vecArg](VM&, const Value&, const std::vector<Value>& a) {
                         double ax = 1, ay = 0, bx = 1, by = 0;
                         if (!a.empty()) vecArg(a[0], ax, ay);
                         if (a.size() > 1) vecArg(a[1], bx, by);
                         double la = std::hypot(ax, ay), lb = std::hypot(bx, by);
                         if (la == 0 || lb == 0) return Value::floating(0);
                         double c = std::clamp((ax * bx + ay * by) / (la * lb), -1.0, 1.0);
                         return Value::floating(std::acos(c));
                     }));
    app.vm.setGlobal("MATHUTIL_FindClosestPointOnLine", nativeFn([vecArg](VM&, const Value&, const std::vector<Value>& a) {
                         double ox = 0, oy = 0, dx = 1, dy = 0, px = 0, py = 0;
                         if (!a.empty()) vecArg(a[0], ox, oy);
                         if (a.size() > 1) vecArg(a[1], dx, dy);
                         if (a.size() > 2) vecArg(a[2], px, py);
                         double dd = dx * dx + dy * dy;
                         double t = dd == 0 ? 0 : ((px - ox) * dx + (py - oy) * dy) / dd;
                         return makeVec(ox + dx * t, oy + dy * t);
                     }));
    app.vm.setGlobal("MATHUTIL_CalculateExponentialDecayReversed", nativeFn([expDecay](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::floating(1.0 - expDecay(argN(a, 0), argN(a, 1)));
                     }));
    app.vm.setGlobal("COLOUR", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         auto rgb = std::make_shared<std::array<float, 4>>();
                         (*rgb)[0] = (float)argN(a, 0, 1);
                         (*rgb)[1] = (float)argN(a, 1, 1);
                         (*rgb)[2] = (float)argN(a, 2, 1);
                         (*rgb)[3] = (float)argN(a, 3, 1);
                         auto o = makeNative("colour");
                         o->payload = rgb;
                         o->methods["getRed"] = [rgb](VM&, const Value&, const std::vector<Value>&) { return Value::floating((*rgb)[0]); };
                         o->methods["getGreen"] = [rgb](VM&, const Value&, const std::vector<Value>&) { return Value::floating((*rgb)[1]); };
                         o->methods["getBlue"] = [rgb](VM&, const Value&, const std::vector<Value>&) { return Value::floating((*rgb)[2]); };
                         o->methods["getAlpha"] = [rgb](VM&, const Value&, const std::vector<Value>&) { return Value::floating((*rgb)[3]); };
                         return Value::makeNative(o);
                     }));
    app.vm.setGlobal("OSID_PS3", Value::integer(1));
    // Retail builds hide the L1 "banks" overlay. That key pages the toolbox.
    app.vm.setGlobal("TARGETID_RETAIL", Value::integer(1));
    app.vm.setGlobal("OSID_NGP", Value::integer(2));
    app.vm.setGlobal("OSID_WIN32", Value::integer(3));
    app.vm.setGlobal("OSID_OSX", Value::integer(4));
    app.vm.setGlobal("FILEHELPER_AREA_GAMEDATA", Value::integer(0));
    app.vm.setGlobal("FILEHELPER_AREA_SAVEDATA", Value::integer(1));
    app.vm.setGlobal("TEXTALIGN_LEFT", Value::integer(0));
    app.vm.setGlobal("TEXTALIGN_CENTER", Value::integer(1));
    app.vm.setGlobal("TEXTALIGN_RIGHT", Value::integer(2));
    const char* shapes[] = {"SHAPETYPE_LINES", "SHAPETYPE_LINESTRIP", "SHAPETYPE_LINELOOP", "SHAPETYPE_TRIANGLES",
                            "SHAPETYPE_TRIANGLESTRIP", "SHAPETYPE_TRIANGLEFAN", "SHAPETYPE_QUADS"};
    for (int i = 0; i < 7; ++i) app.vm.setGlobal(shapes[i], Value::integer(i));
    app.vm.setGlobal("SHAPE", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         auto sh = std::make_shared<Shape>();
                         sh->type = argI(a, 0, 5);
                         sh->quality = std::max(4, argI(a, 1, 32));
                         return makeShapeValue(app, sh);
                     }));
    app.vm.setGlobal("PI", Value::floating(3.141592653589793));
    app.vm.setGlobal("TWOPI", Value::floating(6.283185307179586));
    app.vm.setGlobal("PIBYTWO", Value::floating(1.5707963267948966));
    // One page is 16 cells of 4*SW. The camera page is 39.0365, so SW is that
    // width over 64. The ball copies this once, when it is created.
    app.vm.setGlobal("SW", Value::floating(39.0365 / 64.0));
    // World units per source pixel. One 1280-wide frame covers the 39-unit page.
    app.vm.setGlobal("PX2SW", Value::floating(39.0365 / 1280.0));
    // Script gravity is scaled by this. Zero makes a jump rise and never come down.
    app.vm.setGlobal("BACK_CONVERSION", Value::floating(0.008));
    int collisionAll = 0;
    auto collisionBit = [&](const char* name, int bit) {
        app.vm.setGlobal(name, Value::integer(bit));
        collisionAll |= bit;
    };
    collisionBit("PLAYER_COLLISION_CATEGORY", 1 << 0);
    collisionBit("PLAYERSENSOR_COLLISION_CATEGORY", 1 << 1);
    collisionBit("GROUND_COLLISION_CATEGORY", 1 << 2);
    collisionBit("STRUCTURE_COLLISION_CATEGORY", 1 << 3);
    collisionBit("CREATURE_COLLISION_CATEGORY", 1 << 4);
    collisionBit("DANGER_COLLISION_CATEGORY", 1 << 5);
    collisionBit("BOULDER_COLLISION_CATEGORY", 1 << 6);
    collisionBit("BULLET_COLLISION_CATEGORY", 1 << 7);
    collisionBit("SCREENWALL_COLLISION_CATEGORY", 1 << 8);
    collisionBit("LINE_COLLISION_CATEGORY", 1 << 9);
    collisionBit("INTERACTIVE_COLLISION_CATEGORY", 1 << 10);
    collisionBit("VISUAL_COLLISION_CATEGORY", 1 << 11);
    collisionBit("MOVING_ENTITY_COLLISION_CATEGORY", 1 << 12);
    app.vm.setGlobal("ALL_COLLISION_CATEGORIES", Value::integer(collisionAll));
    app.vm.setGlobal("SH", Value::floating(1));
    // GroundBase.isHangable is style == NORMAL. Tutorial style 0 is the light sticky
    // ground, 1 is the dark ground you cannot climb, 2 is the red ground.
    app.vm.setGlobal("NORMAL_GROUNDSTYLEID", Value::integer(0));
    app.vm.setGlobal("NOCLIMB_GROUNDSTYLEID", Value::integer(1));
    app.vm.setGlobal("FIRE_GROUNDSTYLEID", Value::integer(2));
    app.vm.setGlobal("DANGER_GROUNDSTYLEID", Value::integer(3));
    app.vm.setGlobal("ICE_GROUNDSTYLEID", Value::integer(4));
    app.vm.setGlobal("MUD_GROUNDSTYLEID", Value::integer(5));
    app.vm.setGlobal("BOUNCY_GROUNDSTYLEID", Value::integer(6));

    auto sys = makeNative("function");
    sys->call = [](VM&, const Value&, const std::vector<Value>& a) {
        if (a.empty() || a[0].type != Value::Type::Str) return Value::string("");
        std::string text = a[0].str;
        auto replace = [&](const char* token, const char* with) {
            std::string from = token;
            for (size_t at = 0; (at = text.find(from, at)) != std::string::npos;) {
                text.replace(at, from.size(), with);
                at += std::strlen(with);
            }
        };
        replace("{ACCEPT}", "Enter");
        replace("{CROSS}", "Enter");
        replace("{CANCEL}", "Esc");
        replace("{JUMP}", "X");
        replace("{LS}", "arrows or the left stick");
        replace("{RSX}", "the right stick or J and L");
        replace("{RSY}", "the right stick or I and K");
        return Value::string(text);
    };
    app.vm.setGlobal("_", Value::makeNative(sys));

    app.vm.setGlobal("typeName", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM&, const Value&, const std::vector<Value>& a) {
            return Value::string(a.empty() ? "null" : a[0].typeName());
        };
        return n;
    }()));
    app.vm.setGlobal("tableCount", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM&, const Value&, const std::vector<Value>& a) {
            if (a.empty() || a[0].type != Value::Type::Table || !a[0].table) return Value::integer(0);
            return Value::integer((int)a[0].table->entries.size());
        };
        return n;
    }()));
    app.vm.setGlobal("vector2D", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM&, const Value&, const std::vector<Value>& a) {
            if (a.size() == 1 && a[0].type == Value::Type::Native && a[0].native && a[0].native->typeName == "vector" && a[0].native->payload) {
                auto v = std::static_pointer_cast<Vec2>(a[0].native->payload);
                return makeVec(v->x, v->y);
            }
            // vector2D(angle) is a unit direction. The player aura and the checkpoint head are built from it.
            if (a.size() == 1) {
                double ang = a[0].asNumber();
                return makeVec(std::cos(ang), std::sin(ang));
            }
            return makeVec(argN(a, 0), argN(a, 1));
        };
        return n;
    }()));
    app.vm.setGlobal("REALPOINT", app.vm.getGlobal("vector2D"));
    app.vm.setGlobal("SYSTEM_GetOSID", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM& vm, const Value&, const std::vector<Value>&) { return vm.getGlobal("OSID_PS3"); };
        return n;
    }()));
    app.vm.setGlobal("Localization_LocalizeFilename", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         return Value::string(resolveAssetPath(app, argS(a, 0)));
                     }));
    app.vm.setGlobal("SYSTEM_GetOSDescription", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM&, const Value&, const std::vector<Value>&) { return Value::string("PS3"); };
        return n;
    }()));
    app.vm.setGlobal("PHYSICSSHAPECOLLECTIONDEF", Value::makeNative([&] {
        auto n = makeNative("function");
        n->call = [](VM&, const Value&, const std::vector<Value>&) {
            auto def = std::make_shared<ShapeDef>();
            auto o = makeNative("ShapeDef");
            o->payload = def;
            o->methods["reset"] = [def](VM&, const Value&, const std::vector<Value>&) {
                def->items.clear();
                def->sensor = false;
                def->mass = 1;
                return Value::nul();
            };
            o->methods["addCircle"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                ShapeItem s;
                s.r = argN(a, 0);
                s.x = argN(a, 1);
                s.y = argN(a, 2);
                def->items.push_back(s);
                return Value::nul();
            };
            o->methods["addBox"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                ShapeItem s;
                s.box = true;
                s.w = argN(a, 0);
                s.h = argN(a, 1);
                s.x = argN(a, 2);
                s.y = argN(a, 3);
                s.rot = argN(a, 4);
                def->items.push_back(s);
                return Value::nul();
            };
            o->methods["addPolygon"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                ShapeItem s;
                if (!a.empty() && a[0].type == Value::Type::Table && a[0].table) {
                    int n = a.size() > 1 ? (int)a[1].asNumber() : (int)a[0].table->entries.size();
                    for (int i = 0; i < n; ++i) {
                        Value v = a[0].table->get(Value::integer(i));
                        if (v.type != Value::Type::Native || !v.native || v.native->typeName != "vector" || !v.native->payload) continue;
                        auto p = std::static_pointer_cast<Vec2>(v.native->payload);
                        s.poly.push_back((float)p->x);
                        s.poly.push_back((float)p->y);
                    }
                }
                if (s.poly.size() >= 6) def->items.push_back(std::move(s));
                return Value::nul();
            };
            o->methods["setIsSensor"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                def->sensor = argB(a, 0);
                return Value::nul();
            };
            o->methods["setMass"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                def->mass = argN(a, 0, 1);
                return Value::nul();
            };
            o->methods["setCollisionCategory"] = [def](VM&, const Value&, const std::vector<Value>& a) {
                def->category = argI(a, 0, 1);
                return Value::nul();
            };
            return Value::makeNative(o);
        };
        return n;
    }()));

    auto video = makeNative("Video");
    bindDraw(app, video, 0);
    video->methods["restartVideo"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        if (a.size() >= 2) {
            app.screenW = std::max(16, argI(a, 0, app.screenW));
            app.screenH = std::max(16, argI(a, 1, app.screenH));
        }
        return Value::nul();
    };
    video->methods["getScreenWidth"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::integer(app.screenW); };
    video->methods["getScreenHeight"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::integer(app.screenH); };
    video->methods["getAspectRatio"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::floating(app.screenH ? (double)app.screenW / app.screenH : 1);
    };
    video->methods["getFPS"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(60); };
    video->methods["setCameraPos"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->camX = argN(a, 0);
        app.detail->camY = argN(a, 1);
        if (a.size() > 2) app.detail->camZ = argN(a, 2);
        return Value::nul();
    };
    video->methods["getCameraPosX"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::floating(app.detail->camX); };
    video->methods["getCameraPosY"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::floating(app.detail->camY); };
    video->methods["getCameraPosZ"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::floating(app.detail->camZ); };
    video->methods["setCameraRotation"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    video->methods["getCameraRotationAngle"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(0); };
    video->methods["getCameraRotationX"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(0); };
    video->methods["getCameraRotationY"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(0); };
    video->methods["getCameraRotationZ"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(0); };
    video->methods["loadTexture"] = [&app](VM&, const Value&, const std::vector<Value>& a) { return loadTexturePath(app, argS(a, 0)); };
    video->methods["getTexture"] = video->methods["loadTexture"];
    video->methods["unloadTexture"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    video->methods["unloadTextureByHandle"] = video->methods["unloadTexture"];
    video->methods["createDrawList"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        int idx = (int)app.detail->lists.size();
        app.detail->lists.push_back(DList{});
        auto n = makeNative("DrawList");
        n->tag = idx;
        bindDraw(app, n, idx);
        return Value::makeNative(n);
    };
    video->methods["createDynamicDrawList"] = video->methods["createDrawList"];
    video->methods["setNormalFont"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        if (app.detail->font.glyphs.empty()) loadFont(app, "courierFont.json");
        return Value::nul();
    };
    video->methods["setHeavyFont"] = video->methods["setNormalFont"];
    video->methods["setFont"] = video->methods["setNormalFont"];
    video->methods["loadAnimation"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 0);
        // The console build draws the PS3_Platformer copies. Those frames are twice the Platformer size.
        if (path.rfind("Platformer/", 0) == 0) {
            std::string ps3 = "PS3_Platformer/" + path.substr(std::string("Platformer/").size());
            if (app.vfs.exists(ps3)) path = ps3;
        }
        if (!app.vfs.exists(path)) path = resolveAssetPath(app, argS(a, 0));
        auto bytes = app.vfs.read(path);
        Anim anim;
        anim.path = path;
        indexedDefaultPalette(anim.pal);
        if (bytes) {
            FsaFile file = parseFsa(bytes->data(), bytes->size());
            for (auto& fr : file.frames) {
                int handle = uploadRgba(app, fr.rgba, fr.width, fr.height);
                anim.frames.push_back(handle);
                anim.index.push_back(fr.index);
                anim.frameW.push_back(fr.width);
                anim.frameH.push_back(fr.height);
                if (!fr.index.empty()) anim.indexed = true;
                if (fr.width > 1) anim.srcW = spriteDisplayW(fr.width);
                if (fr.height > 1) anim.srcH = spriteDisplayH(fr.height);
            }
        } else app.vm.logOnce("missing animation " + path);
        int id = (int)app.detail->anims.size();
        app.detail->anims.push_back(std::move(anim));
        auto n = makeNative("animation");
        n->tag = id;
        n->methods["getFrameCount"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            return Value::integer((int)app.detail->anims[id].frames.size());
        };
        n->methods["getSourcePixelWidth"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            return Value::integer(app.detail->anims[id].srcW);
        };
        n->methods["getSourcePixelHeight"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            return Value::integer(app.detail->anims[id].srcH);
        };
        n->methods["getTexture"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            auto& an = app.detail->anims[id];
            int handle = an.frames.empty() ? 0 : an.frames[an.cur % an.frames.size()];
            return makeTexture(app, handle, 0, 0);
        };
        n->methods["play"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            app.detail->anims[id].playing = true;
            return Value::nul();
        };
        n->methods["playOnce"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            app.detail->anims[id].playing = true;
            app.detail->anims[id].once = true;
            app.detail->anims[id].cur = 0;
            return Value::nul();
        };
        n->methods["playOnceHide"] = n->methods["playOnce"];
        n->methods["isPlaying"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            return Value::boolean(app.detail->anims[id].playing);
        };
        n->methods["stop"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            app.detail->anims[id].playing = false;
            return Value::nul();
        };
        n->methods["pause"] = n->methods["stop"];
        n->methods["finishLoad"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
        n->methods["isDone"] = [&app, id](VM&, const Value&, const std::vector<Value>&) {
            auto& an = app.detail->anims[id];
            bool done = !an.playing && (an.frames.size() < 2 || an.cur + 1 >= (int)an.frames.size());
            return Value::boolean(done);
        };
        n->methods["setPlayTime"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
        return Value::makeNative(n);
    };
    video->methods["setTexturePaletteColour"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        if (a.size() < 2) return Value::nul();
        Anim* anim = animFromArg(app, a[0]);
        if (!anim) return Value::nul();
        int index = argI(a, 1);
        float r = (float)argN(a, 2, 1);
        float g = (float)argN(a, 3, 1);
        float b = (float)argN(a, 4, 1);
        float alpha = (float)argN(a, 5, 1);
        paintPaletteIndex(app, *anim, index, r, g, b, alpha);
        return Value::nul();
    };
    video->methods["createPalette"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(1); };
    video->methods["takeScreenShot"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); };
    video->methods["getTextureMemFree"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(64 * 1024 * 1024); };
    video->methods["debug_clearWorldMarkers"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    video->methods["setIsShowingFPS"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    video->methods["isShowingFPS"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(false); };
    video->methods["setIsShouldDrawEntities"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->drawEntities = a.empty() ? true : argB(a, 0);
        return Value::nul();
    };
    video->methods["setScreenViewScale"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->viewScale = argN(a, 0, 1);
        return Value::nul();
    };
    video->methods["getScreenViewScale"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::floating(app.detail->viewScale);
    };
    app.vm.setGlobal("Video", Value::makeNative(video));

    auto audio = makeNative("Audio");
    audio->methods["loadSound"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 0);
        if (!app.detail->sounds.count(path)) {
            auto bytes = app.vfs.read(path);
            if (!bytes) {
                app.vm.logOnce("missing sound " + path);
                return Value::boolean(false);
            }
            app.detail->sounds[path] = app.audio.decode(bytes->data(), bytes->size());
        }
        return Value::boolean(!app.detail->sounds[path].mono.empty());
    };
    audio->methods["playSound"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 0);
        if (!app.detail->sounds.count(path)) {
            auto bytes = app.vfs.read(path);
            if (bytes) app.detail->sounds[path] = app.audio.decode(bytes->data(), bytes->size());
        }
        auto it = app.detail->sounds.find(path);
        if (it == app.detail->sounds.end()) return Value::integer(0);
        // Scripts pass note 0 for an unpitched effect. MIDI 0 is five octaves
        // below C4, which turns a one-second glass break into a long rumble.
        double note = a.size() > 1 ? argN(a, 1, 60) : 60;
        float pan = 0.f;
        float vol = 1.f;
        if (a.size() >= 5) {
            pan = (float)argN(a, 3, 0);
            vol = (float)argN(a, 4, 1);
        } else if (a.size() == 3) {
            vol = (float)argN(a, 2, 1);
        } else if (a.size() >= 4) {
            pan = (float)argN(a, 3, 0);
        }
        if (note <= 0.0) note = 60.0;
        int voice = app.audio.play(it->second, note, vol, pan);
        if (app.detail->soundsPlayed < 8) {
            hostNote(app, "playSound " + path + " note " + std::to_string(note));
            app.detail->soundsPlayed++;
        }
        return Value::integer(voice);
    };
    audio->methods["playSoundSlicker"] = audio->methods["playSound"];
    audio->methods["playSoundWithMixer"] = audio->methods["playSound"];
    audio->methods["spawnSoundSlicker"] = audio->methods["playSound"];
    audio->methods["setVoiceVolume"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setVolume(argI(a, 0), (float)argN(a, 1, 1));
        return Value::nul();
    };
    audio->methods["setVoicePan"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setPan(argI(a, 0), (float)argN(a, 1, 0));
        return Value::nul();
    };
    audio->methods["setVoicePitchBend"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setPitch(argI(a, 0), argN(a, 1, 60));
        return Value::nul();
    };
    audio->methods["setVoicePause"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setPaused(argI(a, 0), argB(a, 1));
        return Value::nul();
    };
    audio->methods["setVoiceLoop"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setLoop(argI(a, 0), argB(a, 1));
        return Value::nul();
    };
    audio->methods["stopVoice"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.stop(argI(a, 0));
        return Value::nul();
    };
    audio->methods["stopSound"] = audio->methods["stopVoice"];
    audio->methods["stopAllVoices"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        app.audio.stopAll();
        return Value::nul();
    };
    audio->methods["hack_setEnabled"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    audio->methods["setMasterVolume"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.audio.setMaster((float)argN(a, 0, 1));
        return Value::nul();
    };
    audio->methods["getMasterVolume"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::floating(app.audio.master()); };
    audio->methods["createEffectChain"] = [](VM&, const Value&, const std::vector<Value>&) { return makeStubCall("EffectChain"); };
    audio->methods["getMasterEffectChain"] = audio->methods["createEffectChain"];
    audio->methods["freeEffectChain"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    audio->methods["unloadSound"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->sounds.erase(argS(a, 0));
        return Value::nul();
    };
    audio->methods["isVoiceValid"] = [](VM&, const Value&, const std::vector<Value>& a) { return Value::boolean(argI(a, 0) != 0); };
    audio->methods["getSoundLength"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(0); };
    app.vm.setGlobal("Audio", Value::makeNative(audio));

    auto physics = makeNative("Physics");
    physics->methods["isShapeSensor"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        int shape = argI(a, 0);
        for (auto& e : app.detail->entities) {
            if (!e.second) continue;
            for (auto& b : e.second->bodies)
                for (auto& s : b.shapes)
                    if (s.id == shape) return Value::boolean(b.sensor);
        }
        return Value::boolean(false);
    };
    auto bodyById = [&app](int id) {
        for (auto& e : app.detail->entities) {
            if (!e.second) continue;
            for (auto& b : e.second->bodies)
                if (b.id == id) return makeBodyNative(app, e.second, b.id);
        }
        return Value::nul();
    };
    auto bodyByShape = [&app](int shape) {
        for (auto& e : app.detail->entities) {
            if (!e.second) continue;
            for (auto& b : e.second->bodies)
                for (auto& s : b.shapes)
                    if (s.id == shape) return makeBodyNative(app, e.second, b.id);
        }
        return Value::nul();
    };
    physics->methods["getBodyFromShapeID"] = [bodyByShape](VM&, const Value&, const std::vector<Value>& a) { return bodyByShape(argI(a, 0)); };
    physics->methods["getEntityFromShapeID"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        int shape = argI(a, 0);
        for (auto& e : app.detail->entities) {
            if (!e.second) continue;
            for (auto& b : e.second->bodies)
                for (auto& s : b.shapes)
                    if (s.id == shape) return entityValue(app, e.second->id);
        }
        return Value::nul();
    };
    physics->methods["raycastOne"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        auto vecOf = [](const Value& v, double& x, double& y) {
            if (v.type != Value::Type::Native || !v.native || !v.native->payload || v.native->typeName != "vector") return false;
            auto p = std::static_pointer_cast<Vec2>(v.native->payload);
            x = p->x;
            y = p->y;
            return true;
        };
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (a.size() < 2 || !vecOf(a[0], x0, y0) || !vecOf(a[1], x1, y1)) return Value::boolean(false);
        double dx = x1 - x0, dy = y1 - y0;
        int mask = -1;
        if (a.size() > 7 && !a[7].isNull()) mask = a[7].asInt();
        double bestT = 2;
        int bestEnt = 0;
        double bnx = 0, bny = 1;
        auto consider = [&](double t, int ent, double nx, double ny) {
            if (t <= 1e-4 || t > 1 || t >= bestT) return;
            bestT = t;
            bestEnt = ent;
            bnx = nx;
            bny = ny;
        };
        for (auto& [id, ent] : app.detail->entities) {
            if (!ent || !ent->alive) continue;
            for (auto& b : ent->bodies) {
                if (b.sensor) continue;
                if (mask != -1 && b.category >= 0 && (b.category & mask) == 0) continue;
                double bc = std::cos(b.ang), bs = std::sin(b.ang);
                for (auto& s : b.shapes) {
                    std::vector<std::pair<double, double>> v;
                    if (s.poly.size() >= 6) {
                        for (size_t i = 0; i + 1 < s.poly.size(); i += 2) {
                            double lx = s.poly[i], ly = s.poly[i + 1];
                            v.push_back({b.x + lx * bc - ly * bs, b.y + lx * bs + ly * bc});
                        }
                    } else if (s.w > 0.01 && s.h > 0.01) {
                        double hw = s.w * 0.5, hh = s.h * 0.5;
                        double lx[4] = {-hw, hw, hw, -hw};
                        double ly[4] = {-hh, -hh, hh, hh};
                        for (int i = 0; i < 4; ++i) {
                            double ox = s.x + lx[i], oy = s.y + ly[i];
                            v.push_back({b.x + ox * bc - oy * bs, b.y + ox * bs + oy * bc});
                        }
                    }
                    if (v.size() >= 3) {
                        for (size_t i = 0; i < v.size(); ++i) {
                            double ax = v[i].first, ay = v[i].second;
                            auto n = v[(i + 1) % v.size()];
                            double ex = n.first - ax, ey = n.second - ay;
                            double den = dx * ey - dy * ex;
                            if (std::fabs(den) < 1e-9) continue;
                            double rx = ax - x0, ry = ay - y0;
                            double t = (rx * ey - ry * ex) / den;
                            double u = (rx * dy - ry * dx) / den;
                            if (u < 0 || u > 1) continue;
                            double elen = std::hypot(ex, ey);
                            if (elen < 1e-8) continue;
                            double nx = ey / elen, ny = -ex / elen;
                            if (dx * nx + dy * ny >= 0) continue;
                            consider(t, id, nx, ny);
                        }
                    } else if (s.r > 0.01) {
                        double wx = b.x + s.x * bc - s.y * bs;
                        double wy = b.y + s.x * bs + s.y * bc;
                        double fx = x0 - wx, fy = y0 - wy;
                        double aa = dx * dx + dy * dy;
                        if (aa < 1e-12) continue;
                        double bq = 2 * (fx * dx + fy * dy);
                        double cc = fx * fx + fy * fy - s.r * s.r;
                        double disc = bq * bq - 4 * aa * cc;
                        if (disc < 0) continue;
                        double sd = std::sqrt(disc);
                        double t = (-bq - sd) / (2 * aa);
                        if (t <= 1e-4) t = (-bq + sd) / (2 * aa);
                        double hx = x0 + dx * t - wx, hy = y0 + dy * t - wy;
                        double hl = std::hypot(hx, hy);
                        consider(t, id, hl > 1e-6 ? hx / hl : 0, hl > 1e-6 ? hy / hl : 1);
                    }
                }
            }
        }
        if (bestT > 1 || !bestEnt) return Value::boolean(false);
        if (a.size() > 4 && a[4].type == Value::Type::Table && a[4].table) {
            auto it = app.detail->entityValues.find(bestEnt);
            a[4].table->set(Value::string("entity"), it == app.detail->entityValues.end() ? Value::nul() : it->second);
            a[4].table->set(Value::string("lambda"), Value::floating(bestT));
            a[4].table->set(Value::string("normal"), makeVec(bnx, bny));
            a[4].table->set(Value::string("pos"), makeVec(x0 + dx * bestT, y0 + dy * bestT));
        }
        return Value::boolean(true);
    };
    app.vm.setGlobal("Physics", Value::makeNative(physics));
    app.vm.setGlobal("PHYSICSBODY_GetBodyByID", nativeFn([bodyById](VM&, const Value&, const std::vector<Value>& a) { return bodyById(argI(a, 0)); }));

    auto input = makeNative("Input");
    input->methods["isKeyPressed"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        if (!app.detail->inputEnabled) return Value::boolean(false);
        return Value::boolean(keyDown(app, argI(a, 0)));
    };
    input->methods["isControllerPresent"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); };
    input->methods["getJoystickAxis"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        int axis = argI(a, 1);
        float v = 0;
        if (axis == 0) v = app.detail->padX;
        else if (axis == 1) v = app.detail->padY;
        else if (axis == 2) v = app.detail->padRX;
        else if (axis == 3) v = app.detail->padRY;
        if (axis == 0) {
            if (keyDown(app, keyOf(app, "JOYSTICK0_LEFT")) || keyDown(app, keyOf(app, "KEYBOARD_LEFT")) || keyDown(app, keyOf(app, "KEYBOARD_A")))
                v -= 1;
            if (keyDown(app, keyOf(app, "JOYSTICK0_RIGHT")) || keyDown(app, keyOf(app, "KEYBOARD_RIGHT")) || keyDown(app, keyOf(app, "KEYBOARD_D")))
                v += 1;
        } else if (axis == 1) {
            if (keyDown(app, keyOf(app, "JOYSTICK0_DOWN")) || keyDown(app, keyOf(app, "KEYBOARD_DOWN")) || keyDown(app, keyOf(app, "KEYBOARD_S")))
                v -= 1;
            if (keyDown(app, keyOf(app, "JOYSTICK0_UP")) || keyDown(app, keyOf(app, "KEYBOARD_UP")) || keyDown(app, keyOf(app, "KEYBOARD_W")))
                v += 1;
        } else if (axis == 2) {
            if (keyDown(app, keyOf(app, "JOYSTICK0_RS_LEFT"))) v -= 1;
            if (keyDown(app, keyOf(app, "JOYSTICK0_RS_RIGHT"))) v += 1;
        } else if (axis == 3) {
            if (keyDown(app, keyOf(app, "JOYSTICK0_RS_DOWN"))) v -= 1;
            if (keyDown(app, keyOf(app, "JOYSTICK0_RS_UP"))) v += 1;
        }
        return Value::floating(std::max(-1.f, std::min(1.f, v)));
    };
    input->methods["getFrontTouchCount"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); };
    input->methods["getBackTouchCount"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); };
    input->methods["getMousePos"] = [](VM&, const Value&, const std::vector<Value>&) { return makeVec(0, 0); };
    input->methods["getMousePosVec"] = input->methods["getMousePos"];
    input->methods["isAltPressed"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(keyDown(app, keyOf(app, "KEYBOARD_LEFTALT")));
    };
    input->methods["isShiftPressed"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(keyDown(app, keyOf(app, "KEYBOARD_LEFTSHIFT")) || keyDown(app, keyOf(app, "KEYBOARD_RIGHTSHIFT")));
    };
    input->methods["isControlPressed"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(keyDown(app, keyOf(app, "KEYBOARD_LEFTCONTROL")));
    };
    app.vm.setGlobal("Input", Value::makeNative(input));

    auto gs = makeNative("GameSystem");
    gs->methods["trace"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string line;
        for (auto& v : a) line += vm.stringify(v);
        hostNote(app, line);
        return Value::nul();
    };
    gs->methods["check"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        if (a.empty() || !a[0].truthy()) {
            std::string msg = a.size() > 1 ? vm.stringify(a[1]) : "check failed";
            hostNote(app, msg);
        }
        return Value::nul();
    };
    gs->methods["getCurrentTick"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::integer(app.frame); };
    gs->methods["getMSSincePlayStart"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::floating(app.detail->simMs); };
    gs->methods["getMSAlive"] = gs->methods["getMSSincePlayStart"];
    gs->methods["getUpdateInterval"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::floating(1000.0 / 60.0); };
    gs->methods["isPaused"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(app.detail->paused); };
    gs->methods["resetSimulationTimer"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        app.detail->simMs = 0;
        return Value::nul();
    };
    gs->methods["resetPlayTimer"] = gs->methods["resetSimulationTimer"];
    gs->methods["setIsInputEnabled"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->inputEnabled = argB(a, 0, true);
        return Value::nul();
    };
    gs->methods["setIsLoading"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    gs->methods["setAsPauseProcess"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        app.detail->modal = argB(a, 0);
        return Value::nul();
    };
    gs->methods["setIsBeingNice"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    gs->methods["isBeingNice"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(false); };
    gs->methods["openConsole"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    gs->methods["getRandomReal"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        double lo = argN(a, 0), hi = argN(a, 1, 1);
        std::uniform_real_distribution<double> dist(lo, hi);
        return Value::floating(dist(app.detail->rng));
    };
    gs->methods["getRandomInteger"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        int lo = argI(a, 0), hi = argI(a, 1, lo);
        if (hi < lo) std::swap(lo, hi);
        std::uniform_int_distribution<int> dist(lo, hi);
        return Value::integer(dist(app.detail->rng));
    };
    gs->methods["getRandomBoolean"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(app.detail->rng() & 1);
    };
    gs->methods["getRandomSign"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::integer(app.detail->rng() & 1 ? 1 : -1);
    };
    gs->methods["getRandomAngle"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        std::uniform_real_distribution<double> dist(0, 6.283185307179586);
        return Value::floating(dist(app.detail->rng));
    };
    gs->methods["getRandomDir"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        std::uniform_real_distribution<double> dist(0, 6.283185307179586);
        double ang = dist(app.detail->rng);
        return makeVec(std::cos(ang), std::sin(ang));
    };
    gs->methods["getRandomSignAndReal"] = gs->methods["getRandomReal"];
    gs->methods["isAutoLoadLevel"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::boolean(!app.autoLevel.empty());
    };
    gs->methods["getAutoLoadMode"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return app.autoMode.empty() ? Value::nul() : Value::string(app.autoMode);
    };
    gs->methods["getAutoLoadLevel"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return app.autoLevel.empty() ? Value::nul() : Value::string(app.autoLevel);
    };
    gs->methods["getAutoLoadPath"] = [&app](VM&, const Value&, const std::vector<Value>&) { return Value::string(app.autoPath); };
    gs->methods["getAutoLoadArea"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); };
    gs->methods["startNewProcessList"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        return startProcess(app, argS(a, 0), true);
    };
    gs->methods["runProcess"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        return startProcess(app, argS(a, 0), false);
    };
    gs->methods["getProcess"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        if (!a.empty() && (a[0].type == Value::Type::Int || a[0].type == Value::Type::Float)) {
            int id = (int)a[0].asNumber();
            if (id != 0) {
                auto match = [&](const Value& p) {
                    return p.type == Value::Type::Table && p.table && (int)p.table->get(Value::string("_hostProcId")).asNumber() == id;
                };
                for (auto& p : app.detail->stack)
                    if (match(p)) return p;
                for (auto& kv : app.detail->processes)
                    if (match(kv.second)) return kv.second;
            }
            return Value::nul();
        }
        auto it = app.detail->processes.find(argS(a, 0));
        return it == app.detail->processes.end() ? Value::nul() : it->second;
    };
    gs->methods["getProcessCount"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        return Value::integer((int)app.detail->stack.size());
    };
    gs->methods["getProcessByIndex"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        int i = (int)argN(a, 0);
        if (i < 0 || i >= (int)app.detail->stack.size()) return Value::nul();
        return app.detail->stack[i];
    };
    gs->methods["getEntityUpdateProcess"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        auto it = app.detail->processes.find("Platformer_Main");
        if (it != app.detail->processes.end()) return it->second;
        return app.detail->stack.empty() ? Value::nul() : app.detail->stack.front();
    };
    gs->methods["isProcessRunning"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        return Value::boolean(app.detail->processes.count(argS(a, 0)) != 0);
    };
    gs->methods["setALevelLoaded"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    gs->methods["isShouldUpdateEntities"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::boolean(true); };
    gs->methods["setIsShouldUpdateEntities"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    app.vm.setGlobal("GameSystem", Value::makeNative(gs));

    auto em = makeNative("EntityManager");
    em->methods["createEntity"] = [&app](VM&, const Value&, const std::vector<Value>& a) { return createEntity(app, argS(a, 0)); };
    em->methods["createEntityAsPlayer"] = em->methods["createEntity"];
    em->methods["getNumEntities"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        int n = 0;
        for (auto& e : app.detail->entities)
            if (e.second->alive) ++n;
        return Value::integer(n);
    };
    em->methods["getAllEntities"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        std::string filter;
        if (!a.empty() && a[0].type == Value::Type::Str) filter = a[0].str;
        std::vector<int> ids;
        for (auto& e : app.detail->entities) {
            if (!e.second->alive) continue;
            if (!filter.empty() && e.second->type != filter) continue;
            ids.push_back(e.first);
        }
        return makeIterator(app, ids);
    };
    em->methods["getAllPlayerEntities"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        std::vector<int> ids;
        for (auto& e : app.detail->entities) {
            if (!e.second->alive) continue;
            const std::string& t = e.second->type;
            if (t == "Platformer_Player" || (t.size() > 7 && t.ends_with("_Player"))) ids.push_back(e.first);
        }
        return makeIterator(app, ids);
    };
    em->methods["getAllPlayerEntitiesRandomly"] = em->methods["getAllPlayerEntities"];
    em->methods["getNumPlayers"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        int n = 0;
        for (auto& e : app.detail->entities) {
            if (!e.second->alive) continue;
            if (e.second->type == "Platformer_Player") ++n;
        }
        return Value::integer(n);
    };
    em->methods["getRandomEntity"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string filter = argS(a, 0);
        std::vector<int> ids;
        for (auto& e : app.detail->entities) {
            if (!e.second->alive) continue;
            if (!filter.empty() && e.second->type != filter) continue;
            ids.push_back(e.first);
        }
        if (ids.empty()) return Value::nul();
        std::uniform_int_distribution<size_t> dist(0, ids.size() - 1);
        return entityValue(app, ids[dist(app.detail->rng)]);
    };
    em->methods["getRandomPlayer"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        for (auto& e : app.detail->entities)
            if (e.second->alive && e.second->type == "Platformer_Player") return entityValue(app, e.first);
        return Value::nul();
    };
    auto overlaps = [](const EntityRec& e, double left, double bottom, double right, double top) {
        if (e.bodies.empty()) return false;
        for (auto& b : e.bodies) {
            double rad = 0;
            for (auto& s : b.shapes) rad = std::max(rad, std::max(s.r, std::max(std::fabs(s.w), std::fabs(s.h)) * 0.5));
            if (b.x + rad >= left && b.x - rad <= right && b.y + rad >= bottom && b.y - rad <= top) return true;
        }
        return false;
    };
    em->methods["getEntitiesNear"] = [&app, overlaps](VM&, const Value&, const std::vector<Value>& a) {
        double x = argN(a, 0), y = argN(a, 1), hx = argN(a, 2), hy = argN(a, 3);
        std::vector<int> ids;
        for (auto& e : app.detail->entities)
            if (e.second->alive && overlaps(*e.second, x - hx, y - hy, x + hx, y + hy)) ids.push_back(e.first);
        return makeIterator(app, ids);
    };
    em->methods["getEntitiesRoughlyWithin"] = [&app, overlaps](VM&, const Value&, const std::vector<Value>& a) {
        std::vector<int> ids;
        for (auto& e : app.detail->entities)
            if (e.second->alive && overlaps(*e.second, argN(a, 0), argN(a, 1), argN(a, 2), argN(a, 3))) ids.push_back(e.first);
        return makeIterator(app, ids);
    };
    em->methods["getEntity"] = [&app](VM&, const Value&, const std::vector<Value>& a) { return entityValue(app, argI(a, 0)); };
    em->methods["getEntityFromUID"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        if (a.empty() || a[0].isNull()) return Value::nul();
        double uid = a[0].asNumber();
        for (auto& e : app.detail->entities) {
            if (e.second->behavior.type != Value::Type::Table || !e.second->behavior.table) continue;
            Value cd = e.second->behavior.table->get(Value::string("configureData"));
            if (cd.type != Value::Type::Table || !cd.table) continue;
            Value id = cd.table->get(Value::string("uid"));
            if (!id.isNull() && id.asNumber() == uid) return entityValue(app, e.first);
        }
        return Value::nul();
    };
    em->methods["isEntityIDValid"] = [&app](VM&, const Value&, const std::vector<Value>& a) {
        auto it = app.detail->entities.find(argI(a, 0));
        return Value::boolean(it != app.detail->entities.end() && it->second->alive);
    };
    em->methods["deleteAllEntities"] = [&app](VM&, const Value&, const std::vector<Value>&) {
        app.detail->entities.clear();
        app.detail->entityValues.clear();
        return Value::nul();
    };
    em->methods["flush"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    em->methods["getDummyEntity"] = [&app](VM&, const Value&, const std::vector<Value>&) { return createEntity(app, "DummyEntity"); };
    app.vm.setGlobal("EntityManager", Value::makeNative(em));

    auto gms = makeNative("GameMonkeyScript");
    gms->methods["loadScript"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 0);
        auto text = app.vfs.readText(path);
        if (!text) {
            vm.logOnce("ERROR: Could not load script " + path);
            return Value::boolean(false);
        }
        bool ok = vm.execute(*text, path);
        return Value::boolean(ok);
    };
    gms->methods["loadTableFromXMLFile"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        auto text = app.vfs.readText(argS(a, 0));
        if (!text) {
            vm.logOnce("missing xml " + argS(a, 0));
            return Value::makeTable(makeTable());
        }
        return parseXml(*text);
    };
    gms->methods["loadTableFromCompressedXMLFile"] = gms->methods["loadTableFromXMLFile"];
    gms->methods["loadTableFromJsonFile"] = [&app](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string path = argS(a, 0);
        std::optional<std::string> text;
        std::ifstream in("saves/" + path);
        if (in) text = std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        else text = app.vfs.readText(path);
        if (!text) return Value::makeTable(makeTable());
        size_t i = 0;
        return parseJson(vm, *text, i);
    };
    gms->methods["loadTableFromCompressedJsonFile"] = gms->methods["loadTableFromJsonFile"];
    gms->methods["saveTableToJsonSaveRequest"] = [](VM& vm, const Value&, const std::vector<Value>& a) {
        std::string name = "save.json";
        Value table = Value::nul();
        for (auto& v : a) {
            if (v.type == Value::Type::Str) name = v.str;
            if (v.type == Value::Type::Table) table = v;
        }
        for (char& c : name)
            if (c == '/' || c == '\\') c = '_';
        std::filesystem::create_directories("saves");
        std::ofstream out("saves/" + name);
        if (!out) return Value::boolean(false);
        std::unordered_set<const Table*> stack;
        writeJson(out, table, stack);
        vm.logOnce("saved " + name);
        return Value::boolean(true);
    };
    gms->methods["saveTableToCompressedJsonSaveRequest"] = gms->methods["saveTableToJsonSaveRequest"];
    gms->methods["getNumObjectsInGC"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::integer(0); };
    gms->methods["traceInfo"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::string(""); };
    gms->methods["setIsCheckingInfiniteLoop"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    gms->methods["clean"] = [](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); };
    app.vm.setGlobal("tableDuplicate", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         if (a.empty()) return Value::nul();
                         std::unordered_map<const Table*, Value> seen;
                         return duplicateValue(a[0], seen);
                     }));
    app.vm.setGlobal("GameMonkeyScript", Value::makeNative(gms));

    {
        const int semi[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
        const char* name[] = {"C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B"};
        for (int oct = 0; oct <= 8; ++oct) {
            for (int i = 0; i < 12; ++i) {
                int midi = (oct + 1) * 12 + semi[i];
                app.vm.setGlobal(std::string(name[i]) + std::to_string(oct), Value::integer(midi));
            }
        }
    }
    app.vm.missingMember = [&app](VM&, const Value& obj, const std::string& name) -> Value {
        if (name == "setupDrawList" || name == "setupStaticDrawList") {
            bool capture = name == "setupStaticDrawList";
            auto fn = makeNative("function");
            fn->call = [&app, capture](VM&, const Value&, const std::vector<Value>&) { return makeDrawList(app, capture); };
            return Value::makeNative(fn);
        }
        if (name == "setIsStaticDraw") {
            auto fn = makeNative("function");
            fn->call = [](VM& vm, const Value& self, const std::vector<Value>& a) {
                vm.memberSet(self, "_isStaticDraw", Value::boolean(a.empty() ? true : a[0].truthy()));
                return Value::nul();
            };
            return Value::makeNative(fn);
        }
        if (name == "isStaticDraw") {
            auto fn = makeNative("function");
            fn->call = [](VM& vm, const Value& self, const std::vector<Value>&) {
                return Value::boolean(vm.memberGet(self, "_isStaticDraw").truthy());
            };
            return Value::makeNative(fn);
        }
        if (name == "setIsSauceBase") {
            auto fn = makeNative("function");
            fn->call = [](VM& vm, const Value& self, const std::vector<Value>& a) {
                vm.memberSet(self, "_isSauceBase", Value::boolean(a.empty() ? true : a[0].truthy()));
                return Value::nul();
            };
            return Value::makeNative(fn);
        }
        if (name == "isSauceBase") {
            auto fn = makeNative("function");
            fn->call = [](VM& vm, const Value& self, const std::vector<Value>&) {
                return Value::boolean(vm.memberGet(self, "_isSauceBase").truthy());
            };
            return Value::makeNative(fn);
        }
        if (name == "redrawSauceBase") {
            auto fn = makeNative("function");
            fn->call = [&app](VM&, const Value& self, const std::vector<Value>&) {
                redrawSauceBase(app, self);
                return Value::nul();
            };
            return Value::makeNative(fn);
        }
        return Value::nul();
    };
    auto applyScheme = [&app](const Value& target, const std::string& fillName, const std::string& outName) {
        Anim* anim = animFromArg(app, target);
        if (!anim) return;
        float fr = 1, fg = 1, fb = 1, orr = 0.1f, og = 0.1f, ob = 0.12f;
        colourOf(app, fillName, fr, fg, fb);
        colourOf(app, outName, orr, og, ob);
        schemePalette(anim->pal, fr, fg, fb, orr, og, ob);
        if (anim->indexed) recolorAnim(app, *anim);
    };
    app.vm.setGlobal("COLOURSCHEME_SetAnimationPaletteColour", nativeFn([&app, applyScheme](VM&, const Value&, const std::vector<Value>& a) {
                         if (a.size() < 3) return Value::nul();
                         applyScheme(a[0], argS(a, 2), argS(a, 1));
                         return Value::nul();
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetGeneratedPaletteColour", nativeFn([&app, applyScheme](VM&, const Value&, const std::vector<Value>& a) {
                         if (a.size() < 3) return Value::nul();
                         applyScheme(a[0], argS(a, 1), argS(a, 2));
                         return Value::nul();
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetTexturePaletteColour", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         Anim* anim = a.empty() ? nullptr : animFromArg(app, a[0]);
                         if (!anim || a.size() < 3) return Value::nul();
                         float r = 1, g = 1, b = 1;
                         colourOf(app, argS(a, 2), r, g, b);
                         paintPaletteIndex(app, *anim, argI(a, 1), r, g, b, 1);
                         return Value::nul();
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetColour", nativeFn([](VM& vm, const Value&, const std::vector<Value>& a) {
                         if (a.size() < 2) return Value::nul();
                         Value dl = a.back();
                         if (a.size() >= 3 && (a[1].type == Value::Type::Int || a[1].type == Value::Type::Float))
                             return vm.call(vm.memberGet(dl, "setColour"), {a[0], a[1]}, dl);
                         return vm.call(vm.memberGet(dl, "setColour"), {a[0]}, dl);
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetInterpolatedColour", nativeFn([&app](VM& vm, const Value&, const std::vector<Value>& a) {
                         if (a.size() < 4) return Value::nul();
                         float t = std::clamp((float)argN(a, 0), 0.f, 1.f);
                         float r0 = 1, g0 = 1, b0 = 1, r1 = 1, g1 = 1, b1 = 1;
                         colourOf(app, argS(a, 1), r0, g0, b0);
                         colourOf(app, argS(a, 2), r1, g1, b1);
                         float alpha = 1.f;
                         Value dl = a.back();
                         if (a.size() >= 5) alpha = (float)argN(a, 3, 1);
                         return vm.call(vm.memberGet(dl, "setColour"),
                                        {Value::floating(r0 + (r1 - r0) * t), Value::floating(g0 + (g1 - g0) * t), Value::floating(b0 + (b1 - b0) * t), Value::floating(alpha)}, dl);
                     }));
    app.vm.setGlobal("COLOURSCHEME_GetCurrentSchemeID", nativeFn([&app](VM&, const Value&, const std::vector<Value>&) {
                         return Value::integer(app.detail->colourScheme);
                     }));
    app.vm.setGlobal("COLOURSCHEME_GetCOLOURSCHEMEID", nativeFn([](VM&, const Value&, const std::vector<Value>& a) {
                         int h = 1;
                         for (unsigned char c : argS(a, 0)) h = h * 131 + c;
                         return Value::integer(h);
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetColourScheme", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         if (!a.empty() && (a[0].type == Value::Type::Int || a[0].type == Value::Type::Float))
                             app.detail->colourScheme = (int)a[0].asInt();
                         return Value::nul();
                     }));
    app.vm.setGlobal("COLOURSCHEME_GetColour", nativeFn([&app](VM& vm, const Value&, const std::vector<Value>& a) {
                         float r = 1, g = 1, b = 1;
                         colourOf(app, argS(a, 0), r, g, b);
                         return vm.call(vm.getGlobal("COLOUR"), {Value::floating(r), Value::floating(g), Value::floating(b), Value::floating(1)});
                     }));
    app.vm.setGlobal("COLOURSCHEME_CopyColoursToActiveColours", nativeFn([](VM&, const Value&, const std::vector<Value>&) { return Value::nul(); }));
    app.vm.setGlobal("COLOURSCHEME_SetInterpolatedAnimationPaletteColour", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         if (a.size() < 4) return Value::nul();
                         float t = std::clamp((float)argN(a, 1), 0.f, 1.f);
                         float fr0 = 1, fg0 = 1, fb0 = 1, or0 = 0.1f, og0 = 0.1f, ob0 = 0.12f;
                         float fr1 = fr0, fg1 = fg0, fb1 = fb0, or1 = or0, og1 = og0, ob1 = ob0;
                         colourOf(app, argS(a, 2), fr0, fg0, fb0);
                         colourOf(app, argS(a, 3), or0, og0, ob0);
                         if (a.size() >= 7) {
                             colourOf(app, argS(a, 5), fr1, fg1, fb1);
                             colourOf(app, argS(a, 6), or1, og1, ob1);
                         }
                         Anim* anim = animFromArg(app, a[0]);
                         if (!anim) return Value::nul();
                         schemePalette(anim->pal, fr0 + (fr1 - fr0) * t, fg0 + (fg1 - fg0) * t, fb0 + (fb1 - fb0) * t, or0 + (or1 - or0) * t, og0 + (og1 - og0) * t, ob0 + (ob1 - ob0) * t);
                         if (anim->indexed) recolorAnim(app, *anim);
                         return Value::nul();
                     }));
    app.vm.setGlobal("COLOURSCHEME_SetInterpolatedTexturePaletteColour", nativeFn([&app](VM&, const Value&, const std::vector<Value>& a) {
                         Anim* anim = a.empty() ? nullptr : animFromArg(app, a[0]);
                         if (!anim || a.size() < 5) return Value::nul();
                         float t = std::clamp((float)argN(a, 2), 0.f, 1.f);
                         float r0 = 1, g0 = 1, b0 = 1, r1 = 1, g1 = 1, b1 = 1;
                         colourOf(app, argS(a, 3), r0, g0, b0);
                         colourOf(app, argS(a, 4), r1, g1, b1);
                         paintPaletteIndex(app, *anim, argI(a, 1), r0 + (r1 - r0) * t, g0 + (g1 - g0) * t, b0 + (b1 - b0) * t, 1);
                         return Value::nul();
                     }));
    loadColours(app);
    auto script = app.vfs.readText("Main.gm");
    if (!script) {
        hostNote(app, "ERROR: Could not load script Main.gm");
        return false;
    }
    if (!app.vm.execute(*script, "Main.gm")) return false;
    Value mainFn = app.vm.getGlobal("Main");
    if (mainFn.type != Value::Type::Func) {
        hostNote(app, "Main is not a function");
        return false;
    }
    auto proc = makeNative("Process");
    Value native = Value::makeNative(proc);
    Value table = app.vm.call(mainFn, {native});
    if (table.isNull()) table = native;
    attachProcessMethods(app, proc, table);
    app.detail->stack.push_back(table);
    app.detail->active = table;
    app.detail->processes["Main"] = table;
    callMethod(app, table, "constructor", {});
    tryInitProcess(app, table);
    if (!app.autoLevel.empty() && !app.detail->processes.count("Platformer_Main")) {
        Value started = startProcess(app, "Platformer_Main", true);
        callMethod(app, started, "configure", {Value::string(app.autoPath), Value::string(app.autoLevel), Value::string(app.autoMode.empty() ? "play" : app.autoMode)});
        callMethod(app, started, "setFileArea", {Value::integer(0)});
        tryInitProcess(app, started);
    }
    hostNote(app, "boot complete, entities=" + std::to_string(app.detail->entities.size()));
    hostNote(app, "Keys: arrows/WASD move, X/Space/A jump, Z/X/RB let go of sticky, Enter accept, Esc back, Q/E toolbox pages, right stick or IJKL changes editor screens, F1 console, F2 hide hint, F3 editor tutorial");
    return true;
}

double bodyReach(const Body& b) {
    double reach = 0;
    for (auto& s : b.shapes) {
        double r = s.r;
        if (s.box) r = 0.5 * std::max(std::fabs(s.w), std::fabs(s.h));
        if (r <= 0 && s.poly.size() >= 6) {
            for (size_t i = 0; i + 1 < s.poly.size(); i += 2)
                r = std::max(r, std::hypot((double)s.poly[i], (double)s.poly[i + 1]));
        }
        if (r <= 0) r = 0.2;
        reach = std::max(reach, std::hypot(s.x, s.y) + r);
    }
    return reach > 0 ? reach : 0.5;
}

void collectNotes(App& app) {
    std::vector<EntityRec*> players;
    std::vector<EntityRec*> notes;
    for (auto& e : app.detail->entities) {
        if (!e.second->alive || e.second->collected) continue;
        if (e.second->type == "Platformer_Player") players.push_back(e.second.get());
        else if (e.second->type.find("Note") != std::string::npos) notes.push_back(e.second.get());
    }
    for (auto* player : players) {
        if (player->bodies.empty()) continue;
        const Body& pb = player->bodies[0];
        double pr = bodyReach(pb);
        for (auto* note : notes) {
            if (note->collected) continue;
            bool hit = false;
            for (auto& nb : note->bodies) {
                double reach = pr + bodyReach(nb);
                double dx = pb.x - nb.x;
                double dy = pb.y - nb.y;
                if (dx * dx + dy * dy <= reach * reach) hit = true;
            }
            if (!hit) continue;
            // The instrument folder's first sample is a noise layer meant to sit under the
            // stage music. The game itself plays the coin blip from NotePlant_Get.
            if (note->behavior.type == Value::Type::Table && note->behavior.table) {
                note->behavior.table->set(Value::string("got"), Value::boolean(true));
                Value who = note->behavior.table->get(Value::string("Entity"));
                Value notify = app.vm.getGlobal("SYSTEMHELPER_NotifyEvent");
                app.vm.call(notify, {Value::string("NotePlant_Get"), who});
            }
            note->collected = true;
        }
    }
}

void paint(App& app, float r, float g, float b, float a = 1.f) {
    auto& L = dlist(app, 0);
    if (L.colors.empty()) L.colors.push_back({1, 1, 1, 1});
    L.colors.back() = {r, g, b, a};
}

void fillCircle(App& app, float x, float y, float rad) {
    if (rad < 0.05f) rad = 0.05f;
    const int n = 14;
    for (int i = 0; i < n; ++i) {
        float a0 = (float)i / n * 6.2831853f;
        float a1 = (float)(i + 1) / n * 6.2831853f;
        tri(app, 0, 0, x, y, x + std::cos(a0) * rad, y + std::sin(a0) * rad, x + std::cos(a1) * rad, y + std::sin(a1) * rad, 0, 0,
            0, 0, 0, 0);
    }
}

void fillSprite(App& app, float cx, float cy, float w, float h, float rot, int tex) {
    float hw = std::fabs(w) * 0.5f;
    float hh = std::fabs(h) * 0.5f;
    if (hw < 0.05f) hw = 0.05f;
    if (hh < 0.05f) hh = 0.05f;
    float c = std::cos(rot), s = std::sin(rot);
    auto corner = [&](float lx, float ly, float& ox, float& oy) {
        ox = cx + lx * c - ly * s;
        oy = cy + lx * s + ly * c;
    };
    float x0, y0, x1, y1, x2, y2, x3, y3;
    corner(-hw, -hh, x0, y0);
    corner(hw, -hh, x1, y1);
    corner(hw, hh, x2, y2);
    corner(-hw, hh, x3, y3);
    tri(app, 0, tex, x0, y0, x1, y1, x2, y2, 0, 1, 1, 1, 1, 0);
    tri(app, 0, tex, x0, y0, x2, y2, x3, y3, 0, 1, 1, 0, 0, 0);
}

void fillBox(App& app, float cx, float cy, float w, float h, float rot) {
    float hw = std::fabs(w) * 0.5f;
    float hh = std::fabs(h) * 0.5f;
    if (hw < 0.05f) hw = 0.05f;
    if (hh < 0.05f) hh = 0.05f;
    float c = std::cos(rot), s = std::sin(rot);
    auto corner = [&](float lx, float ly, float& ox, float& oy) {
        ox = cx + lx * c - ly * s;
        oy = cy + lx * s + ly * c;
    };
    float x0, y0, x1, y1, x2, y2, x3, y3;
    corner(-hw, -hh, x0, y0);
    corner(hw, -hh, x1, y1);
    corner(hw, hh, x2, y2);
    corner(-hw, hh, x3, y3);
    tri(app, 0, 0, x0, y0, x1, y1, x2, y2, 0, 0, 0, 0, 0, 0);
    tri(app, 0, 0, x0, y0, x2, y2, x3, y3, 0, 0, 0, 0, 0, 0);
}

bool levelHasStarted(const App& app) {
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value started = proc.table->get(Value::string("startLevel"));
        if ((started.type == Value::Type::Int && started.i != 0) || (started.type == Value::Type::Float && started.f != 0))
            return true;
    }
    return false;
}

void fillPoly(App& app, const std::vector<std::pair<float, float>>& w) {
    if (w.size() < 3) return;
    for (size_t i = 1; i + 1 < w.size(); ++i) tri(app, 0, 0, w[0].first, w[0].second, w[i].first, w[i].second, w[i + 1].first, w[i + 1].second, 0, 0, 0, 0, 0, 0);
}

bool editorGhost(const EntityRec& rec);
bool inEditor(const App& app);

void drawWorldBodies(App& app) {
    if (!levelHasStarted(app)) return;
    if (std::fabs(app.detail->camZ) < 1) app.detail->camZ = 35.78;
    bool savedAspect = app.detail->aspectView;
    app.detail->aspectView = false;
    auto& L = dlist(app, 0);
    auto savedMats = L.mats;
    auto savedCols = L.colors;
    L.mats = {Aff{}};
    if (L.colors.empty()) L.colors.push_back({1, 1, 1, 1});
    float camX = (float)app.detail->camX;
    float camY = (float)app.detail->camY;
    auto drawOne = [&](const EntityRec& e, bool player) {
        if (!e.alive || e.invisible || e.collected) return;
        bool note = e.type.find("Note") != std::string::npos || e.type.find("Melody") != std::string::npos;
        bool preview = e.behavior.type == Value::Type::Table && e.behavior.table && e.behavior.table->get(Value::string("isPreview")).truthy();
        bool stampNote = note && (e.stamp || (e.behavior.type == Value::Type::Table && e.behavior.table &&
                                               e.behavior.table->get(Value::string("isStamp")).truthy()));
        if (preview || stampNote) return;
        if (note && inEditor(app) && !e.placed) return;
        if (player) return;
        bool ground = !note && (e.type.find("Wall") != std::string::npos || e.type.find("Ground") != std::string::npos ||
                                e.type.find("Hill") != std::string::npos);
        bool goal = e.type.find("WinThing") != std::string::npos;
        bool checkpoint = e.type.find("Checkpoint") != std::string::npos;
        int style = -1;
        if (ground && e.behavior.type == Value::Type::Table && e.behavior.table) {
            Value cd = e.behavior.table->get(Value::string("configureData"));
            if (cd.type == Value::Type::Table && cd.table) {
                Value st = cd.table->get(Value::string("style"));
                if (!st.isNull()) style = (int)st.asNumber();
            }
        }
        int sprite = 0;
        float spriteW = 0, spriteH = 0;
        if (!ground && e.behavior.type == Value::Type::Table && e.behavior.table) {
            const char* animNames[] = {"currentAnimation", "idleAnim", "closedAnim", "anim"};
            for (const char* animName : animNames) {
                Value anim = e.behavior.table->get(Value::string(animName));
                if (anim.type == Value::Type::Table && anim.table) anim = anim.table->get(Value::string("anim"));
                if (anim.type != Value::Type::Native || !anim.native || anim.native->typeName != "animation") continue;
                if (anim.native->tag < 0 || anim.native->tag >= (int)app.detail->anims.size()) continue;
                auto& an = app.detail->anims[anim.native->tag];
                if (an.frames.empty()) continue;
                int fi = an.cur % (int)an.frames.size();
                sprite = an.frames[fi];
                int pw = fi < (int)an.frameW.size() ? an.frameW[fi] : an.srcW;
                int ph = fi < (int)an.frameH.size() ? an.frameH[fi] : an.srcH;
                const float px2sw = 39.0365f / 1280.f;
                spriteW = spriteDisplayW(pw) * px2sw;
                spriteH = spriteDisplayH(ph) * px2sw;
                break;
            }
        }
        bool scriptDraw = false;
        if (e.behavior.type == Value::Type::Table && e.behavior.table) {
            Value drawFn = e.behavior.table->get(Value::string("draw"));
            scriptDraw = drawFn.type == Value::Type::Func ||
                         (drawFn.type == Value::Type::Native && drawFn.native && drawFn.native->call);
        }
        // Spawn and the goal draw their own animation. A second copy on the collision box stretches it.
        if (scriptDraw && sprite) return;
        if (player) paint(app, 0.95f, 0.97f, 1.f);
        else if (note) paint(app, 1.f, 0.78f, 0.25f);
        else if (sprite) paint(app, 1.f, 1.f, 1.f);
        else if (goal) paint(app, 0.96f, 0.72f, 0.28f);
        else if (checkpoint) paint(app, 0.35f, 0.78f, 0.45f);
        else if (ground && (style == 2 || style == 3)) paint(app, 0.86f, 0.16f, 0.14f);
        else if (ground && style == 0) paint(app, 0.93f, 0.94f, 0.90f);
        else if (ground) paint(app, 0.38f, 0.40f, 0.44f);
        else paint(app, 0.45f, 0.62f, 0.58f);
        if (note && e.bodies.empty() && e.behavior.type == Value::Type::Table && e.behavior.table) {
            Value cd = e.behavior.table->get(Value::string("configureData"));
            if (cd.type == Value::Type::Table && cd.table) {
                float px = (float)cd.table->get(Value::string("posX")).asNumber();
                float py = (float)cd.table->get(Value::string("posY")).asNumber();
                if (std::fabs(px - camX) < 80 && std::fabs(py - camY) < 50) fillCircle(app, px, py, 0.55f);
            }
        }
        std::vector<std::pair<float, float>> corners;
        if (ground && groundWorldCorners(e, corners)) {
            bool onScreen = false;
            for (auto& p : corners)
                if (std::fabs(p.first - camX) < 80 && std::fabs(p.second - camY) < 50) onScreen = true;
            if (onScreen) fillPoly(app, corners);
            return;
        }
        for (auto& b : e.bodies) {
            if (std::fabs(b.x - camX) > 80 || std::fabs(b.y - camY) > 50) continue;
            float bc = std::cos((float)b.ang), bs = std::sin((float)b.ang);
            if (b.shapes.empty()) continue;
            for (auto& s : b.shapes) {
                if (s.poly.size() >= 6) {
                    std::vector<std::pair<float, float>> w;
                    appendPolyWorld(b, s.poly, w);
                    fillPoly(app, w);
                    continue;
                }
                float wx = (float)(b.x + s.x * bc - s.y * bs);
                float wy = (float)(b.y + s.x * bs + s.y * bc);
                if (s.box) {
                    if (sprite) fillSprite(app, wx, wy, spriteW > 0.01f ? spriteW : (float)s.w, spriteH > 0.01f ? spriteH : (float)s.h,
                                           (float)(b.ang + s.rot), sprite);
                    else fillBox(app, wx, wy, (float)s.w, (float)s.h, (float)(b.ang + s.rot));
                }
                else fillCircle(app, wx, wy, (float)(s.r > 0.05 ? s.r : 0.2));
            }
        }
    };
    for (auto& e : app.detail->entities)
        if (e.second && e.second->type != "Platformer_Player") drawOne(*e.second, false);
    for (auto& e : app.detail->entities)
        if (e.second && e.second->type == "Platformer_Player") drawOne(*e.second, true);
    L.mats = std::move(savedMats);
    L.colors = std::move(savedCols);
    app.detail->aspectView = savedAspect;
}

// Player.gm testDraw is what the retail game draws. The script call is commented
// out because that draw moved into the engine.
void drawScriptedPlayers(App& app) {
    if (!levelHasStarted(app)) return;
    bool savedAspect = app.detail->aspectView;
    app.detail->aspectView = false;
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value player = proc.table->get(Value::string("player"));
        if (player.isNull()) continue;
        Value dl = proc.table->get(Value::string("preDrawList"));
        if (dl.isNull()) continue;
        callMethod(app, player, "testDraw", {dl});
    }
    app.detail->aspectView = savedAspect;
}

bool entityAuthoredOnScreen(App& app, const Value& proc, const EntityRec& rec, int sx, int sy) {
    if (rec.behavior.type != Value::Type::Table || !rec.behavior.table) return true;
    Value cdv = rec.behavior.table->get(Value::string("configureData"));
    if (cdv.type != Value::Type::Table || !cdv.table) return true;
    Value minX = cdv.table->get(Value::string("minScreenX"));
    if (!minX.isNull()) {
        int maxX = (int)cdv.table->get(Value::string("maxScreenX")).asNumber();
        int minY = (int)cdv.table->get(Value::string("minScreenY")).asNumber();
        int maxY = (int)cdv.table->get(Value::string("maxScreenY")).asNumber();
        return sx >= (int)minX.asNumber() && sx <= maxX && sy >= minY && sy <= maxY;
    }
    Value px = cdv.table->get(Value::string("posX"));
    Value py = cdv.table->get(Value::string("posY"));
    if (px.isNull()) return true;
    int ex = (int)callMethod(app, proc, "getScreenX", {px}).asNumber();
    int ey = (int)callMethod(app, proc, "getScreenY", {py}).asNumber();
    return ex == sx && ey == sy;
}

void sleepOffscreenEntities(App& app, const Value& proc, int sx, int sy) {
    Value kill = app.vm.getGlobal("ENTITYBASE_killBodiesIfItShould");
    if (kill.type != Value::Type::Func) return;
    std::vector<int> ids;
    for (auto& e : app.detail->entities)
        if (e.second && e.second->alive) ids.push_back(e.first);
    for (int id : ids) {
        auto it = app.detail->entities.find(id);
        if (it == app.detail->entities.end() || !it->second) continue;
        auto& rec = *it->second;
        if (rec.type == "Platformer_Player" || rec.type.find("Wall") != std::string::npos) continue;
        if (entityAuthoredOnScreen(app, proc, rec, sx, sy)) continue;
        if (rec.bodies.empty() && !rec.enabled) continue;
        app.vm.call(kill, {entityValue(app, id)});
    }
}

void wakeScreenEntities(App& app, const Value& proc, int sx, int sy) {
    std::vector<int> ids;
    for (auto& e : app.detail->entities)
        if (e.second && e.second->alive) ids.push_back(e.first);
    for (int id : ids) {
        auto it = app.detail->entities.find(id);
        if (it == app.detail->entities.end() || !it->second) continue;
        auto& rec = *it->second;
        if (rec.type == "Platformer_Player") continue;
        if (!entityAuthoredOnScreen(app, proc, rec, sx, sy)) continue;
        if (rec.behavior.type != Value::Type::Table || !rec.behavior.table) continue;
        Value ent = entityValue(app, id);
        if (rec.bodies.empty()) callMethod(app, ent, "reset", {});
        callMethod(app, ent, "setIsEnabled", {Value::boolean(true)});
    }
}

void ensureScreenEntities(App& app) {
    if (!levelHasStarted(app)) return;
    EntityRec* player = nullptr;
    for (auto& e : app.detail->entities) {
        if (e.second && e.second->alive && e.second->type == "Platformer_Player" && !e.second->bodies.empty()) {
            player = e.second.get();
            break;
        }
    }
    if (!player) return;
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        if (!proc.table->get(Value::string("startLevel")).truthy()) continue;
        double px = player->bodies[0].x, py = player->bodies[0].y;
        int sx = (int)callMethod(app, proc, "getScreenX", {Value::floating(px)}).asNumber();
        int sy = (int)callMethod(app, proc, "getScreenY", {Value::floating(py)}).asNumber();
        if (app.detail->wokenSX == sx && app.detail->wokenSY == sy) return;
        sleepOffscreenEntities(app, proc, sx, sy);
        wakeScreenEntities(app, proc, sx, sy);
        app.detail->wokenSX = sx;
        app.detail->wokenSY = sy;
        return;
    }
}

void dispatchEntityContacts(App& app) {
    std::unordered_set<unsigned long long> now;
    std::vector<std::pair<int, int>> pairs = app.detail->collisions;
    for (auto& c : app.detail->contacts) pairs.push_back({c.self, c.other});
    for (auto& p : pairs) {
        int a = p.first, b = p.second;
        if (a <= 0 || b <= 0 || a == b) continue;
        int lo = std::min(a, b), hi = std::max(a, b);
        unsigned long long key = ((unsigned long long)lo << 32) | (unsigned)hi;
        if (!now.insert(key).second) continue;
        if (app.detail->touching.count(key)) continue;
        Value va = entityValue(app, lo);
        Value vb = entityValue(app, hi);
        if (!va.isNull()) callMethod(app, va, "onEntityCollide", {vb});
        if (!vb.isNull()) callMethod(app, vb, "onEntityCollide", {va});
    }
    for (auto key : app.detail->touching) {
        if (now.count(key)) continue;
        int lo = (int)(key >> 32);
        int hi = (int)key;
        Value va = entityValue(app, lo);
        Value vb = entityValue(app, hi);
        if (!va.isNull()) callMethod(app, va, "onEntitySeparate", {vb});
        if (!vb.isNull()) callMethod(app, vb, "onEntitySeparate", {va});
    }
    app.detail->touching.swap(now);
}

void nudgeRespawn(App& app) {
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        if (!proc.table->get(Value::string("shouldSpawnOnNextSyncPoint")).truthy()) continue;
        double died = proc.table->get(Value::string("timeOfDeath")).asNumber();
        if (app.detail->simMs - died < 600) continue;
        if (!proc.table->get(Value::string("msTillRespawnPlayer")).isNull()) continue;
        proc.table->set(Value::string("msTillRespawnPlayer"), Value::floating(0));
        proc.table->set(Value::string("shouldSpawnOnNextSyncPoint"), Value::boolean(false));
    }
}

bool inEditor(const App& app);

void followEditorScreen(App& app) {
    if (!inEditor(app)) return;
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        if (!proc.table->get(Value::string("startLevel")).truthy()) continue;
        Value sx = callMethod(app, proc, "getScreenX", {Value::floating(app.detail->camX)});
        Value sy = callMethod(app, proc, "getScreenY", {Value::floating(app.detail->camY)});
        Value cx = callMethod(app, proc, "getCurrentScreenX", {});
        Value cy = callMethod(app, proc, "getCurrentScreenY", {});
        if (sx.asNumber() == cx.asNumber() && sy.asNumber() == cy.asNumber()) return;
        callMethod(app, proc, "setCurrentScreenX", {sx});
        callMethod(app, proc, "setCurrentScreenY", {sy});
        callMethod(app, proc, "enterCurrentScreen", {});
        return;
    }
}

void followPlayScreen(App& app) {
    if (!levelHasStarted(app) || inEditor(app)) return;
    EntityRec* player = nullptr;
    for (auto& e : app.detail->entities) {
        if (e.second && e.second->alive && e.second->type == "Platformer_Player" && !e.second->bodies.empty()) {
            player = e.second.get();
            break;
        }
    }
    if (!player) return;
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        if (!proc.table->get(Value::string("startLevel")).truthy()) continue;
        double px = player->bodies[0].x, py = player->bodies[0].y;
        Value sx = callMethod(app, proc, "getScreenX", {Value::floating(px)});
        Value sy = callMethod(app, proc, "getScreenY", {Value::floating(py)});
        Value cx = callMethod(app, proc, "getCurrentScreenX", {});
        Value cy = callMethod(app, proc, "getCurrentScreenY", {});
        if (sx.asNumber() == cx.asNumber() && sy.asNumber() == cy.asNumber()) return;
        callMethod(app, proc, "setCurrentScreenX", {sx});
        callMethod(app, proc, "setCurrentScreenY", {sy});
        callMethod(app, proc, "enterCurrentScreen", {});
        return;
    }
}

bool readVec(const Value& v, double& x, double& y) {
    if (v.type != Value::Type::Native || !v.native || !v.native->payload || v.native->typeName != "vector") return false;
    auto p = std::static_pointer_cast<Vec2>(v.native->payload);
    x = p->x;
    y = p->y;
    return true;
}

// The stamp tool's own draw is commented out, and note nudges land on a grid that
// misses the tutorial markers by a little more than one unit. Move the stamp cursor,
// pull a nearby note onto the marker, and draw the cursor the script never paints.
bool inEditor(const App& app) {
    auto it = app.detail->processes.find("Platformer_Main");
    if (it == app.detail->processes.end() || it->second.type != Value::Type::Table || !it->second.table) return false;
    std::string mode = it->second.table->get(Value::string("mode")).str;
    return mode == "edit" || mode == "editPlay" || mode == "trophyEdit";
}

double editorPageW() { return 39.0365; }

double editorCell(double v) {
    double step = editorPageW() / 16.0;
    return std::floor(v / step) * step + step * 0.5;
}

bool editorCursorPos(App& app, Value& tool, double& x, double& y);

bool typeIsNote(const std::string& type) {
    return type.find("Melody") != std::string::npos || type.find("Note") != std::string::npos;
}

bool editorNoteTool(App& app) {
    // The tutorial opens on notes. Once a terrain tool is chosen, stay free even
    // if the menu info drops out on the select step.
    static bool last = true;
    Value tool;
    double x = 0, y = 0;
    if (!editorCursorPos(app, tool, x, y)) return last;
    Value parent = tool.table->get(Value::string("parent"));
    // The thing being carried wins over a stale menu entry. A ground target was
    // leaving the note ring on the nearest cell, so it showed whenever the box
    // was not sitting on that cell.
    Value target = callMethod(app, parent, "getTarget", {});
    if (target.type == Value::Type::Native && target.native && target.native->payload) {
        auto rec = std::static_pointer_cast<EntityRec>(target.native->payload);
        if (!rec->type.empty()) {
            last = typeIsNote(rec->type);
            return last;
        }
    }
    Value menu = callMethod(app, parent, "getMenuProcess", {});
    Value info = callMethod(app, menu, "getActiveEntityInfo", {});
    if (info.type != Value::Type::Table || !info.table) return last;
    std::string type = info.table->get(Value::string("entType")).str;
    if (type.empty()) return last;
    last = typeIsNote(type);
    return last;
}

bool editorCursorPos(App& app, Value& tool, double& x, double& y) {
    tool = Value::nul();
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value c = proc.table->get(Value::string("cursorTool"));
        if (!c.isNull()) {
            tool = c;
            break;
        }
    }
    if (tool.type != Value::Type::Table || !tool.table) return false;
    return readVec(tool.table->get(Value::string("position")), x, y);
}

Value tutorialLine(App& app) {
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value tut = proc.table->get(Value::string("tutorialProcess"));
        if (!tut.isNull()) return callMethod(app, tut, "getCurrentScriptLine", {});
        if (!proc.table->get(Value::string("currentScriptLineIndex")).isNull())
            return callMethod(app, proc, "getCurrentScriptLine", {});
    }
    return Value::nul();
}

bool editorGhost(const EntityRec& rec) {
    if (rec.stamp) return true;
    if (rec.behavior.type != Value::Type::Table || !rec.behavior.table) return false;
    if (rec.behavior.table->get(Value::string("isStamp")).truthy()) return true;
    if (rec.behavior.table->get(Value::string("isPreview")).truthy()) return true;
    return false;
}

void moveStamp(App& app, const std::shared_ptr<EntityRec>& rec, double x, double y) {
    // Notes quantize the body away from configureData. Follow the body, or the
    // stamp sits a half-cell up and to the right of the cursor.
    double ox = x, oy = y;
    if (!rec->bodies.empty()) {
        ox = rec->bodies[0].x;
        oy = rec->bodies[0].y;
    } else if (rec->behavior.type == Value::Type::Table && rec->behavior.table) {
        Value cd = rec->behavior.table->get(Value::string("configureData"));
        if (cd.type == Value::Type::Table && cd.table) {
            Value px = cd.table->get(Value::string("posX"));
            Value py = cd.table->get(Value::string("posY"));
            if (!px.isNull() || !py.isNull()) {
                ox = px.asNumber();
                oy = py.asNumber();
            }
        }
    }
    if (rec->behavior.type == Value::Type::Table && rec->behavior.table) {
        Value cd = rec->behavior.table->get(Value::string("configureData"));
        if (cd.type == Value::Type::Table && cd.table) {
            cd.table->set(Value::string("posX"), Value::floating(x));
            cd.table->set(Value::string("posY"), Value::floating(y));
        }
    }
    double dx = x - ox, dy = y - oy;
    if (rec->bodies.empty()) {
        Body b;
        b.id = app.detail->nextBody++;
        b.sensor = true;
        rec->bodies.push_back(b);
    }
    for (auto& b : rec->bodies) {
        b.x += dx;
        b.y += dy;
    }
}

bool cursorIsStamping(App& app) {
    Value tool;
    double x = 0, y = 0;
    if (!editorCursorPos(app, tool, x, y)) return false;
    Value state = tool.table->get(Value::string("state"));
    Value stampId = tool.table->get(Value::string("STAMP_STATEID"));
    if (state.isNull() || stampId.isNull()) return false;
    Value cur = callMethod(app, state, "getState", {});
    return !cur.isNull() && cur.asInt() == stampId.asInt();
}

void pinPlacedNotes(App& app) {
    for (auto& e : app.detail->entities) {
        auto& rec = *e.second;
        bool note = rec.type.find("Note") != std::string::npos || rec.type.find("Melody") != std::string::npos;
        if (!rec.alive || !rec.placed || !note) continue;
        if (rec.behavior.type == Value::Type::Table && rec.behavior.table) {
            Value cd = rec.behavior.table->get(Value::string("configureData"));
            if (cd.type == Value::Type::Table && cd.table) {
                cd.table->set(Value::string("posX"), Value::floating(rec.placedX));
                cd.table->set(Value::string("posY"), Value::floating(rec.placedY));
            }
        }
        for (auto& b : rec.bodies) {
            b.x = rec.placedX;
            b.y = rec.placedY;
        }
    }
}

void placeEditorGhosts(App& app) {
    pinPlacedNotes(app);
    if (!cursorIsStamping(app)) return;
    Value tool;
    double x = 0, y = 0;
    if (!editorCursorPos(app, tool, x, y)) return;
    bool notes = editorNoteTool(app);
    if (notes) {
        x = editorCell(x);
        y = editorCell(y);
    }
    for (auto& e : app.detail->entities) {
        if (!e.second || !e.second->alive || e.second->placed) continue;
        if (e.second->behavior.type == Value::Type::Table && e.second->behavior.table &&
            e.second->behavior.table->get(Value::string("isPreview")).truthy())
            continue;
        bool melody = e.second->type.find("Melody") != std::string::npos || e.second->type.find("Note") != std::string::npos;
        if (melody && !notes) continue;
        if (!editorGhost(*e.second) && !(notes && melody)) continue;
        if (e.second->bodies.size() > 1) e.second->bodies.erase(e.second->bodies.begin(), e.second->bodies.end() - 1);
        moveStamp(app, e.second, x, y);
    }
}

void editorSyncStamp(App& app, const Value& tool, double x, double y) {
    bool notes = editorNoteTool(app);
    for (auto& e : app.detail->entities) {
        if (!e.second || !e.second->stamp || !e.second->alive) continue;
        bool melody = typeIsNote(e.second->type);
        if (melody != notes) continue;
        moveStamp(app, e.second, x, y);
    }
    Value state = tool.table->get(Value::string("state"));
    Value stampId = tool.table->get(Value::string("STAMP_STATEID"));
    Value cur = callMethod(app, state, "getState", {});
    if (stampId.isNull() || cur.isNull() || cur.asInt() != stampId.asInt()) return;
    Value parent = tool.table->get(Value::string("parent"));
    Value target = callMethod(app, parent, "getTarget", {});
    if (target.type != Value::Type::Native) return;
    Value cd = app.vm.memberGet(target, "configureData");
    if (cd.type != Value::Type::Table || !cd.table) return;
    cd.table->set(Value::string("posX"), Value::floating(x));
    cd.table->set(Value::string("posY"), Value::floating(y));
    callMethod(app, target, "setPos", {Value::floating(x), Value::floating(y)});
    if (target.native->payload) {
        auto rec = std::static_pointer_cast<EntityRec>(target.native->payload);
        if (rec->bodies.empty()) {
            Body b;
            b.id = app.detail->nextBody++;
            b.sensor = true;
            rec->bodies.push_back(b);
        }
        rec->bodies[0].x = x;
        rec->bodies[0].y = y;
    }
}

int stampPreviewId(App& app) {
    auto it = app.detail->processes.find("Platformer_TouchEditProcessPS3");
    if (it == app.detail->processes.end() || it->second.type != Value::Type::Table || !it->second.table) return -1;
    if (!it->second.table->get(Value::string("isStamping")).truthy()) return -1;
    Value target = callMethod(app, it->second, "getTarget", {});
    if (target.type != Value::Type::Native || !target.native) return -1;
    return target.native->tag;
}

bool tutorialCreating(const Value& line) {
    return line.type == Value::Type::Table && line.table && !line.table->get(Value::string("created")).isNull();
}

void editorArmPlace(App& app) {
    Value tool;
    double x = 0, y = 0;
    if (!inEditor(app) || !editorCursorPos(app, tool, x, y)) return;
    Value line = tutorialLine(app);
    // createEntity stays set through the later "move this box" steps. Cross there
    // was stamping another copy. Only a create-entity line may drop one.
    if (!tutorialCreating(line)) {
        auto main = app.detail->processes.find("Platformer_Main");
        if (main != app.detail->processes.end() && main->second.type == Value::Type::Table && main->second.table) {
            Value flags = main->second.table->get(Value::string("tutorialFlags"));
            if (flags.type == Value::Type::Table && flags.table) flags.table->set(Value::string("createEntity"), Value::boolean(false));
        }
        return;
    }
    if (!cursorIsStamping(app)) return;
    // The note grid is 16 cells across the page. Snap uses SW, which is the page over 64.
    app.vm.setGlobal("SW", Value::floating(editorPageW() / 64.0));
    bool notes = editorNoteTool(app);
    double sx = notes ? editorCell(x) : x, sy = notes ? editorCell(y) : y;
    editorSyncStamp(app, tool, sx, sy);
    bool hasTarget = false;
    bool onTarget = false;
    if (line.type == Value::Type::Table && line.table) {
        double tx = 0, ty = 0;
        if (readVec(line.table->get(Value::string("targetPos")), tx, ty)) {
            hasTarget = true;
            onTarget = std::hypot(sx - tx, sy - ty) <= 1.05;
            line.table->set(Value::string("isPosOk"), Value::boolean(onTarget));
        }
    }
    bool freePlace = false;
    auto main = app.detail->processes.find("Platformer_Main");
    if (!hasTarget && main != app.detail->processes.end() && main->second.type == Value::Type::Table && main->second.table) {
        Value flags = main->second.table->get(Value::string("tutorialFlags"));
        if (flags.type == Value::Type::Table && flags.table && flags.table->get(Value::string("createEntity")).truthy()) freePlace = true;
    }
    if (!onTarget && !freePlace) return;
    tool.table->set(Value::string("_hostDropX"), Value::floating(sx));
    tool.table->set(Value::string("_hostDropY"), Value::floating(sy));
    tool.table->set(Value::string("_hostDrop"), Value::boolean(true));
}

void editorDropNote(App& app) {
    Value tool;
    double x = 0, y = 0;
    if (!editorCursorPos(app, tool, x, y)) return;
    if (!tool.table->get(Value::string("_hostDrop")).truthy()) return;
    tool.table->set(Value::string("_hostDrop"), Value::boolean(false));
    double sx = tool.table->get(Value::string("_hostDropX")).asNumber();
    double sy = tool.table->get(Value::string("_hostDropY")).asNumber();
    Value line = tutorialLine(app);
    if (line.type == Value::Type::Table && line.table) {
        double tx = 0, ty = 0;
        if (readVec(line.table->get(Value::string("targetPos")), tx, ty) && std::hypot(sx - tx, sy - ty) <= 1.05) {
            line.table->set(Value::string("created"), Value::boolean(true));
            line.table->set(Value::string("done"), Value::boolean(true));
        }
    }
    for (auto& e : app.detail->entities) {
        if (!e.second || !e.second->alive || !e.second->placed || e.second->type.find("Melody") == std::string::npos) continue;
        if (e.second->behavior.type != Value::Type::Table || !e.second->behavior.table) continue;
        Value cd = e.second->behavior.table->get(Value::string("configureData"));
        if (cd.type != Value::Type::Table || !cd.table) continue;
        double px = cd.table->get(Value::string("posX")).asNumber();
        double py = cd.table->get(Value::string("posY")).asNumber();
        if (std::hypot(px - sx, py - sy) < 0.75) return;
    }
    std::string type = "Platformer_EntityPacks_HillsShortMelody";
    Value parent = tool.table->get(Value::string("parent"));
    Value menu = callMethod(app, parent, "getMenuProcess", {});
    Value info = callMethod(app, menu, "getActiveEntityInfo", {});
    if (info.type == Value::Type::Table && info.table) {
        Value entType = info.table->get(Value::string("entType"));
        if (entType.type == Value::Type::Str && !entType.str.empty()) type = entType.str;
    }
    Value ent = createEntity(app, type);
    if (ent.type != Value::Type::Native || !ent.native || !ent.native->payload) return;
    Value cd = app.vm.memberGet(ent, "configureData");
    if (cd.type == Value::Type::Table && cd.table) {
        cd.table->set(Value::string("posX"), Value::floating(sx));
        cd.table->set(Value::string("posY"), Value::floating(sy));
        cd.table->set(Value::string("entType"), Value::string(type));
    }
    callMethod(app, ent, "onBeginPlace", {});
    callMethod(app, ent, "configure", {cd});
    callMethod(app, ent, "onPlace", {});
    callMethod(app, ent, "onRealPlace", {});
    callMethod(app, ent, "onBeginMove", {});
    callMethod(app, ent, "configure", {cd});
    callMethod(app, ent, "onEndMove", {});
    callMethod(app, ent, "setPos", {Value::floating(sx), Value::floating(sy)});
    auto rec = std::static_pointer_cast<EntityRec>(ent.native->payload);
    if (rec) {
        rec->stamp = false;
        rec->placed = true;
        rec->placedX = sx;
        rec->placedY = sy;
        for (auto& b : rec->bodies) {
            b.x = sx;
            b.y = sy;
        }
    }
    if (rec && rec->bodies.empty()) {
        Body b;
        b.id = app.detail->nextBody++;
        b.x = sx;
        b.y = sy;
        b.sensor = true;
        ShapeItem s;
        s.r = 0.55;
        b.shapes.push_back(s);
        rec->bodies.push_back(b);
    }
}

void drawEditorGrid(App& app) {
    Value tool;
    double cx = 0, cy = 0;
    if (!inEditor(app) || !editorCursorPos(app, tool, cx, cy)) return;
    (void)cx;
    (void)cy;
    bool savedAspect = app.detail->aspectView;
    app.detail->aspectView = false;
    auto& L = dlist(app, 0);
    auto savedMats = L.mats;
    auto savedCols = L.colors;
    L.mats = {Aff{}};
    if (L.colors.empty()) L.colors.push_back({1, 1, 1, 1});
    const double pageW = editorPageW();
    const double step = pageW / 16.0;
    const double pageH = pageW * 9.0 / 16.0;
    int sx = (int)std::floor(app.detail->camX / pageW);
    int sy = (int)std::floor(app.detail->camY / pageH);
    double x0 = sx * pageW;
    double y0 = sy * pageH;
    for (int i = 0; i <= 16; ++i) {
        bool beat = i % 4 == 0;
        paint(app, beat ? 0.82f : 0.55f, beat ? 0.84f : 0.60f, beat ? 0.72f : 0.64f, beat ? 0.95f : 0.7f);
        fillBox(app, (float)(x0 + i * step), (float)(y0 + pageH * 0.5), beat ? 0.09f : 0.05f, (float)pageH, 0);
    }
    for (int j = 0; j <= 9; ++j) {
        bool beat = j % 4 == 0;
        paint(app, beat ? 0.82f : 0.55f, beat ? 0.84f : 0.60f, beat ? 0.72f : 0.64f, beat ? 0.95f : 0.7f);
        fillBox(app, (float)(x0 + pageW * 0.5), (float)(y0 + j * step), (float)pageW, beat ? 0.09f : 0.05f, 0);
    }
    L.mats = std::move(savedMats);
    L.colors = std::move(savedCols);
    app.detail->aspectView = savedAspect;
}

void launchEditorTutorial(App& app) {
    app.vm.setGlobal("SW", Value::floating(editorPageW() / 64.0));
    for (auto& step : app.detail->seqTriggers) step.clear();
    app.detail->seqRunning = false;
    app.detail->seqStep = -1;
    app.detail->seqAcc = 0;
    app.detail->entities.clear();
    app.detail->entityValues.clear();
    app.detail->contacts.clear();
    app.detail->collisions.clear();
    app.detail->touching.clear();
    app.detail->wokenSX = 1 << 30;
    app.detail->wokenSY = 1 << 30;
    Value started = startProcess(app, "Platformer_Main", true);
    callMethod(app, started, "configure",
               {Value::string("Platformer/levels"), Value::string("editorTutorialPS3"), Value::string("editPlay")});
    callMethod(app, started, "setFileArea", {Value::integer(0)});
    tryInitProcess(app, started);
    hostNote(app, "F3: editor tutorial");
}

void editorCursor(App& app, double dtMs, int mode) {
    Value tool;
    for (auto& proc : app.detail->stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value c = proc.table->get(Value::string("cursorTool"));
        if (!c.isNull()) {
            tool = c;
            break;
        }
    }
    if (tool.type != Value::Type::Table || !tool.table) return;
    Value pos = tool.table->get(Value::string("position"));
    double x = 0, y = 0;
    if (!readVec(pos, x, y)) return;
    if (mode == 0) {
        const double cell = editorPageW() / 16.0;
        auto place = [&](double nx, double ny) {
            auto p = std::static_pointer_cast<Vec2>(pos.native->payload);
            p->x = nx;
            p->y = ny;
            x = nx;
            y = ny;
            // Store the offset from the camera. Adding the step onto relativePos
            // as well made the next script update treat that as extra velocity.
            Value rel = tool.table->get(Value::string("relativePos"));
            if (rel.type == Value::Type::Native && rel.native && rel.native->payload && rel.native->typeName == "vector") {
                auto r = std::static_pointer_cast<Vec2>(rel.native->payload);
                r->x = nx - app.detail->camX;
                r->y = ny - app.detail->camY;
            }
        };
        bool stamping = cursorIsStamping(app);
        if (!editorNoteTool(app)) {
            // Stamp mode does not run the script's own stick movement. Slide the
            // object with the left stick only. The right stick scales and rotates,
            // and adding it here made a light touch fling the box.
            if (stamping) {
                Value input = app.vm.getGlobal("Input");
                Value axisFn = app.vm.memberGet(input, "getJoystickAxis");
                auto axis = [&](int n) {
                    return axisFn.isNull() ? 0.0 : app.vm.call(axisFn, {Value::integer(0), Value::integer(n)}, input).asNumber();
                };
                double ax = std::max(-1.0, std::min(1.0, axis(0)));
                double ay = std::max(-1.0, std::min(1.0, axis(1)));
                double mag = std::hypot(ax, ay);
                if (mag > 0.2) {
                    double step = 0.02 * dtMs;
                    place(x + ax * mag * step, y + ay * mag * step);
                }
                editorSyncStamp(app, tool, x, y);
            }
            return;
        }
        if (!stamping) return;
        place(editorCell(x), editorCell(y));
        Value input = app.vm.getGlobal("Input");
        Value axisFn = app.vm.memberGet(input, "getJoystickAxis");
        double ax = axisFn.isNull() ? 0 : app.vm.call(axisFn, {Value::integer(0), Value::integer(0)}, input).asNumber();
        double ay = axisFn.isNull() ? 0 : app.vm.call(axisFn, {Value::integer(0), Value::integer(1)}, input).asNumber();
        double wait = tool.table->get(Value::string("_hostGridWait")).asNumber();
        if (std::hypot(ax, ay) < 0.45) {
            tool.table->set(Value::string("_hostGridWait"), Value::floating(0));
        } else if (wait > 0) {
            tool.table->set(Value::string("_hostGridWait"), Value::floating(wait - dtMs));
        } else {
            int dx = 0, dy = 0;
            if (std::fabs(ax) >= std::fabs(ay)) dx = ax > 0 ? 1 : -1;
            else dy = ay > 0 ? 1 : -1;
            place(x + dx * cell, y + dy * cell);
            tool.table->set(Value::string("_hostGridWait"), Value::floating(150));
        }
        editorSyncStamp(app, tool, x, y);
        return;
    }
    if (mode == 1) return;
    if (mode == 2) {
        // The gold ring is the note tool. Terrain stamps, selection, and moving a
        // selected box use the object itself, not a second note cursor.
        if (!(editorNoteTool(app) && cursorIsStamping(app))) return;
        double nx = editorCell(x), ny = editorCell(y);
        if (pos.native && pos.native->payload) {
            auto p = std::static_pointer_cast<Vec2>(pos.native->payload);
            p->x = nx;
            p->y = ny;
        }
        x = nx;
        y = ny;
        bool savedAspect = app.detail->aspectView;
        app.detail->aspectView = false;
        auto& L = dlist(app, 0);
        auto savedMats = L.mats;
        L.mats = {Aff{}};
        if (L.colors.empty()) L.colors.push_back({1, 1, 1, 1});
        paint(app, 0.82f, 0.72f, 0.29f, 0.95f);
        fillCircle(app, (float)x, (float)y, 0.55f);
        paint(app, 0.10f, 0.11f, 0.14f, 1.f);
        fillCircle(app, (float)x, (float)y, 0.28f);
        L.mats = std::move(savedMats);
        app.detail->aspectView = savedAspect;
    }
}

int midiFromName(const std::string& name) {
    if (name.empty()) return -1;
    int semi = -1;
    switch (std::toupper((unsigned char)name[0])) {
    case 'C': semi = 0; break;
    case 'D': semi = 2; break;
    case 'E': semi = 4; break;
    case 'F': semi = 5; break;
    case 'G': semi = 7; break;
    case 'A': semi = 9; break;
    case 'B': semi = 11; break;
    default: return -1;
    }
    size_t i = 1;
    if (i < name.size() && (name[i] == '#' || name[i] == 's' || name[i] == 'S')) {
        ++semi;
        ++i;
    } else if (i < name.size() && (name[i] == 'b' || name[i] == 'B')) {
        --semi;
        ++i;
    }
    if (i >= name.size() || !std::isdigit((unsigned char)name[i])) return -1;
    return (name[i] - '0' + 1) * 12 + semi;
}

const std::vector<std::pair<int, std::string>>& editorNoteSamples(App& app) {
    static std::vector<std::pair<int, std::string>> notes;
    static bool loaded = false;
    if (loaded) return notes;
    loaded = true;
    for (const auto& path : app.vfs.list()) {
        std::string lower = path;
        for (char& c : lower) c = (char)std::tolower((unsigned char)c);
        if (lower.find("soundschemes/scheme5/short/") == std::string::npos) continue;
        if (lower.size() < 4 || lower.substr(lower.size() - 4) != ".wav") continue;
        auto slash = path.find_last_of('/');
        std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
        auto v = file.find('V');
        if (v == std::string::npos) v = file.find('v');
        if (v == std::string::npos) continue;
        int midi = midiFromName(file.substr(0, v));
        if (midi < 0) continue;
        notes.push_back({midi, path});
    }
    std::sort(notes.begin(), notes.end(), [](auto& a, auto& b) { return a.first < b.first; });
    if (notes.empty()) hostNote(app, "no scheme5 short samples found");
    return notes;
}

int editorPitch(App& app, double y) {
    // One grid row is one scale degree. The note index is the row minus one,
    // and the bottom row clamps to the first note, so the first two rows are
    // the same pitch. The four tutorial dots then spell C E G C.
    const double cell = editorPageW() / 16.0;
    const double screenH = cell * 9.0;
    double yy = std::fmod(y, screenH);
    if (yy < 0) yy += screenH;
    int slot = (int)std::floor(yy / cell) - 1;
    if (slot < 0) slot = 0;
    const int major[] = {60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77, 79, 81, 83, 84};
    int midi = major[slot % 15];
    auto it = app.detail->processes.find("Platformer_ScaleOfTheWorld");
    if (it == app.detail->processes.end() || it->second.type != Value::Type::Table || !it->second.table) return midi;
    Value scales = it->second.table->get(Value::string("scaleList"));
    int si = (int)it->second.table->get(Value::string("currentScaleIndex")).asNumber();
    if (scales.type != Value::Type::Table || !scales.table) return midi;
    Value scale = scales.table->get(Value::integer(si));
    if (scale.type != Value::Type::Table || !scale.table) return midi;
    Value list = scale.table->get(Value::string("noteList"));
    if (list.type != Value::Type::Table || !list.table) return midi;
    int count = 0;
    while (!list.table->get(Value::integer(count)).isNull()) ++count;
    if (count <= 0) return midi;
    slot %= count;
    int fromScale = (int)list.table->get(Value::integer(slot)).asNumber();
    int transpose = (int)it->second.table->get(Value::string("transposeValue")).asNumber();
    if (fromScale <= 0) return midi;
    return fromScale + transpose;
}

void playSequencedNotes(App& app, int step) {
    if (!inEditor(app)) return;
    const auto& samples = editorNoteSamples(app);
    if (samples.empty()) return;
    pinPlacedNotes(app);
    int preview = stampPreviewId(app);
    const double page = editorPageW();
    const double cell = page / 16.0;
    for (auto& e : app.detail->entities) {
        auto& rec = *e.second;
        if (!rec.alive || rec.collected || e.first == preview) continue;
        if (rec.type.find("Melody") == std::string::npos && rec.type.find("Note") == std::string::npos) continue;
        if (!rec.placed) continue;
        double x = 0, y = 0;
        bool have = false;
        if (!rec.bodies.empty()) {
            x = rec.bodies[0].x;
            y = rec.bodies[0].y;
            have = true;
        } else if (rec.behavior.type == Value::Type::Table && rec.behavior.table) {
            Value cd = rec.behavior.table->get(Value::string("configureData"));
            if (cd.type == Value::Type::Table && cd.table) {
                x = cd.table->get(Value::string("posX")).asNumber();
                y = cd.table->get(Value::string("posY")).asNumber();
                have = true;
            }
        }
        if (rec.placed) {
            x = rec.placedX;
            y = rec.placedY;
            have = true;
        }
        if (!have) continue;
        double origin = std::floor(x / page) * page;
        int col = (int)std::floor((x - origin) / cell);
        if (col < 0) col = 0;
        if (col > 15) col = 15;
        if ((col * 2) % 32 != step) continue;
        int midi = editorPitch(app, y);
        int sampleMidi = samples.front().first;
        std::string path = samples.front().second;
        int best = std::abs(sampleMidi - midi);
        for (auto& s : samples) {
            int dist = std::abs(s.first - midi);
            bool softer = dist == best && s.second.find("V1.") != std::string::npos && path.find("V1.") == std::string::npos;
            if (dist < best || softer) {
                best = dist;
                sampleMidi = s.first;
                path = s.second;
            }
        }
        if (!app.detail->sounds.count(path)) {
            auto bytes = app.vfs.read(path);
            if (bytes) app.detail->sounds[path] = app.audio.decode(bytes->data(), bytes->size());
        }
        auto snd = app.detail->sounds.find(path);
        if (snd == app.detail->sounds.end() || snd->second.mono.empty()) continue;
        app.audio.play(snd->second, 60 + (midi - sampleMidi), 0.75f, 0);
    }
}

void hostFrame(App& app, double dtMs) {
    if (!app.detail) return;
    app.frame++;
    // The player is created from update() on tick 2, after this runs. SW has to
    // already be the page scale or the ball and its sticky speed stay at the
    // campaign size on a page that is only 39 units wide.
    app.vm.setGlobal("SW", Value::floating(editorPageW() / 64.0));
    if (!app.detail->paused) app.detail->simMs += dtMs;
    if (app.detail->seqRunning && !app.detail->paused) {
        app.detail->seqAcc += dtMs;
        int guard = 0;
        while (app.detail->seqAcc >= kSeqMsPerStep && guard++ < 8) {
            app.detail->seqAcc -= kSeqMsPerStep;
            app.detail->seqStep = app.detail->seqStep < 0 ? 0 : (app.detail->seqStep + 1) % 32;
            if (app.detail->seqStep < 0 || app.detail->seqStep >= (int)app.detail->seqTriggers.size()) continue;
            auto acts = app.detail->seqTriggers[app.detail->seqStep];
            for (auto& act : acts) {
                if (act.type != Value::Type::Native || !act.native) continue;
                auto it = act.native->fields.find("execute");
                if (it == act.native->fields.end() || it->second.type != Value::Type::Func) continue;
                app.vm.call(it->second, {}, act);
            }
            playSequencedNotes(app, app.detail->seqStep);
        }
    }
    ensureScreenEntities(app);
    stepPhysics(app, dtMs);
    dispatchEntityContacts(app);
    nudgeRespawn(app);
    collectNotes(app);
    for (auto& anim : app.detail->anims) {
        if (!anim.playing || anim.frames.size() < 2) continue;
        anim.acc += dtMs;
        if (anim.acc > 80) {
            anim.acc = 0;
            if (anim.cur + 1 >= (int)anim.frames.size()) {
                if (anim.once) anim.playing = false;
                else anim.cur = 0;
            } else anim.cur++;
        }
    }
    app.draw.addClear(0.04f, 0.045f, 0.07f, 1.f);
    pumpProcessInits(app);
    std::vector<Value> stack = app.detail->stack;
    if (stack.empty() && !app.detail->active.isNull()) stack.push_back(app.detail->active);
    if (app.detail->modal && !stack.empty()) stack = {stack.back()};
    editorCursor(app, dtMs, 0);
    for (auto& proc : stack) {
        callMethod(app, proc, "update", {Value::floating(dtMs)});
        if (proc.type == Value::Type::Table && proc.table && !proc.table->get(Value::string("cursorTool")).isNull())
            editorCursor(app, dtMs, 1);
    }
    std::vector<int> entIds;
    entIds.reserve(app.detail->entities.size());
    for (auto& e : app.detail->entities)
        if (e.second->alive) entIds.push_back(e.first);
    for (int id : entIds) {
        auto it = app.detail->entities.find(id);
        if (it == app.detail->entities.end() || !it->second->alive || !it->second->enabled) continue;
        Value ent = entityValue(app, id);
        callMethod(app, ent, "update", {Value::floating(dtMs)});
        callMethod(app, ent, "postUpdate", {Value::floating(dtMs)});
    }
    followPlayScreen(app);
    stack = app.detail->stack.empty() ? stack : app.detail->stack;
    for (auto& proc : stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        Value camera = proc.table->get(Value::string("camera"));
        if (!camera.isNull()) callMethod(app, camera, "update", {Value::floating(dtMs)});
    }
    followEditorScreen(app);
    pumpProcessInits(app);
    stack = app.detail->stack.empty() ? stack : app.detail->stack;
    // Collision boxes sit under the script draw. A clear here used to erase it.
    drawWorldBodies(app);
    for (auto& proc : stack) callMethod(app, proc, "preDraw", {});
    drawScriptedPlayers(app);
    for (auto& proc : stack) callMethod(app, proc, "draw", {});
    if (app.detail->drawEntities) {
        for (int id : entIds) {
            auto it = app.detail->entities.find(id);
            if (it == app.detail->entities.end() || !it->second->alive || !it->second->enabled) continue;
            Value ent = entityValue(app, id);
            Value drawFn = app.vm.memberGet(ent, "draw");
            if (callableValue(drawFn)) app.vm.call(drawFn, {}, ent);
            else if (it->second->behavior.type == Value::Type::Table && it->second->behavior.table &&
                     it->second->behavior.table->get(Value::string("_isSauceBase")).truthy())
                redrawSauceBase(app, it->second->behavior);
        }
    }
    placeEditorGhosts(app);
    drawEditorGrid(app);
    double savedZ = app.detail->camZ;
    bool widenStats = false;
    for (auto& proc : stack) {
        if (proc.type != Value::Type::Table || !proc.table) continue;
        if (proc.table->get(Value::string("TEXT_TITLE_HEIGHT")).isNull()) continue;
        double scrW = proc.table->get(Value::string("scrWidth")).asNumber();
        if (scrW > 50.0) {
            widenStats = true;
            app.detail->camZ = scrW / (4.0 * 0.44721359);
        }
    }
    for (auto& proc : stack) callMethod(app, proc, "postDraw", {});
    if (widenStats) app.detail->camZ = savedZ;
    for (size_t i = 1; i < app.detail->lists.size(); ++i) {
        auto& list = app.detail->lists[i];
        if (list.staticCapture) {
            if (!list.consumed && !list.tris.empty()) {
                float sl, sr, sb, st;
                viewRect(app, sl, sr, sb, st);
                for (auto& t : list.tris)
                    app.draw.addTriangles(t.tex, {t.v[0], t.v[1], t.v[2]}, sl, sr, sb, st);
            }
            list.dirty = false;
            list.consumed = false;
            continue;
        }
        if (list.dirty && !list.consumed) {
            for (auto& t : list.tris)
                app.draw.addTriangles(t.tex, {t.v[0], t.v[1], t.v[2]}, t.left, t.right, t.bottom, t.top);
            list.tris.clear();
        }
        list.dirty = false;
        list.consumed = false;
    }
    editorCursor(app, dtMs, 2);
    float left, right, bottom, top;
    viewRect(app, left, right, bottom, top);
    drawScreenChrome(app, left, right, bottom, top);
    if (!app.headless && app.draw.ready()) app.draw.flush(app.screenW, app.screenH, left, right, bottom, top);
    else app.draw.clearCommands();
}

void hostKey(App& app, int scancode, bool down) {
    if (!app.detail) return;
    struct Map {
        int scan;
        const char* name;
        const char* also;
    };
    const Map maps[] = {
        {SDL_SCANCODE_UP, "KEYBOARD_UP", "JOYSTICK0_UP"},
        {SDL_SCANCODE_DOWN, "KEYBOARD_DOWN", "JOYSTICK0_DOWN"},
        {SDL_SCANCODE_LEFT, "KEYBOARD_LEFT", "JOYSTICK0_LEFT"},
        {SDL_SCANCODE_RIGHT, "KEYBOARD_RIGHT", "JOYSTICK0_RIGHT"},
        {SDL_SCANCODE_W, "KEYBOARD_W", "JOYSTICK0_UP"},
        {SDL_SCANCODE_S, "KEYBOARD_S", "JOYSTICK0_DOWN"},
        {SDL_SCANCODE_A, "KEYBOARD_A", "JOYSTICK0_LEFT"},
        {SDL_SCANCODE_D, "KEYBOARD_D", "JOYSTICK0_RIGHT"},
        {SDL_SCANCODE_RETURN, "KEYBOARD_ENTER", "JOYSTICK0_CROSS"},
        {SDL_SCANCODE_SPACE, "KEYBOARD_SPACE", "JOYSTICK0_ACCEPT"},
        {SDL_SCANCODE_ESCAPE, "KEYBOARD_ESCAPE", "JOYSTICK0_CIRCLE"},
        {SDL_SCANCODE_Z, "KEYBOARD_Z", "JOYSTICK0_CROSS"},
        {SDL_SCANCODE_X, "KEYBOARD_X", nullptr},
        {SDL_SCANCODE_LSHIFT, "KEYBOARD_LEFTSHIFT", nullptr},
        {SDL_SCANCODE_RSHIFT, "KEYBOARD_RIGHTSHIFT", nullptr},
        {SDL_SCANCODE_LCTRL, "KEYBOARD_LEFTCONTROL", nullptr},
        {SDL_SCANCODE_LALT, "KEYBOARD_LEFTALT", nullptr},
        {SDL_SCANCODE_F1, "KEYBOARD_F1", nullptr},
    };
    for (auto& m : maps) {
        if (m.scan != scancode) continue;
        setDown(app, m.name, down);
        if (m.also) setDown(app, m.also, down);
    }
    if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_Z || scancode == SDL_SCANCODE_SPACE) setDown(app, "JOYSTICK0_ACCEPT", down);
    if (scancode == SDL_SCANCODE_ESCAPE) setDown(app, "JOYSTICK0_CANCEL", down);
    if (scancode == SDL_SCANCODE_SPACE || scancode == SDL_SCANCODE_X) setDown(app, "KEYBOARD_X", down);
    if (scancode == SDL_SCANCODE_A) setDown(app, "KEYBOARD_LEFT", down);
    if (scancode == SDL_SCANCODE_D) setDown(app, "KEYBOARD_RIGHT", down);
    if (scancode == SDL_SCANCODE_W) setDown(app, "KEYBOARD_UP", down);
    if (scancode == SDL_SCANCODE_S) setDown(app, "KEYBOARD_DOWN", down);
    if (scancode == SDL_SCANCODE_GRAVE && down) app.consoleOpen = !app.consoleOpen;
    if (scancode == SDL_SCANCODE_F1 && down) app.consoleOpen = !app.consoleOpen;
    if (scancode == SDL_SCANCODE_F2 && down) app.helpOpen = !app.helpOpen;
    if (scancode == SDL_SCANCODE_F3 && down) launchEditorTutorial(app);
    if (scancode == SDL_SCANCODE_J) setDown(app, "JOYSTICK0_RS_LEFT", down);
    if (scancode == SDL_SCANCODE_L) setDown(app, "JOYSTICK0_RS_RIGHT", down);
    if (scancode == SDL_SCANCODE_I) setDown(app, "JOYSTICK0_RS_UP", down);
    if (scancode == SDL_SCANCODE_K) setDown(app, "JOYSTICK0_RS_DOWN", down);
    if (scancode == SDL_SCANCODE_Q) setDown(app, "JOYSTICK0_L1", down);
    if (scancode == SDL_SCANCODE_E) setDown(app, "JOYSTICK0_R1", down);
    if (!app.detail->stack.empty()) {
        const char* pressed = nullptr;
        if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_Z || scancode == SDL_SCANCODE_SPACE) pressed = "JOYSTICK0_ACCEPT";
        else if (scancode == SDL_SCANCODE_ESCAPE) pressed = "JOYSTICK0_CANCEL";
        else if (scancode == SDL_SCANCODE_UP || scancode == SDL_SCANCODE_W) pressed = "JOYSTICK0_UP";
        else if (scancode == SDL_SCANCODE_DOWN || scancode == SDL_SCANCODE_S) pressed = "JOYSTICK0_DOWN";
        else if (scancode == SDL_SCANCODE_LEFT || scancode == SDL_SCANCODE_A) pressed = "JOYSTICK0_LEFT";
        else if (scancode == SDL_SCANCODE_RIGHT || scancode == SDL_SCANCODE_D) pressed = "JOYSTICK0_RIGHT";
        else if (scancode == SDL_SCANCODE_Q) pressed = "JOYSTICK0_L1";
        else if (scancode == SDL_SCANCODE_E) pressed = "JOYSTICK0_R1";
        bool cross = scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_Z || scancode == SDL_SCANCODE_SPACE;
        if (cross && down) editorArmPlace(app);
        if (pressed) dispatchProcessKey(app, pressed, down);
        if (cross) dispatchProcessKey(app, "JOYSTICK0_CROSS", down);
        if (cross && down) editorDropNote(app);
    }
    const char* typed = nullptr;
    if (scancode == SDL_SCANCODE_X || scancode == SDL_SCANCODE_SPACE) typed = "KEYBOARD_X";
    else if (scancode == SDL_SCANCODE_UP || scancode == SDL_SCANCODE_W) typed = "KEYBOARD_UP";
    else if (scancode == SDL_SCANCODE_DOWN || scancode == SDL_SCANCODE_S) typed = "KEYBOARD_DOWN";
    else if (scancode == SDL_SCANCODE_LEFT || scancode == SDL_SCANCODE_A) typed = "KEYBOARD_LEFT";
    else if (scancode == SDL_SCANCODE_RIGHT || scancode == SDL_SCANCODE_D) typed = "KEYBOARD_RIGHT";
    else if (scancode == SDL_SCANCODE_Z) typed = "KEYBOARD_Z";
    else if (scancode == SDL_SCANCODE_RETURN) typed = "KEYBOARD_ENTER";
    else if (scancode == SDL_SCANCODE_ESCAPE) typed = "KEYBOARD_ESCAPE";
    if (typed) dispatchEntityKey(app, typed, down);
}

void hostPadButton(App& app, int button, bool down) {
    struct Map {
        int button;
        const char* name;
    };
    const Map maps[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, "JOYSTICK0_UP"},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "JOYSTICK0_DOWN"},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "JOYSTICK0_LEFT"},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "JOYSTICK0_RIGHT"},
        {SDL_GAMEPAD_BUTTON_SOUTH, "JOYSTICK0_CROSS"},
        {SDL_GAMEPAD_BUTTON_EAST, "JOYSTICK0_CIRCLE"},
        {SDL_GAMEPAD_BUTTON_WEST, "JOYSTICK0_SQUARE"},
        {SDL_GAMEPAD_BUTTON_NORTH, "JOYSTICK0_TRIANGLE"},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "JOYSTICK0_L1"},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "JOYSTICK0_R1"},
        {SDL_GAMEPAD_BUTTON_START, "JOYSTICK0_START"},
        {SDL_GAMEPAD_BUTTON_BACK, "JOYSTICK0_SELECT"},
    };
    const char* pressed = nullptr;
    for (auto& m : maps)
        if (m.button == button) {
            setDown(app, m.name, down);
            pressed = m.name;
        }
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
        setDown(app, "JOYSTICK0_ACCEPT", down);
        setDown(app, "JOYSTICK0_BUTTON0", down);
        setDown(app, "KEYBOARD_X", down);
        pressed = "JOYSTICK0_ACCEPT";
        dispatchEntityKey(app, "KEYBOARD_X", down);
    }
    if (button == SDL_GAMEPAD_BUTTON_WEST || button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
        setDown(app, "JOYSTICK0_BUTTON2", down);
        setDown(app, "KEYBOARD_Z", down);
    }
    if (button == SDL_GAMEPAD_BUTTON_EAST) {
        setDown(app, "JOYSTICK0_CANCEL", down);
        pressed = "JOYSTICK0_CANCEL";
    }
    if (button == SDL_GAMEPAD_BUTTON_SOUTH && down) editorArmPlace(app);
    if (pressed) dispatchProcessKey(app, pressed, down);
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) dispatchProcessKey(app, "JOYSTICK0_CROSS", down);
    if (button == SDL_GAMEPAD_BUTTON_SOUTH && down) editorDropNote(app);
}

void hostPadAxis(App& app, float x, float y, float rx, float ry) {
    if (!app.detail) return;
    app.detail->padX = x;
    app.detail->padY = y;
    app.detail->padRX = rx;
    app.detail->padRY = ry;
}

int hostSelfTest() {
    VM vm;
    int fails = 0;
    vm.log = [&](const std::string& s) {
        std::cerr << s << "\n";
        ++fails;
    };
    const char* code = R"(
        global g = 1;
        global f = function() {
            local r = g;
            g = 2;
            return r;
        };
        global hoist = f();
        global g2 = g;
        global o = { v = 3, get = function() { return this.v; } };
        global got = o.get();
        global colonFn = function() { return this.v; };
        global colonGot = o:colonFn();
        global div = 7/2;
        global exists0 = ?0;
        global missingNull = !?null;
        global sum = 0;
        global tab = { a = 1, b = 2 };
        tab.a = null;
        foreach (k and v in tab) { global sum; sum = sum + v; }
        global cat = "a" + 1;
        global acc = 0;
        for (i = 0; i < 4; i = i + 1) { global acc; acc = acc + i; }
        global implicit = function() { 41; };
        global implicitGot = implicit();
        global noImplicit = function() { local x = 1; };
        global noImplicitGot = noImplicit();
    )";
    if (!vm.execute(code, "selftest")) return 1;
    auto expectInt = [&](const char* name, int64_t v) {
        Value got = vm.getGlobal(name);
        if (got.type != Value::Type::Int || got.i != v) {
            std::cerr << name << " expected " << v << " got " << vm.stringify(got) << "\n";
            ++fails;
        }
    };
    auto expectNull = [&](const char* name) {
        if (!vm.getGlobal(name).isNull()) {
            std::cerr << name << " expected null\n";
            ++fails;
        }
    };
    expectNull("hoist");
    expectInt("g2", 1);
    expectInt("got", 3);
    expectInt("colonGot", 3);
    expectInt("div", 3);
    expectInt("exists0", 1);
    expectInt("missingNull", 1);
    expectInt("sum", 2);
    expectInt("acc", 6);
    expectInt("implicitGot", 41);
    expectNull("noImplicitGot");
    if (vm.getGlobal("cat").str != "a1") {
        std::cerr << "cat mismatch\n";
        ++fails;
    }
    return fails ? 1 : 0;
}
