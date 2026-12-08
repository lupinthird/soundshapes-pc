#include "gm.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <cstddef>

namespace {

struct ScriptError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct FlowReturn {
    Value value;
};
struct FlowBreak {};
struct FlowContinue {};

struct Expr {
    int line = 1;
    virtual ~Expr() = default;
};
struct Stmt {
    int line = 1;
    virtual ~Stmt() = default;
};
using EPtr = std::shared_ptr<Expr>;
using SPtr = std::shared_ptr<Stmt>;

struct Block : Stmt {
    std::vector<SPtr> stmts;
};
struct IdentExpr : Expr {
    std::string name;
};
struct NumExpr : Expr {
    bool isFloat = false;
    int64_t i = 0;
    double f = 0;
};
struct StrExpr : Expr {
    std::string s;
};
struct ThisExpr : Expr {};
struct NullExpr : Expr {};
struct UnaryExpr : Expr {
    enum Op { Not, Neg, Plus, BitNot, Exists, Missing } op;
    EPtr e;
};
struct BinaryExpr : Expr {
    BinOp op;
    EPtr a, b;
};
struct AssignExpr : Expr {
    EPtr lhs;
    bool compound = false;
    BinOp op = BinOp::Add;
    EPtr rhs;
};
struct CallExpr : Expr {
    EPtr callee;
    std::vector<EPtr> args;
    bool asMethod = false;
};
struct ColonCallExpr : Expr {
    EPtr self;
    std::string name;
    std::vector<EPtr> args;
};
struct IndexExpr : Expr {
    EPtr base, index;
};
struct MemberExpr : Expr {
    EPtr base;
    std::string name;
    bool implicitThis = false;
};
struct FuncExpr : Expr {
    std::vector<std::string> params;
    std::shared_ptr<Block> body;
    std::string file;
};
struct TableExpr : Expr {
    struct Field {
        bool array = false;
        EPtr key;
        std::string name;
        EPtr value;
    };
    std::vector<Field> fields;
};
struct ExprStmt : Stmt {
    EPtr e;
};
struct IfStmt : Stmt {
    EPtr cond;
    std::shared_ptr<Block> thenB;
    SPtr elseS;
};
struct WhileStmt : Stmt {
    EPtr cond;
    std::shared_ptr<Block> body;
    bool doWhile = false;
};
struct ForStmt : Stmt {
    SPtr init;
    EPtr cond;
    EPtr step;
    std::shared_ptr<Block> body;
};
struct ForeachStmt : Stmt {
    std::string a, b;
    bool hasKey = false;
    EPtr table;
    std::shared_ptr<Block> body;
};
struct ReturnStmt : Stmt {
    EPtr e;
};
struct BreakStmt : Stmt {};
struct ContinueStmt : Stmt {};
struct LocalStmt : Stmt {
    std::vector<std::pair<std::string, EPtr>> vars;
};
struct GlobalStmt : Stmt {
    std::string name;
    EPtr init;
};
struct MemberDeclStmt : Stmt {
    std::string name;
};

enum class Tok {
    End, Ident, Number, String,
    LParen, RParen, LBrace, RBrace, LBrack, RBrack,
    Comma, Semi, Dot, Colon,
    Plus, Minus, Star, Slash, Percent,
    Eq, Ne, Lt, Gt, Le, Ge,
    AndAnd, OrOr, Bang, BitAnd, BitOr, BitXor, BitNot, Shl, Shr,
    Assign, PlusEq, MinusEq, StarEq, SlashEq, PercentEq,
    AndEq, OrEq, XorEq, ShlEq, ShrEq,
    Arrow, Exists, Missing,
    KwIf, KwElse, KwWhile, KwFor, KwForeach, KwBreak, KwContinue, KwReturn,
    KwFunction, KwGlobal, KwLocal, KwMember, KwAnd, KwOr, KwNot, KwNull,
    KwTrue, KwFalse, KwTable, KwThis, KwIn, KwDowhile
};

struct Token {
    Tok kind = Tok::End;
    int line = 1;
    std::string text;
    bool isFloat = false;
    int64_t i = 0;
    double f = 0;
};

class Lexer {
public:
    Lexer(std::string source, std::string file) : src_(std::move(source)), file_(std::move(file)) {}
    const std::string& file() const { return file_; }

