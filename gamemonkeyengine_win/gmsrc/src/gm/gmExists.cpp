/*
  See Copyright Notice in gmMachine.h

  Sound Shapes scripts use prefix `?` (value is not null) and `!?` (value is
  null). The 1.29.4 grammar has neither token. Rewrite `?expr` to a call of
  the native `__ss_exists` before the Bison 1.24 parser runs.
*/

#include "gmExists.h"

namespace {

struct Scan {
  const char* s;
  size_t i;
  size_t n;
  std::string& out;
  bool rewrote;

  char at(size_t k) const { return k < n ? s[k] : 0; }
};

bool isIdentStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentCont(char c) {
  return isIdentStart(c) || (c >= '0' && c <= '9');
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isHex(char c) {
  return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

void skipWsAndComments(Scan& sc) {
  for (;;) {
    if (sc.i >= sc.n) return;
    char c = sc.at(sc.i);
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') {
      ++sc.i;
      continue;
    }
    if (c == '/' && sc.at(sc.i + 1) == '/') {
      sc.i += 2;
      while (sc.i < sc.n && sc.at(sc.i) != '\n') ++sc.i;
      continue;
    }
    if (c == '/' && sc.at(sc.i + 1) == '*') {
      sc.i += 2;
      while (sc.i + 1 < sc.n && !(sc.at(sc.i) == '*' && sc.at(sc.i + 1) == '/')) ++sc.i;
      if (sc.i + 1 < sc.n) sc.i += 2;
      else sc.i = sc.n;
      continue;
    }
    return;
  }
}

bool copyLineComment(Scan& sc) {
  if (!(sc.at(sc.i) == '/' && sc.at(sc.i + 1) == '/')) return false;
  sc.out.push_back('/');
  sc.out.push_back('/');
  sc.i += 2;
  while (sc.i < sc.n && sc.at(sc.i) != '\n') sc.out.push_back(sc.s[sc.i++]);
  if (sc.i < sc.n && sc.at(sc.i) == '\n') sc.out.push_back(sc.s[sc.i++]);
  return true;
}

bool copyBlockComment(Scan& sc) {
  if (!(sc.at(sc.i) == '/' && sc.at(sc.i + 1) == '*')) return false;
  sc.out.append(sc.s + sc.i, 2);
  sc.i += 2;
  while (sc.i + 1 < sc.n && !(sc.at(sc.i) == '*' && sc.at(sc.i + 1) == '/'))
    sc.out.push_back(sc.s[sc.i++]);
  if (sc.i + 1 < sc.n) {
    sc.out.append(sc.s + sc.i, 2);
    sc.i += 2;
  }
  return true;
}

bool copyQuoted(Scan& sc) {
  char q = sc.at(sc.i);
  if (q != '"' && q != '\'' && q != '`') return false;
  sc.out.push_back(q);
  ++sc.i;
  if (q == '`') {
    while (sc.i < sc.n) {
      if (sc.at(sc.i) == '`' && sc.at(sc.i + 1) == '`') {
        sc.out.append(sc.s + sc.i, 2);
        sc.i += 2;
        continue;
      }
      sc.out.push_back(sc.s[sc.i]);
      if (sc.s[sc.i++] == '`') break;
    }
    return true;
  }
  while (sc.i < sc.n) {
    if (sc.at(sc.i) == '\\' && sc.i + 1 < sc.n) {
      sc.out.append(sc.s + sc.i, 2);
      sc.i += 2;
      continue;
    }
    sc.out.push_back(sc.s[sc.i]);
    if (sc.s[sc.i++] == q) break;
  }
  return true;
}

bool copyStringOrComment(Scan& sc) {
  return copyLineComment(sc) || copyBlockComment(sc) || copyQuoted(sc);
}

void copyBalanced(Scan& sc);
bool copyUnaryBody(Scan& sc);

bool rewriteQuestion(Scan& sc) {
  size_t markOut = sc.out.size();
  size_t markI = sc.i;
  sc.out += "__ss_exists(";
  ++sc.i;
  if (!copyUnaryBody(sc)) {
    sc.out.resize(markOut);
    sc.i = markI;
    sc.out.push_back('?');
    ++sc.i;
    return false;
  }
  sc.out.push_back(')');
  sc.rewrote = true;
  return true;
}

bool copyNumber(Scan& sc) {
  if (!isDigit(sc.at(sc.i))) return false;
  if (sc.at(sc.i) == '0' && (sc.at(sc.i + 1) == 'x' || sc.at(sc.i + 1) == 'X')) {
    sc.out.append(sc.s + sc.i, 2);
    sc.i += 2;
    while (isHex(sc.at(sc.i))) sc.out.push_back(sc.s[sc.i++]);
    return true;
  }
  while (isDigit(sc.at(sc.i))) sc.out.push_back(sc.s[sc.i++]);
  if (sc.at(sc.i) == '.') {
    sc.out.push_back(sc.s[sc.i++]);
    while (isDigit(sc.at(sc.i))) sc.out.push_back(sc.s[sc.i++]);
  }
  if (sc.at(sc.i) == 'e' || sc.at(sc.i) == 'E') {
    size_t e = sc.i + 1;
    if (sc.at(e) == '+' || sc.at(e) == '-') ++e;
    if (isDigit(sc.at(e))) {
      while (sc.i < e) sc.out.push_back(sc.s[sc.i++]);
      while (isDigit(sc.at(sc.i))) sc.out.push_back(sc.s[sc.i++]);
    }
  }
  return true;
}

bool copyIdent(Scan& sc, std::string& word) {
  if (!isIdentStart(sc.at(sc.i))) return false;
  size_t begin = sc.i;
  while (isIdentCont(sc.at(sc.i))) sc.out.push_back(sc.s[sc.i++]);
  word.assign(sc.s + begin, sc.s + sc.i);
  return true;
}

bool copyArrowAsDot(Scan& sc) {
  if (!(sc.at(sc.i) == '-' && sc.at(sc.i + 1) == '>')) return false;
  sc.out.push_back('.');
  // Infix `a->f` (not prefix `->member`) marks the field so the compiler can give
  // vector2D writes the PS3's value-type semantics (gmArrowFieldPrefix).
  size_t k = sc.out.size() - 1;
  while (k > 0 && (sc.out[k - 1] == ' ' || sc.out[k - 1] == '\t' || sc.out[k - 1] == '\r' || sc.out[k - 1] == '\n')) --k;
  // `)` is excluded: `if (c) ->m = v` is a prefix arrow, and calls are not l-values.
  bool infix = k > 0 && (isIdentCont(sc.out[k - 1]) || sc.out[k - 1] == ']');
  if (infix && isIdentCont(sc.out[k - 1])) {
    size_t w = k;
    while (w > 0 && isIdentCont(sc.out[w - 1])) --w;
    const std::string prev = sc.out.substr(w, k - w);
    static const char* const keywords[] = {"return", "else", "local", "global", "member", "and", "or",
                                           "not", "in", "do", "yield", "case", nullptr};
    for (const char* const* kw = keywords; *kw; ++kw) {
      if (prev == *kw) infix = false;
    }
  }
  if (infix) {
    size_t j = sc.i + 2;
    while (sc.at(j) == ' ' || sc.at(j) == '\t') ++j;
    if (isIdentStart(sc.at(j))) {
      sc.out.append(gmArrowFieldPrefix);
      sc.i = j;
      sc.rewrote = true;
      return true;
    }
  }
  sc.i += 2;
  sc.rewrote = true;
  return true;
}

bool copyDotName(Scan& sc) {
  if (copyArrowAsDot(sc)) {
  } else if (sc.at(sc.i) == '.') {
    sc.out.push_back('.');
    ++sc.i;
  } else {
    return false;
  }
  skipWsAndComments(sc);
  std::string word;
  return copyIdent(sc, word);
}

void copyPostfix(Scan& sc) {
  for (;;) {
    skipWsAndComments(sc);
    if (sc.at(sc.i) == '.' || (sc.at(sc.i) == '-' && sc.at(sc.i + 1) == '>')) {
      size_t markOut = sc.out.size();
      size_t markI = sc.i;
      if (!copyDotName(sc)) {
        sc.out.resize(markOut);
        sc.i = markI;
        return;
      }
      continue;
    }
    if (sc.at(sc.i) == '(' || sc.at(sc.i) == '[') {
      copyBalanced(sc);
      continue;
    }
    if (sc.at(sc.i) == ':') {
      size_t j = sc.i + 1;
      while (j < sc.n && (sc.at(j) == ' ' || sc.at(j) == '\t' || sc.at(j) == '\n' || sc.at(j) == '\r')) ++j;
      if (!isIdentStart(sc.at(j))) return;
      size_t name = j;
      while (isIdentCont(sc.at(j))) ++j;
      size_t afterName = j;
      while (j < sc.n && (sc.at(j) == ' ' || sc.at(j) == '\t' || sc.at(j) == '\n' || sc.at(j) == '\r')) ++j;
      if (sc.at(j) != '(') return;
      sc.out.push_back(':');
      sc.out.append(sc.s + name, afterName - name);
      sc.i = afterName;
      skipWsAndComments(sc);
      copyBalanced(sc);
      continue;
    }
    return;
  }
}

bool copyPrimary(Scan& sc) {
  skipWsAndComments(sc);
  if (sc.i >= sc.n) return false;
  char c = sc.at(sc.i);
  if (c == '"' || c == '\'' || c == '`') return copyQuoted(sc);
  if (c == '(' || c == '{') {
    copyBalanced(sc);
    return true;
  }
  if (c == '.' || (c == '-' && sc.at(sc.i + 1) == '>')) return copyDotName(sc);
  if (isDigit(c)) return copyNumber(sc);
  if (!isIdentStart(c)) return false;

  std::string word;
  if (!copyIdent(sc, word)) return false;
  if (word == "function" || word == "table") {
    size_t markI = sc.i;
    skipWsAndComments(sc);
    if (sc.at(sc.i) == '(') {
      copyBalanced(sc);
      if (word == "function") {
        skipWsAndComments(sc);
        if (sc.at(sc.i) == '{') copyBalanced(sc);
      }
    } else {
      sc.i = markI;
    }
  }
  return true;
}

bool copyUnaryBody(Scan& sc) {
  skipWsAndComments(sc);
  if (sc.i >= sc.n) return false;
  if (sc.at(sc.i) == '?') return rewriteQuestion(sc);

  char c = sc.at(sc.i);
  bool eqNext = sc.at(sc.i + 1) == '=';
  bool arrow = c == '-' && sc.at(sc.i + 1) == '>';
  if (!arrow && (c == '!' || c == '+' || c == '-' || c == '~') && !(c != '~' && eqNext)) {
    sc.out.push_back(c);
    ++sc.i;
    return copyUnaryBody(sc);
  }
  if (!copyPrimary(sc)) return false;
  copyPostfix(sc);
  return true;
}

void copyBalanced(Scan& sc) {
  char open = sc.at(sc.i);
  char close = open == '(' ? ')' : open == '{' ? '}' : ']';
  sc.out.push_back(open);
  ++sc.i;
  int depth = 1;
  while (sc.i < sc.n && depth > 0) {
    if (copyStringOrComment(sc)) continue;
    char c = sc.at(sc.i);
    if (c == open) {
      sc.out.push_back(c);
      ++sc.i;
      ++depth;
      continue;
    }
    if (c == close) {
      sc.out.push_back(c);
      ++sc.i;
      --depth;
      continue;
    }
    if (c == '?') {
      rewriteQuestion(sc);
      continue;
    }
    if (copyArrowAsDot(sc)) continue;
    sc.out.push_back(c);
    ++sc.i;
  }
}

} // namespace

bool gmRewriteExists(const char* a_source, std::string& a_out) {
  a_out.clear();
  if (!a_source) return false;
  Scan sc{a_source, 0, 0, a_out, false};
  while (a_source[sc.n] != 0) ++sc.n;
  a_out.reserve(sc.n + 32);
  while (sc.i < sc.n) {
    if (copyStringOrComment(sc)) continue;
    if (sc.at(sc.i) == '?') {
      rewriteQuestion(sc);
      continue;
    }
    if (copyArrowAsDot(sc)) continue;
    sc.out.push_back(sc.s[sc.i++]);
  }
  return sc.rewrote;
}
