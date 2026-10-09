#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct Table;
struct Function;
struct Native;
struct VM;

struct Value {
    enum class Type { Null, Int, Float, Str, Table, Func, Native };

    Type type = Type::Null;
    int64_t i = 0;
    double f = 0;
    std::string str;
    std::shared_ptr<Table> table;
    std::shared_ptr<Function> func;
    std::shared_ptr<Native> native;

    static Value nul();
    static Value integer(int64_t v);
    static Value floating(double v);
    static Value boolean(bool v);
    static Value string(std::string s);
    static Value makeTable(std::shared_ptr<Table> t);
    static Value function(std::shared_ptr<Function> fn);
    static Value makeNative(std::shared_ptr<Native> n);

    bool isNull() const { return type == Type::Null; }
    bool truthy() const;
    double asNumber() const;
    int64_t asInt() const;
    std::string typeName() const;
};

struct Table {
    struct Entry {
        Value key;
        Value val;
    };
    std::vector<Entry> entries;
    std::unordered_map<std::string, size_t> index;

    static std::string keyId(const Value& key);
    Value get(const Value& key) const;
    void set(const Value& key, const Value& val);
    std::shared_ptr<Table> cloneShallow() const;
};

enum class BinOp {
    Add, Sub, Mul, Div, Mod,
    Eq, Ne, Lt, Gt, Le, Ge,
    And, Or,
    BitAnd, BitOr, BitXor, Shl, Shr
};

using NativeFn = std::function<Value(VM& vm, const Value& self, const std::vector<Value>& args)>;
using NativeBin = std::function<bool(VM& vm, BinOp op, const Value& self, const Value& other, bool reversed, Value& out)>;

struct Native {
    std::string typeName = "native";
    NativeFn call;
    std::unordered_map<std::string, NativeFn> methods;
    std::unordered_map<std::string, Value> fields;
    std::function<Value(VM&, const Value& self, const std::string& name)> getter;
    std::function<void(VM&, const Value& self, const std::string& name, const Value& v)> setter;
    NativeBin binaryOp;
    std::shared_ptr<void> payload;
    int tag = 0;
    bool getterFinal = false;
    Value boundSelf;
};

struct Function {
    std::vector<std::string> params;
    std::shared_ptr<void> body;
    std::string file;
    int line = 1;
};

struct ExecFrame {
    std::unordered_map<std::string, Value> locals;
    std::unordered_set<std::string> forcedGlobal;
    std::unordered_set<std::string> members;
    Value ths;
    std::string file;
    int line = 1;
};

struct VM {
    std::unordered_map<std::string, Value> globals;
    std::function<void(const std::string&)> log;
    std::unordered_set<std::string> loggedOnce;
    std::vector<ExecFrame> stack;
    int callDepth = 0;
    int maxCallDepth = 1024;

    Value getGlobal(const std::string& name) const;
    void setGlobal(const std::string& name, const Value& v);
    bool execute(const std::string& code, const std::string& filename);
    Value call(const Value& fn, const std::vector<Value>& args, const Value& ths = {});
    std::string stringify(const Value& v) const;
    void logOnce(const std::string& message);
    // Called when a table has no field of this name. Host uses it for methods
    // the retail runtime attached to entity tables.
    std::function<Value(VM&, const Value& obj, const std::string& name)> missingMember;

    Value memberGet(const Value& obj, const std::string& name);
    void memberSet(const Value& obj, const std::string& name, const Value& v);
};

std::shared_ptr<Table> makeTable();
std::shared_ptr<Native> makeNative(const std::string& typeName);