    Token next() {
        skip();
        Token t;
        t.line = line_;
        if (pos_ >= src_.size()) return t;
        const char c = src_[pos_];
        if (c == '"' || c == '\'') return lexString(c);
        if (c == '.' && pos_ + 1 < src_.size() && isDigit(src_[pos_ + 1])) return lexNumber();
        if (isDigit(c)) return lexNumber();
        if (isIdentStart(c)) return lexIdent();
        ++pos_;
        auto take = [&](char n) {
            if (pos_ < src_.size() && src_[pos_] == n) {
                ++pos_;
                return true;
            }
            return false;
        };
        switch (c) {
        case '(': t.kind = Tok::LParen; break;
        case ')': t.kind = Tok::RParen; break;
        case '{': t.kind = Tok::LBrace; break;
        case '}': t.kind = Tok::RBrace; break;
        case '[': t.kind = Tok::LBrack; break;
        case ']': t.kind = Tok::RBrack; break;
        case ',': t.kind = Tok::Comma; break;
        case ';': t.kind = Tok::Semi; break;
        case '.': t.kind = Tok::Dot; break;
        case ':': t.kind = Tok::Colon; break;
        case '+': t.kind = take('=') ? Tok::PlusEq : Tok::Plus; break;
        case '-': t.kind = take('>') ? Tok::Arrow : take('=') ? Tok::MinusEq : Tok::Minus; break;
        case '*': t.kind = take('=') ? Tok::StarEq : Tok::Star; break;
        case '/': t.kind = take('=') ? Tok::SlashEq : Tok::Slash; break;
        case '%': t.kind = take('=') ? Tok::PercentEq : Tok::Percent; break;
        case '^': t.kind = take('=') ? Tok::XorEq : Tok::BitXor; break;
        case '~': t.kind = Tok::BitNot; break;
        case '?': t.kind = Tok::Exists; break;
        case '=': t.kind = take('=') ? Tok::Eq : Tok::Assign; break;
        case '!':
            if (take('=')) t.kind = Tok::Ne;
            else if (take('?')) t.kind = Tok::Missing;
            else t.kind = Tok::Bang;
            break;
        case '<':
            if (take('<')) t.kind = take('=') ? Tok::ShlEq : Tok::Shl;
            else if (take('=')) t.kind = Tok::Le;
            else t.kind = Tok::Lt;
            break;
        case '>':
            if (take('>')) t.kind = take('=') ? Tok::ShrEq : Tok::Shr;
            else if (take('=')) t.kind = Tok::Ge;
            else t.kind = Tok::Gt;
            break;
        case '&':
            if (take('&')) t.kind = Tok::AndAnd;
            else if (take('=')) t.kind = Tok::AndEq;
            else t.kind = Tok::BitAnd;
            break;
        case '|':
            if (take('|')) t.kind = Tok::OrOr;
            else if (take('=')) t.kind = Tok::OrEq;
            else t.kind = Tok::BitOr;
            break;
        default: throw ScriptError(where("unexpected character"));
        }
        return t;
    }

private:
    std::string src_, file_;
    size_t pos_ = 0;
    int line_ = 1;

    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    static bool isIdentStart(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
    static bool isIdent(char c) { return isIdentStart(c) || isDigit(c); }
    std::string where(const std::string& m) const { return file_ + ":" + std::to_string(line_) + ": " + m; }

    void skip() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r') {
                ++pos_;
                continue;
            }
            if (c == '\n') {
                ++pos_;
                ++line_;
                continue;
            }
            if (c == '/' && pos_ + 1 < src_.size() && src_[pos_ + 1] == '/') {
                pos_ += 2;
                while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
                continue;
            }
            if (c == '/' && pos_ + 1 < src_.size() && src_[pos_ + 1] == '*') {
                pos_ += 2;
                while (pos_ + 1 < src_.size() && !(src_[pos_] == '*' && src_[pos_ + 1] == '/')) {
                    if (src_[pos_] == '\n') ++line_;
                    ++pos_;
                }
                if (pos_ + 1 < src_.size()) pos_ += 2;
                continue;
            }
            break;
        }
    }

    Token lexNumber() {
        Token t;
        t.line = line_;
        t.kind = Tok::Number;
        const size_t start = pos_;
        if (src_[pos_] == '0' && pos_ + 1 < src_.size() && (src_[pos_ + 1] == 'x' || src_[pos_ + 1] == 'X')) {
            pos_ += 2;
            int64_t v = 0;
            bool any = false;
            while (pos_ < src_.size()) {
                char c = src_[pos_];
                int d = -1;
                if (isDigit(c)) d = c - '0';
                else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
                if (d < 0) break;
                any = true;
                v = (v << 4) + d;
                ++pos_;
            }
            if (!any) throw ScriptError(where("bad hex literal"));
            t.i = v;
            return t;
        }
        bool flt = src_[pos_] == '.';
        while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            flt = true;
            ++pos_;
            while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            flt = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && isDigit(src_[pos_])) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'f' || src_[pos_] == 'F')) {
            flt = true;
            ++pos_;
        }
        std::string text = src_.substr(start, pos_ - start);
        if (!text.empty() && (text.back() == 'f' || text.back() == 'F')) text.pop_back();
        if (flt) {
            t.isFloat = true;
            t.f = std::strtod(text.c_str(), nullptr);
        } else {
            try {
                t.i = std::stoll(text);
            } catch (...) {
                t.isFloat = true;
                t.f = std::strtod(text.c_str(), nullptr);
            }
        }
        return t;
    }

    Token lexString(char quote) {
        Token t;
        t.line = line_;
        t.kind = Tok::String;
        ++pos_;
        while (pos_ < src_.size() && src_[pos_] != quote) {
            char c = src_[pos_++];
            if (c == '\\' && pos_ < src_.size()) {
                char e = src_[pos_++];
                if (e == 'n') t.text.push_back('\n');
                else if (e == 'r') t.text.push_back('\r');
                else if (e == 't') t.text.push_back('\t');
                else t.text.push_back(e);
            } else {
                if (c == '\n') ++line_;
                t.text.push_back(c);
            }
        }
        if (pos_ >= src_.size()) throw ScriptError(where("unterminated string"));
        ++pos_;
        return t;
    }

    Token lexIdent() {
        Token t;
        t.line = line_;
        size_t start = pos_;
        while (pos_ < src_.size() && isIdent(src_[pos_])) ++pos_;
        t.text = src_.substr(start, pos_ - start);
        t.kind = Tok::Ident;
        const std::string& s = t.text;
        if (s == "if") t.kind = Tok::KwIf;
        else if (s == "else") t.kind = Tok::KwElse;
        else if (s == "while") t.kind = Tok::KwWhile;
        else if (s == "dowhile") t.kind = Tok::KwDowhile;
        else if (s == "for") t.kind = Tok::KwFor;
        else if (s == "foreach") t.kind = Tok::KwForeach;
        else if (s == "break") t.kind = Tok::KwBreak;
        else if (s == "continue") t.kind = Tok::KwContinue;
        else if (s == "return") t.kind = Tok::KwReturn;
        else if (s == "function") t.kind = Tok::KwFunction;
        else if (s == "global") t.kind = Tok::KwGlobal;
        else if (s == "local") t.kind = Tok::KwLocal;
        else if (s == "member") t.kind = Tok::KwMember;
        else if (s == "and") t.kind = Tok::KwAnd;
        else if (s == "or") t.kind = Tok::KwOr;
        else if (s == "not") t.kind = Tok::KwNot;
        else if (s == "null") t.kind = Tok::KwNull;
        else if (s == "true") t.kind = Tok::KwTrue;
        else if (s == "false") t.kind = Tok::KwFalse;
        else if (s == "table") t.kind = Tok::KwTable;
        else if (s == "this") t.kind = Tok::KwThis;
        else if (s == "in") t.kind = Tok::KwIn;
        return t;
    }
};

bool isNameTok(Tok k) {
    return k == Tok::Ident || k == Tok::KwIf || k == Tok::KwElse || k == Tok::KwWhile || k == Tok::KwFor ||
           k == Tok::KwForeach || k == Tok::KwBreak || k == Tok::KwContinue || k == Tok::KwReturn ||
           k == Tok::KwFunction || k == Tok::KwGlobal || k == Tok::KwLocal || k == Tok::KwMember ||
           k == Tok::KwAnd || k == Tok::KwOr || k == Tok::KwNot || k == Tok::KwNull || k == Tok::KwTrue ||
           k == Tok::KwFalse || k == Tok::KwTable || k == Tok::KwThis || k == Tok::KwIn || k == Tok::KwDowhile;
}

class Parser {
public:
    Parser(std::string source, std::string file) : lex_(std::move(source), std::move(file)) { bump(); }

    std::shared_ptr<Block> parseFile() {
        auto b = std::make_shared<Block>();
        while (cur_.kind != Tok::End) {
            if (accept(Tok::Semi)) continue;
            b->stmts.push_back(parseStmt());
        }
        return b;
    }

private:
    Lexer lex_;
    Token cur_, peeked_;
    bool hasPeek_ = false;

    [[noreturn]] void fail(const std::string& m) const {
        throw ScriptError(lex_.file() + ":" + std::to_string(cur_.line) + ": " + m);
    }
    void bump() {
        if (hasPeek_) {
            cur_ = peeked_;
            hasPeek_ = false;
        } else {
            cur_ = lex_.next();
        }
    }
    const Token& peek() {
        if (!hasPeek_) {
            peeked_ = lex_.next();
            hasPeek_ = true;
        }
        return peeked_;
    }
    bool accept(Tok k) {
        if (cur_.kind == k) {
            bump();
            return true;
        }
        return false;
    }
    void expect(Tok k, const char* what) {
        if (!accept(k)) fail(std::string("expected ") + what);
    }
    void finish() { accept(Tok::Semi); }

    std::shared_ptr<Block> parseBlock() {
        expect(Tok::LBrace, "'{'");
        auto b = std::make_shared<Block>();
        b->line = cur_.line;
        while (cur_.kind != Tok::RBrace && cur_.kind != Tok::End) {
            if (accept(Tok::Semi)) continue;
            b->stmts.push_back(parseStmt());
        }
        expect(Tok::RBrace, "'}'");
        return b;
    }

    SPtr parseStmt() {
        const int line = cur_.line;
        if (cur_.kind == Tok::KwIf) return parseIf();
        if (cur_.kind == Tok::KwWhile || cur_.kind == Tok::KwDowhile) {
            bool dw = cur_.kind == Tok::KwDowhile;
            bump();
            expect(Tok::LParen, "'('");
            auto cond = parseExpr();
            expect(Tok::RParen, "')'");
            auto body = parseBlock();
            auto s = std::make_shared<WhileStmt>();
            s->line = line;
            s->cond = cond;
            s->body = body;
            s->doWhile = dw;
            finish();
            return s;
        }
        if (cur_.kind == Tok::KwFor) return parseFor();
        if (cur_.kind == Tok::KwForeach) return parseForeach();
        if (cur_.kind == Tok::KwBreak) {
            bump();
            finish();
            auto s = std::make_shared<BreakStmt>();
            s->line = line;
            return s;
        }
        if (cur_.kind == Tok::KwContinue) {
            bump();
            finish();
            auto s = std::make_shared<ContinueStmt>();
            s->line = line;
            return s;
        }
        if (cur_.kind == Tok::KwReturn) {
            bump();
            auto s = std::make_shared<ReturnStmt>();
            s->line = line;
            if (cur_.kind != Tok::Semi && cur_.kind != Tok::RBrace && cur_.kind != Tok::End) s->e = parseExpr();
            finish();
            return s;
        }
        if (cur_.kind == Tok::KwLocal) {
            auto s = parseLocalBare();
            finish();
            return s;
        }
        if (cur_.kind == Tok::KwGlobal) {
            bump();
            if (!isNameTok(cur_.kind)) fail("expected name");
            auto s = std::make_shared<GlobalStmt>();
            s->line = line;
            s->name = cur_.text;
            bump();
            if (accept(Tok::Assign)) s->init = parseExpr();
            finish();
            return s;
        }
        if (cur_.kind == Tok::KwMember) {
            bump();
            if (!isNameTok(cur_.kind)) fail("expected name");
            auto s = std::make_shared<MemberDeclStmt>();
            s->line = line;
            s->name = cur_.text;
            bump();
            finish();
            return s;
        }
        auto s = std::make_shared<ExprStmt>();
        s->line = line;
        s->e = parseAssignment();
        finish();
        return s;
    }

    SPtr parseIf() {
        const int line = cur_.line;
        bump();
        expect(Tok::LParen, "'('");
        auto cond = parseExpr();
        expect(Tok::RParen, "')'");
        auto thenB = parseBlock();
        SPtr elseS;
        if (accept(Tok::KwElse)) elseS = cur_.kind == Tok::KwIf ? parseIf() : SPtr(parseBlock());
        auto s = std::make_shared<IfStmt>();
        s->line = line;
        s->cond = cond;
        s->thenB = thenB;
        s->elseS = elseS;
        finish();
        return s;
    }

    std::shared_ptr<LocalStmt> parseLocalBare() {
        const int line = cur_.line;
        bump();
        auto s = std::make_shared<LocalStmt>();
        s->line = line;
        do {
            if (!isNameTok(cur_.kind)) fail("expected name");
            std::string name = cur_.text;
            bump();
            EPtr init;
            if (accept(Tok::Assign)) init = parseExpr();
            s->vars.push_back({std::move(name), init});
        } while (accept(Tok::Comma));
        return s;
    }

    SPtr parseFor() {
        const int line = cur_.line;
        bump();
        expect(Tok::LParen, "'('");
        SPtr init;
        if (cur_.kind != Tok::Semi) {
            if (cur_.kind == Tok::KwLocal) init = parseLocalBare();
            else {
                auto es = std::make_shared<ExprStmt>();
                es->line = cur_.line;
                es->e = parseAssignment();
                init = es;
            }
        }
        expect(Tok::Semi, "';'");
        EPtr cond;
        if (cur_.kind != Tok::Semi) cond = parseExpr();
        expect(Tok::Semi, "';'");
        EPtr step;
        if (cur_.kind != Tok::RParen) step = parseAssignment();
        expect(Tok::RParen, "')'");
        auto body = parseBlock();
        auto s = std::make_shared<ForStmt>();
        s->line = line;
        s->init = init;
        s->cond = cond;
        s->step = step;
        s->body = body;
        finish();
        return s;
    }

    SPtr parseForeach() {
        const int line = cur_.line;
        bump();
        expect(Tok::LParen, "'('");
        if (!isNameTok(cur_.kind)) fail("expected name");
        std::string a = cur_.text;
        bump();
        bool hasKey = false;
        std::string b;
        if (accept(Tok::KwAnd)) {
            hasKey = true;
            if (!isNameTok(cur_.kind)) fail("expected name");
            b = cur_.text;
            bump();
        }
        expect(Tok::KwIn, "'in'");
        auto table = parseExpr();
        expect(Tok::RParen, "')'");
        auto body = parseBlock();
        auto s = std::make_shared<ForeachStmt>();
        s->line = line;
        s->a = std::move(a);
        s->b = std::move(b);
        s->hasKey = hasKey;
        s->table = table;
        s->body = body;
        finish();
        return s;
    }

    EPtr parseAssignment() {
        auto lhs = parseOr();
        BinOp op = BinOp::Add;
        bool compound = true;
        bool assign = true;
        switch (cur_.kind) {
        case Tok::Assign: compound = false; break;
        case Tok::PlusEq: op = BinOp::Add; break;
        case Tok::MinusEq: op = BinOp::Sub; break;
        case Tok::StarEq: op = BinOp::Mul; break;
        case Tok::SlashEq: op = BinOp::Div; break;
        case Tok::PercentEq: op = BinOp::Mod; break;
        case Tok::AndEq: op = BinOp::BitAnd; break;
        case Tok::OrEq: op = BinOp::BitOr; break;
        case Tok::XorEq: op = BinOp::BitXor; break;
        case Tok::ShlEq: op = BinOp::Shl; break;
        case Tok::ShrEq: op = BinOp::Shr; break;
        default: assign = false; break;
        }
        if (!assign) return lhs;
        bump();
        auto rhs = parseAssignment();
        auto a = std::make_shared<AssignExpr>();
        a->line = lhs->line;
        a->lhs = std::move(lhs);
        a->compound = compound;
        a->op = op;
        a->rhs = std::move(rhs);
        return a;
    }

    EPtr parseExpr() { return parseOr(); }

    EPtr parseOr() {
        auto e = parseAnd();
        while (cur_.kind == Tok::OrOr || cur_.kind == Tok::KwOr) {
            bump();
            e = bin(BinOp::Or, e, parseAnd());
        }
        return e;
    }
    EPtr parseAnd() {
        auto e = parseBitOr();
        while (cur_.kind == Tok::AndAnd || cur_.kind == Tok::KwAnd) {
            bump();
            e = bin(BinOp::And, e, parseBitOr());
        }
        return e;
    }
    EPtr parseBitOr() {
        auto e = parseBitXor();
        while (cur_.kind == Tok::BitOr) {
            bump();
            e = bin(BinOp::BitOr, e, parseBitXor());
        }
        return e;
    }
    EPtr parseBitXor() {
        auto e = parseBitAnd();
        while (cur_.kind == Tok::BitXor) {
            bump();
            e = bin(BinOp::BitXor, e, parseBitAnd());
        }
        return e;
    }
    EPtr parseBitAnd() {
        auto e = parseEq();
        while (cur_.kind == Tok::BitAnd) {
            bump();
            e = bin(BinOp::BitAnd, e, parseEq());
        }
        return e;
    }
    EPtr parseEq() {
        auto e = parseRel();
        while (cur_.kind == Tok::Eq || cur_.kind == Tok::Ne) {
            BinOp op = cur_.kind == Tok::Eq ? BinOp::Eq : BinOp::Ne;
            bump();
            e = bin(op, e, parseRel());
        }
        return e;
    }
    EPtr parseRel() {
        auto e = parseShift();
        for (;;) {
            BinOp op;
            if (cur_.kind == Tok::Lt) op = BinOp::Lt;
            else if (cur_.kind == Tok::Gt) op = BinOp::Gt;
            else if (cur_.kind == Tok::Le) op = BinOp::Le;
            else if (cur_.kind == Tok::Ge) op = BinOp::Ge;
            else break;
            bump();
            e = bin(op, e, parseShift());
        }
        return e;
    }
    EPtr parseShift() {
        auto e = parseAdd();
        while (cur_.kind == Tok::Shl || cur_.kind == Tok::Shr) {
            BinOp op = cur_.kind == Tok::Shl ? BinOp::Shl : BinOp::Shr;
            bump();
            e = bin(op, e, parseAdd());
        }
        return e;
    }
    EPtr parseAdd() {
        auto e = parseMul();
        while (cur_.kind == Tok::Plus || cur_.kind == Tok::Minus) {
            BinOp op = cur_.kind == Tok::Plus ? BinOp::Add : BinOp::Sub;
            bump();
            e = bin(op, e, parseMul());
        }
        return e;
    }
    EPtr parseMul() {
        auto e = parseUnary();
        while (cur_.kind == Tok::Star || cur_.kind == Tok::Slash || cur_.kind == Tok::Percent) {
            BinOp op = cur_.kind == Tok::Star ? BinOp::Mul : cur_.kind == Tok::Slash ? BinOp::Div : BinOp::Mod;
            bump();
            e = bin(op, e, parseUnary());
        }
        return e;
    }
    EPtr bin(BinOp op, EPtr a, EPtr b) {
        auto e = std::make_shared<BinaryExpr>();
        e->line = a ? a->line : 1;
        e->op = op;
        e->a = std::move(a);
        e->b = std::move(b);
        return e;
    }
    EPtr parseUnary() {
        if (cur_.kind == Tok::Bang || cur_.kind == Tok::KwNot || cur_.kind == Tok::Minus || cur_.kind == Tok::Plus ||
            cur_.kind == Tok::BitNot || cur_.kind == Tok::Exists || cur_.kind == Tok::Missing) {
            auto e = std::make_shared<UnaryExpr>();
            e->line = cur_.line;
            if (cur_.kind == Tok::Bang || cur_.kind == Tok::KwNot) e->op = UnaryExpr::Not;
            else if (cur_.kind == Tok::Minus) e->op = UnaryExpr::Neg;
            else if (cur_.kind == Tok::Plus) e->op = UnaryExpr::Plus;
            else if (cur_.kind == Tok::BitNot) e->op = UnaryExpr::BitNot;
            else if (cur_.kind == Tok::Exists) e->op = UnaryExpr::Exists;
            else e->op = UnaryExpr::Missing;
            bump();
            e->e = parseUnary();
            return e;
        }
        return parsePostfix();
    }
    EPtr parsePostfix() {
        auto e = parsePrimary();
        for (;;) {
            if (cur_.kind == Tok::LParen) {
                auto c = std::make_shared<CallExpr>();
                c->line = cur_.line;
                c->asMethod = std::dynamic_pointer_cast<MemberExpr>(e) != nullptr;
                c->callee = e;
                c->args = parseArgs();
                e = c;
            } else if (accept(Tok::LBrack)) {
                auto ix = std::make_shared<IndexExpr>();
                ix->line = e->line;
                ix->base = e;
                ix->index = parseExpr();
                expect(Tok::RBrack, "']'");
                e = ix;
            } else if (cur_.kind == Tok::Dot || cur_.kind == Tok::Arrow) {
                bump();
                if (!isNameTok(cur_.kind)) fail("expected member name");
                auto m = std::make_shared<MemberExpr>();
                m->line = e->line;
                m->base = e;
                m->name = cur_.text;
                bump();
                e = m;
            } else if (cur_.kind == Tok::Colon) {
                bump();
                if (!isNameTok(cur_.kind)) fail("expected function name");
                auto c = std::make_shared<ColonCallExpr>();
                c->line = e->line;
                c->self = e;
                c->name = cur_.text;
                bump();
                c->args = parseArgs();
                e = c;
            } else break;
        }
        return e;
    }
    std::vector<EPtr> parseArgs() {
        expect(Tok::LParen, "'('");
        std::vector<EPtr> args;
        if (cur_.kind != Tok::RParen) {
            do { args.push_back(parseExpr()); } while (accept(Tok::Comma) && cur_.kind != Tok::RParen);
        }
        expect(Tok::RParen, "')'");
        return args;
    }
    EPtr parsePrimary() {
        const int line = cur_.line;
        if (cur_.kind == Tok::Number) {
            auto e = std::make_shared<NumExpr>();
            e->line = line;
            e->isFloat = cur_.isFloat;
            e->i = cur_.i;
            e->f = cur_.f;
            bump();
            return e;
        }
        if (cur_.kind == Tok::String) {
            auto e = std::make_shared<StrExpr>();
            e->line = line;
            e->s = cur_.text;
            bump();
            return e;
        }
        if (cur_.kind == Tok::KwNull) {
            bump();
            auto e = std::make_shared<NullExpr>();
            e->line = line;
            return e;
        }
        if (cur_.kind == Tok::KwTrue || cur_.kind == Tok::KwFalse) {
            auto e = std::make_shared<NumExpr>();
            e->line = line;
            e->i = cur_.kind == Tok::KwTrue ? 1 : 0;
            bump();
            return e;
        }
        if (cur_.kind == Tok::KwThis) {
            bump();
            auto e = std::make_shared<ThisExpr>();
            e->line = line;
            return e;
        }
        if (isNameTok(cur_.kind) && cur_.kind != Tok::KwFunction && cur_.kind != Tok::KwTable) {
            auto e = std::make_shared<IdentExpr>();
            e->line = line;
            e->name = cur_.text;
            bump();
            return e;
        }
        if (cur_.kind == Tok::Dot || cur_.kind == Tok::Arrow) {
            bump();
            if (!isNameTok(cur_.kind)) fail("expected member name");
            auto m = std::make_shared<MemberExpr>();
            m->line = line;
            m->implicitThis = true;
            m->name = cur_.text;
            bump();
            return m;
        }
        if (cur_.kind == Tok::KwFunction) return parseFunction();
        if (cur_.kind == Tok::KwTable) {
            bump();
            expect(Tok::LParen, "'('");
            return parseTable(Tok::RParen);
        }
        if (cur_.kind == Tok::LBrace) {
            bump();
            return parseTable(Tok::RBrace);
        }
        if (accept(Tok::LParen)) {
            auto e = parseExpr();
            expect(Tok::RParen, "')'");
            return e;
        }
        fail("expected expression");
    }
    EPtr parseFunction() {
        const int line = cur_.line;
        bump();
        expect(Tok::LParen, "'('");
        std::vector<std::string> params;
        if (cur_.kind != Tok::RParen) {
            do {
                if (!isNameTok(cur_.kind)) fail("expected parameter");
                params.push_back(cur_.text);
                bump();
            } while (accept(Tok::Comma) && cur_.kind != Tok::RParen);
        }
        expect(Tok::RParen, "')'");
        auto body = parseBlock();
        auto e = std::make_shared<FuncExpr>();
        e->line = line;
        e->params = std::move(params);
        e->body = body;
        e->file = lex_.file();
        return e;
    }
    EPtr parseTable(Tok closer) {
        auto t = std::make_shared<TableExpr>();
        t->line = cur_.line;
        if (cur_.kind != closer) {
            do {
                TableExpr::Field field;
                if (isNameTok(cur_.kind) && cur_.kind != Tok::KwFunction && peek().kind == Tok::Assign) {
                    field.name = cur_.text;
                    bump();
                    expect(Tok::Assign, "'='");
                    field.value = parseExpr();
                } else if (cur_.kind == Tok::LBrack) {
                    bump();
                    field.key = parseExpr();
                    expect(Tok::RBrack, "']'");
                    expect(Tok::Assign, "'='");
                    field.value = parseExpr();
                } else if (cur_.kind == Tok::Dot) {
                    bump();
                    if (!isNameTok(cur_.kind)) fail("expected field name");
                    field.name = cur_.text;
                    bump();
                    expect(Tok::Assign, "'='");
                    field.value = parseExpr();
                } else {
                    field.array = true;
                    field.value = parseExpr();
                }
                t->fields.push_back(std::move(field));
            } while (accept(Tok::Comma) && cur_.kind != closer);
        }
        expect(closer, "end of table");
        return t;
    }
};

struct LocalSets {
    std::unordered_set<std::string> assigned;
    std::unordered_set<std::string> globals;
    std::unordered_set<std::string> members;
    std::unordered_set<std::string> declared;
};

void scanExpr(const Expr& e, LocalSets& o);
void scanStmt(const Stmt& s, LocalSets& o);

void scanExpr(const Expr& e, LocalSets& o) {
    if (auto a = dynamic_cast<const AssignExpr*>(&e)) {
        if (auto id = dynamic_cast<const IdentExpr*>(a->lhs.get())) o.assigned.insert(id->name);
        else if (a->lhs) scanExpr(*a->lhs, o);
        if (a->rhs) scanExpr(*a->rhs, o);
        return;
    }
    if (dynamic_cast<const FuncExpr*>(&e)) return;
    if (auto b = dynamic_cast<const BinaryExpr*>(&e)) {
        if (b->a) scanExpr(*b->a, o);
        if (b->b) scanExpr(*b->b, o);
        return;
    }
    if (auto u = dynamic_cast<const UnaryExpr*>(&e)) {
        if (u->e) scanExpr(*u->e, o);
        return;
    }
    if (auto c = dynamic_cast<const CallExpr*>(&e)) {
        if (c->callee) scanExpr(*c->callee, o);
        for (auto& a : c->args)
            if (a) scanExpr(*a, o);
        return;
    }
    if (auto c = dynamic_cast<const ColonCallExpr*>(&e)) {
        if (c->self) scanExpr(*c->self, o);
        for (auto& a : c->args)
            if (a) scanExpr(*a, o);
        return;
    }
    if (auto i = dynamic_cast<const IndexExpr*>(&e)) {
        if (i->base) scanExpr(*i->base, o);
        if (i->index) scanExpr(*i->index, o);
        return;
    }
    if (auto m = dynamic_cast<const MemberExpr*>(&e)) {
        if (m->base) scanExpr(*m->base, o);
        return;
    }
    if (auto t = dynamic_cast<const TableExpr*>(&e)) {
        for (auto& f : t->fields) {
            if (f.key) scanExpr(*f.key, o);
            if (f.value) scanExpr(*f.value, o);
        }
    }
}

void scanStmt(const Stmt& s, LocalSets& o) {
    if (auto b = dynamic_cast<const Block*>(&s)) {
        for (auto& st : b->stmts)
            if (st) scanStmt(*st, o);
        return;
    }
    if (auto e = dynamic_cast<const ExprStmt*>(&s)) {
        if (e->e) scanExpr(*e->e, o);
        return;
    }
    if (auto i = dynamic_cast<const IfStmt*>(&s)) {
        if (i->cond) scanExpr(*i->cond, o);
        if (i->thenB) scanStmt(*i->thenB, o);
        if (i->elseS) scanStmt(*i->elseS, o);
        return;
    }
    if (auto w = dynamic_cast<const WhileStmt*>(&s)) {
        if (w->cond) scanExpr(*w->cond, o);
        if (w->body) scanStmt(*w->body, o);
        return;
    }
    if (auto f = dynamic_cast<const ForStmt*>(&s)) {
        if (f->init) scanStmt(*f->init, o);
        if (f->cond) scanExpr(*f->cond, o);
        if (f->step) scanExpr(*f->step, o);
        if (f->body) scanStmt(*f->body, o);
        return;
    }
    if (auto f = dynamic_cast<const ForeachStmt*>(&s)) {
        o.declared.insert(f->a);
        if (f->hasKey) o.declared.insert(f->b);
        if (f->table) scanExpr(*f->table, o);
        if (f->body) scanStmt(*f->body, o);
        return;
    }
    if (auto r = dynamic_cast<const ReturnStmt*>(&s)) {
        if (r->e) scanExpr(*r->e, o);
        return;
    }
    if (auto l = dynamic_cast<const LocalStmt*>(&s)) {
        for (auto& v : l->vars) {
            o.declared.insert(v.first);
            if (v.second) scanExpr(*v.second, o);
        }
        return;
    }
    if (auto g = dynamic_cast<const GlobalStmt*>(&s)) {
        o.globals.insert(g->name);
        if (g->init) scanExpr(*g->init, o);
        return;
    }
    if (auto m = dynamic_cast<const MemberDeclStmt*>(&s)) o.members.insert(m->name);
}

std::shared_ptr<Block> parseSource(const std::string& code, const std::string& file) {
    return Parser(code, file).parseFile();
}

bool bothInt(const Value& a, const Value& b) { return a.type == Value::Type::Int && b.type == Value::Type::Int; }
bool isNum(const Value& v) { return v.type == Value::Type::Int || v.type == Value::Type::Float || v.type == Value::Type::Null; }

bool valuesEqual(const Value& a, const Value& b) {
    if (a.type == Value::Type::Null || b.type == Value::Type::Null) return a.type == b.type;
    if (isNum(a) && isNum(b)) return a.asNumber() == b.asNumber();
    if (a.type == Value::Type::Str && b.type == Value::Type::Str) return a.str == b.str;
    if (a.type == Value::Type::Table && b.type == Value::Type::Table) return a.table.get() == b.table.get();
    if (a.type == Value::Type::Func && b.type == Value::Type::Func) return a.func.get() == b.func.get();
    if (a.type == Value::Type::Native && b.type == Value::Type::Native) return a.native.get() == b.native.get();
    return false;
}

struct DepthGuard {
    VM& vm;
    explicit DepthGuard(VM& v) : vm(v) {
        if (++vm.callDepth > vm.maxCallDepth) throw ScriptError("script call depth exceeded");
    }
    ~DepthGuard() { --vm.callDepth; }
};

Value evalExpr(VM& vm, const Expr& e);
void execStmt(VM& vm, const Stmt& s);
Value execBlock(VM& vm, const Block& b);

ExecFrame& frame(VM& vm) { return vm.stack.back(); }

Value readName(VM& vm, const std::string& name) {
    ExecFrame& fr = frame(vm);
    if (fr.members.count(name)) return vm.memberGet(fr.ths, name);
    if (fr.forcedGlobal.count(name)) {
        auto it = vm.globals.find(name);
        return it == vm.globals.end() ? Value::nul() : it->second;
    }
    auto it = fr.locals.find(name);
    if (it != fr.locals.end()) return it->second;
    auto git = vm.globals.find(name);
    return git == vm.globals.end() ? Value::nul() : git->second;
}

void writeName(VM& vm, const std::string& name, const Value& v) {
    ExecFrame& fr = frame(vm);
    if (fr.members.count(name)) {
        vm.memberSet(fr.ths, name, v);
        return;
    }
    if (fr.forcedGlobal.count(name)) {
        vm.globals[name] = v;
        return;
    }
    if (fr.locals.count(name)) {
        fr.locals[name] = v;
        return;
    }
    fr.locals[name] = v;
}

Value indexGet(VM& vm, const Value& base, const Value& key) {
    if (base.type == Value::Type::Table && base.table) return base.table->get(key);
    if (base.type == Value::Type::Native && base.native && base.native->getter) {
        std::string name = key.type == Value::Type::Str ? key.str : vm.stringify(key);
        return base.native->getter(vm, base, name);
    }
    return Value::nul();
}

void indexSet(VM& vm, const Value& base, const Value& key, const Value& v) {
    if (base.type == Value::Type::Table && base.table) {
        base.table->set(key, v);
        return;
    }
    if (base.type == Value::Type::Native && base.native && base.native->setter) {
        std::string name = key.type == Value::Type::Str ? key.str : vm.stringify(key);
        base.native->setter(vm, base, name, v);
    }
}

Value evalBinary(VM& vm, BinOp op, const Value& a, const Value& b) {
    if (a.type == Value::Type::Native && a.native && a.native->binaryOp) {
        Value out;
        if (a.native->binaryOp(vm, op, a, b, false, out)) return out;
    }
    if (b.type == Value::Type::Native && b.native && b.native->binaryOp) {
        Value out;
        if (b.native->binaryOp(vm, op, b, a, true, out)) return out;
    }
    if (op == BinOp::And) return Value::boolean(a.truthy() && b.truthy());
    if (op == BinOp::Or) return Value::boolean(a.truthy() || b.truthy());
    if (op == BinOp::Add && (a.type == Value::Type::Str || b.type == Value::Type::Str))
        return Value::string(vm.stringify(a) + vm.stringify(b));
    if (op == BinOp::Eq) return Value::boolean(valuesEqual(a, b));
    if (op == BinOp::Ne) return Value::boolean(!valuesEqual(a, b));
    if (a.type == Value::Type::Str || b.type == Value::Type::Str) {
        const std::string as = vm.stringify(a), bs = vm.stringify(b);
        if (op == BinOp::Lt) return Value::boolean(as < bs);
        if (op == BinOp::Gt) return Value::boolean(as > bs);
        if (op == BinOp::Le) return Value::boolean(as <= bs);
        if (op == BinOp::Ge) return Value::boolean(as >= bs);
    }
    const bool useInt = bothInt(a, b);
    const double da = a.asNumber(), db = b.asNumber();
    const int64_t ia = a.asInt(), ib = b.asInt();
    switch (op) {
    case BinOp::Add: return useInt ? Value::integer(ia + ib) : Value::floating(da + db);
    case BinOp::Sub: return useInt ? Value::integer(ia - ib) : Value::floating(da - db);
    case BinOp::Mul: return useInt ? Value::integer(ia * ib) : Value::floating(da * db);
    case BinOp::Div:
        if (useInt) return Value::integer(ib == 0 ? 0 : ia / ib);
        return Value::floating(db == 0 ? 0 : da / db);
    case BinOp::Mod:
        if (useInt) return Value::integer(ib == 0 ? 0 : ia % ib);
        return Value::floating(db == 0 ? 0 : std::fmod(da, db));
    case BinOp::Lt: return Value::boolean(da < db);
    case BinOp::Gt: return Value::boolean(da > db);
    case BinOp::Le: return Value::boolean(da <= db);
    case BinOp::Ge: return Value::boolean(da >= db);
    case BinOp::BitAnd: return Value::integer(ia & ib);
    case BinOp::BitOr: return Value::integer(ia | ib);
    case BinOp::BitXor: return Value::integer(ia ^ ib);
    case BinOp::Shl: return Value::integer(ia << (ib & 63));
    case BinOp::Shr: return Value::integer(ia >> (ib & 63));
    default: break;
    }
    return Value::nul();
}

std::vector<Value> evalArgs(VM& vm, const std::vector<EPtr>& args) {
    std::vector<Value> out;
    out.reserve(args.size());
    for (auto& a : args) out.push_back(a ? evalExpr(vm, *a) : Value::nul());
    return out;
}

Value evalExpr(VM& vm, const Expr& e) {
    if (!vm.stack.empty()) frame(vm).line = e.line;
    if (dynamic_cast<const NullExpr*>(&e)) return Value::nul();
    if (auto n = dynamic_cast<const NumExpr*>(&e)) return n->isFloat ? Value::floating(n->f) : Value::integer(n->i);
    if (auto s = dynamic_cast<const StrExpr*>(&e)) return Value::string(s->s);
    if (dynamic_cast<const ThisExpr*>(&e)) return vm.stack.empty() ? Value::nul() : frame(vm).ths;
    if (auto id = dynamic_cast<const IdentExpr*>(&e)) return readName(vm, id->name);
    if (auto u = dynamic_cast<const UnaryExpr*>(&e)) {
        Value v = u->e ? evalExpr(vm, *u->e) : Value::nul();
        switch (u->op) {
        case UnaryExpr::Not: return Value::boolean(!v.truthy());
        case UnaryExpr::Neg:
            if (v.type == Value::Type::Int) return Value::integer(-v.i);
            return Value::floating(-v.asNumber());
        case UnaryExpr::Plus:
            if (v.type == Value::Type::Int) return v;
            return Value::floating(v.asNumber());
        case UnaryExpr::BitNot: return Value::integer(~v.asInt());
        case UnaryExpr::Exists: return Value::boolean(!v.isNull());
        case UnaryExpr::Missing: return Value::boolean(v.isNull());
        }
    }
    if (auto b = dynamic_cast<const BinaryExpr*>(&e)) {
        if (b->op == BinOp::And) {
            Value l = evalExpr(vm, *b->a);
            if (!l.truthy()) return Value::boolean(false);
            return Value::boolean(evalExpr(vm, *b->b).truthy());
        }
        if (b->op == BinOp::Or) {
            Value l = evalExpr(vm, *b->a);
            if (l.truthy()) return Value::boolean(true);
            return Value::boolean(evalExpr(vm, *b->b).truthy());
        }
        return evalBinary(vm, b->op, evalExpr(vm, *b->a), evalExpr(vm, *b->b));
    }
    if (auto m = dynamic_cast<const MemberExpr*>(&e)) {
        Value base = m->implicitThis || !m->base ? frame(vm).ths : evalExpr(vm, *m->base);
        return vm.memberGet(base, m->name);
    }
    if (auto ix = dynamic_cast<const IndexExpr*>(&e))
        return indexGet(vm, evalExpr(vm, *ix->base), evalExpr(vm, *ix->index));
    if (auto c = dynamic_cast<const CallExpr*>(&e)) {
        Value ths;
        Value fn;
        if (c->asMethod) {
            auto mem = std::dynamic_pointer_cast<MemberExpr>(c->callee);
            Value base = mem->implicitThis || !mem->base ? frame(vm).ths : evalExpr(vm, *mem->base);
            ths = base;
            fn = vm.memberGet(base, mem->name);
        } else {
            fn = evalExpr(vm, *c->callee);
            if (fn.isNull()) {
                if (auto id = dynamic_cast<const IdentExpr*>(c->callee.get()))
                    vm.logOnce("unimplemented " + id->name);
            }
        }
        return vm.call(fn, evalArgs(vm, c->args), ths);
    }
    if (auto c = dynamic_cast<const ColonCallExpr*>(&e)) {
        Value self = evalExpr(vm, *c->self);
        Value fn = readName(vm, c->name);
        if (fn.isNull()) vm.logOnce("unimplemented " + c->name);
        return vm.call(fn, evalArgs(vm, c->args), self);
    }
    if (auto t = dynamic_cast<const TableExpr*>(&e)) {
        auto table = makeTable();
        int64_t next = 0;
        for (auto& f : t->fields) {
            Value val = f.value ? evalExpr(vm, *f.value) : Value::nul();
            if (f.array) table->set(Value::integer(next++), val);
            else if (!f.name.empty()) table->set(Value::string(f.name), val);
            else if (f.key) table->set(evalExpr(vm, *f.key), val);
        }
        return Value::makeTable(table);
    }
    if (auto f = dynamic_cast<const FuncExpr*>(&e)) {
        auto fn = std::make_shared<Function>();
        fn->params = f->params;
        fn->body = f->body;
        fn->file = f->file;
        fn->line = f->line;
        return Value::function(fn);
    }
    if (auto a = dynamic_cast<const AssignExpr*>(&e)) {
        Value rhs = evalExpr(vm, *a->rhs);
        if (a->compound) rhs = evalBinary(vm, a->op, evalExpr(vm, *a->lhs), rhs);
        if (auto id = dynamic_cast<const IdentExpr*>(a->lhs.get())) writeName(vm, id->name, rhs);
        else if (auto m = dynamic_cast<const MemberExpr*>(a->lhs.get())) {
            Value base = m->implicitThis || !m->base ? frame(vm).ths : evalExpr(vm, *m->base);
            vm.memberSet(base, m->name, rhs);
        } else if (auto ix = dynamic_cast<const IndexExpr*>(a->lhs.get())) {
            indexSet(vm, evalExpr(vm, *ix->base), evalExpr(vm, *ix->index), rhs);
        } else if (vm.log) {
            vm.log(frame(vm).file + ":" + std::to_string(e.line) + ": bad assignment target");
        }
        return rhs;
    }
    return Value::nul();
}

Value execBlock(VM& vm, const Block& b) {
    // A function with no return statement yields its last expression. Shape
    // helpers end on Video.endShape() and the caller stores that shape.
    Value last;
    bool fromExpr = false;
    for (auto& s : b.stmts) {
        if (!s) continue;
        if (auto e = dynamic_cast<const ExprStmt*>(s.get())) {
            if (!vm.stack.empty()) frame(vm).line = s->line;
            last = e->e ? evalExpr(vm, *e->e) : Value::nul();
            fromExpr = true;
        } else {
            execStmt(vm, *s);
            fromExpr = false;
        }
    }
    return fromExpr ? last : Value::nul();
}

void execStmt(VM& vm, const Stmt& s) {
    if (!vm.stack.empty()) frame(vm).line = s.line;
    if (auto b = dynamic_cast<const Block*>(&s)) {
        execBlock(vm, *b);
        return;
    }
    if (auto e = dynamic_cast<const ExprStmt*>(&s)) {
        if (e->e) evalExpr(vm, *e->e);
        return;
    }
    if (auto i = dynamic_cast<const IfStmt*>(&s)) {
        if (evalExpr(vm, *i->cond).truthy()) {
            if (i->thenB) execBlock(vm, *i->thenB);
        } else if (i->elseS) execStmt(vm, *i->elseS);
        return;
    }
    if (auto w = dynamic_cast<const WhileStmt*>(&s)) {
        if (w->doWhile) {
            for (;;) {
                try {
                    if (w->body) execBlock(vm, *w->body);
                } catch (const FlowContinue&) {
                } catch (const FlowBreak&) { break; }
                if (!w->cond || !evalExpr(vm, *w->cond).truthy()) break;
            }
        } else {
            while (w->cond && evalExpr(vm, *w->cond).truthy()) {
                try {
                    if (w->body) execBlock(vm, *w->body);
                } catch (const FlowContinue&) {
                } catch (const FlowBreak&) { break; }
            }
        }
        return;
    }
    if (auto f = dynamic_cast<const ForStmt*>(&s)) {
        if (f->init) execStmt(vm, *f->init);
        for (;;) {
            if (f->cond && !evalExpr(vm, *f->cond).truthy()) break;
            try {
                if (f->body) execBlock(vm, *f->body);
            } catch (const FlowContinue&) {
            } catch (const FlowBreak&) { break; }
            if (f->step) evalExpr(vm, *f->step);
        }
        return;
    }
    if (auto f = dynamic_cast<const ForeachStmt*>(&s)) {
        Value t = f->table ? evalExpr(vm, *f->table) : Value::nul();
        if (t.type != Value::Type::Table || !t.table) return;
        auto snap = t.table->entries;
        for (auto& ent : snap) {
            frame(vm).locals[f->a] = f->hasKey ? ent.key : ent.val;
            if (f->hasKey) frame(vm).locals[f->b] = ent.val;
            try {
                if (f->body) execBlock(vm, *f->body);
            } catch (const FlowContinue&) {
            } catch (const FlowBreak&) { break; }
        }
        return;
    }
    if (auto r = dynamic_cast<const ReturnStmt*>(&s)) {
        FlowReturn ret;
        ret.value = r->e ? evalExpr(vm, *r->e) : Value::nul();
        throw ret;
    }
    if (dynamic_cast<const BreakStmt*>(&s)) throw FlowBreak{};
    if (dynamic_cast<const ContinueStmt*>(&s)) throw FlowContinue{};
    if (auto l = dynamic_cast<const LocalStmt*>(&s)) {
        for (auto& v : l->vars) frame(vm).locals[v.first] = v.second ? evalExpr(vm, *v.second) : Value::nul();
        return;
    }
    if (auto g = dynamic_cast<const GlobalStmt*>(&s)) {
        frame(vm).forcedGlobal.insert(g->name);
        frame(vm).locals.erase(g->name);
        frame(vm).members.erase(g->name);
        if (g->init) vm.globals[g->name] = evalExpr(vm, *g->init);
        return;
    }
    if (auto m = dynamic_cast<const MemberDeclStmt*>(&s)) {
        frame(vm).members.insert(m->name);
        frame(vm).locals.erase(m->name);
    }
}

void prepareFrame(VM& vm, Function& fn, const std::vector<Value>& args, const Value& ths) {
    LocalSets sets;
    if (fn.body) scanStmt(*std::static_pointer_cast<Block>(fn.body), sets);
    ExecFrame fr;
    fr.file = fn.file;
    fr.line = fn.line;
    fr.ths = ths;
    fr.forcedGlobal = sets.globals;
    fr.members = sets.members;
    for (const auto& name : sets.assigned)
        if (!sets.globals.count(name) && !sets.members.count(name)) fr.locals[name] = Value::nul();
    for (const auto& name : sets.declared) fr.locals[name] = Value::nul();
    for (size_t i = 0; i < fn.params.size(); ++i)
        fr.locals[fn.params[i]] = i < args.size() ? args[i] : Value::nul();
    vm.stack.push_back(std::move(fr));
}

} // namespace

Value Value::nul() { return {}; }
Value Value::integer(int64_t v) {
    Value x;
    x.type = Type::Int;
    x.i = v;
    return x;
}
Value Value::floating(double v) {
    Value x;
    x.type = Type::Float;
    x.f = v;
    return x;
}
Value Value::boolean(bool v) { return integer(v ? 1 : 0); }
Value Value::string(std::string s) {
    Value x;
    x.type = Type::Str;
    x.str = std::move(s);
    return x;
}
Value Value::makeTable(std::shared_ptr<Table> t) {
    Value x;
    x.type = Type::Table;
    x.table = std::move(t);
    return x;
}
Value Value::function(std::shared_ptr<Function> fn) {
    Value x;
    x.type = Type::Func;
    x.func = std::move(fn);
    return x;
}
Value Value::makeNative(std::shared_ptr<Native> n) {
    Value x;
    x.type = Type::Native;
    x.native = std::move(n);
    return x;
}
bool Value::truthy() const {
    if (type == Type::Null) return false;
    if (type == Type::Int) return i != 0;
    if (type == Type::Float) return f != 0.0;
    return true;
}
double Value::asNumber() const {
    if (type == Type::Int) return (double)i;
    if (type == Type::Float) return f;
    if (type == Type::Str) return std::strtod(str.c_str(), nullptr);
    return 0;
}
int64_t Value::asInt() const {
    if (type == Type::Int) return i;
    if (type == Type::Float) return (int64_t)f;
    if (type == Type::Str) return std::strtoll(str.c_str(), nullptr, 10);
    return 0;
}
std::string Value::typeName() const {
    switch (type) {
    case Type::Null: return "null";
    case Type::Int: return "int";
    case Type::Float: return "float";
    case Type::Str: return "string";
    case Type::Table: return "table";
    case Type::Func: return "function";
    case Type::Native: return native ? native->typeName : "user";
    }
    return "null";
}

std::string Table::keyId(const Value& key) {
    if (key.type == Value::Type::Int) return "i" + std::to_string(key.i);
    if (key.type == Value::Type::Float) {
        if (std::isfinite(key.f) && key.f == std::floor(key.f)) return "i" + std::to_string((int64_t)key.f);
        return "f" + std::to_string(key.f);
    }
    if (key.type == Value::Type::Str) return "s" + key.str;
    if (key.type == Value::Type::Table) return "t" + std::to_string((uintptr_t)key.table.get());
    if (key.type == Value::Type::Func) return "fn" + std::to_string((uintptr_t)key.func.get());
    if (key.type == Value::Type::Native) return "n" + std::to_string((uintptr_t)key.native.get());
    return "z";
}
Value Table::get(const Value& key) const {
    auto it = index.find(keyId(key));
    if (it == index.end()) return Value::nul();
    return entries[it->second].val;
}
void Table::set(const Value& key, const Value& val) {
    const std::string id = keyId(key);
    auto it = index.find(id);
    if (val.isNull()) {
        if (it == index.end()) return;
        entries.erase(entries.begin() + (std::ptrdiff_t)it->second);
        index.clear();
        for (size_t i = 0; i < entries.size(); ++i) index[keyId(entries[i].key)] = i;
        return;
    }
    if (it != index.end()) entries[it->second].val = val;
    else {
        index[id] = entries.size();
        entries.push_back({key, val});
    }
}

std::shared_ptr<Table> makeTable() { return std::make_shared<Table>(); }
std::shared_ptr<Native> makeNative(const std::string& typeName) {
    auto n = std::make_shared<Native>();
    n->typeName = typeName;
    return n;
}

Value VM::getGlobal(const std::string& name) const {
    auto it = globals.find(name);
    return it == globals.end() ? Value::nul() : it->second;
}
void VM::setGlobal(const std::string& name, const Value& v) { globals[name] = v; }

void VM::logOnce(const std::string& message) {
    if (!loggedOnce.insert(message).second) return;
    if (log) log(message);
}

std::string VM::stringify(const Value& v) const {
    switch (v.type) {
    case Value::Type::Null: return "null";
    case Value::Type::Int: return std::to_string(v.i);
    case Value::Type::Float: {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%g", v.f);
        return buf;
    }
    case Value::Type::Str: return v.str;
    case Value::Type::Table: return "table";
    case Value::Type::Func: return "function";
    case Value::Type::Native: return v.native ? v.native->typeName : "native";
    }
    return "null";
}

Value VM::memberGet(const Value& obj, const std::string& name) {
    if (obj.type == Value::Type::Table && obj.table) {
        Value got = obj.table->get(Value::string(name));
        if (!got.isNull()) return got;
        if (missingMember) {
            Value filled = missingMember(*this, obj, name);
            if (!filled.isNull()) return filled;
        }
        return Value::nul();
    }
    if (obj.type == Value::Type::Native && obj.native) {
        if (obj.native->getter) {
            Value got = obj.native->getter(*this, obj, name);
            if (!got.isNull()) return got;
        }
        auto fit = obj.native->fields.find(name);
        if (fit != obj.native->fields.end()) return fit->second;
        auto mit = obj.native->methods.find(name);
        if (mit != obj.native->methods.end()) {
            auto bound = makeNative("function");
            bound->call = mit->second;
            bound->boundSelf = obj;
            return Value::makeNative(bound);
        }
        if (obj.native->getterFinal) return Value::nul();
        logOnce("unimplemented " + obj.native->typeName + "." + name);
        return Value::nul();
    }
    if (obj.isNull()) return Value::nul();
    logOnce("unimplemented member " + name);
    return Value::nul();
}

void VM::memberSet(const Value& obj, const std::string& name, const Value& v) {
    if (obj.type == Value::Type::Table && obj.table) {
        obj.table->set(Value::string(name), v);
        return;
    }
    if (obj.type == Value::Type::Native && obj.native) {
        if (obj.native->setter) {
            obj.native->setter(*this, obj, name, v);
            return;
        }
        obj.native->fields[name] = v;
        return;
    }
}

Value VM::call(const Value& fn, const std::vector<Value>& args, const Value& ths) {
    if (fn.type == Value::Type::Native && fn.native && fn.native->call) {
        Value self = fn.native->boundSelf.isNull() ? ths : fn.native->boundSelf;
        try {
            return fn.native->call(*this, self, args);
        } catch (const ScriptError& e) {
            if (log) log(e.what());
            return Value::nul();
        }
    }
    if (fn.type != Value::Type::Func || !fn.func || !fn.func->body) {
        std::string where;
        if (!stack.empty()) where = stack.back().file + ":" + std::to_string(stack.back().line) + " ";
        logOnce(where + "call on non-function (" + stringify(fn) + ")");
        return Value::nul();
    }
    DepthGuard guard(*this);
    prepareFrame(*this, *fn.func, args, ths);
    try {
        Value result = execBlock(*this, *std::static_pointer_cast<Block>(fn.func->body));
        stack.pop_back();
        return result;
    } catch (const FlowReturn& r) {
        stack.pop_back();
        return r.value;
    } catch (const FlowBreak&) {
        stack.pop_back();
        return Value::nul();
    } catch (const FlowContinue&) {
        stack.pop_back();
        return Value::nul();
    } catch (const ScriptError& e) {
        std::string where = fn.func->file + ":" + std::to_string(stack.empty() ? fn.func->line : stack.back().line);
        stack.pop_back();
        if (log) log(where + ": " + e.what());
        return Value::nul();
    } catch (...) {
        if (!stack.empty()) stack.pop_back();
        throw;
    }
}

bool VM::execute(const std::string& code, const std::string& filename) {
    try {
        auto block = parseSource(code, filename);
        auto fn = std::make_shared<Function>();
        fn->body = block;
        fn->file = filename;
        fn->line = 1;
        call(Value::function(fn), {});
        return true;
    } catch (const ScriptError& e) {
        if (log) log(e.what());
        return false;
    }
}
