/*
  See Copyright Notice in gmMachine.h
*/

#ifndef _GMEXISTS_H_
#define _GMEXISTS_H_

#include <string>

// Rewrite Sound Shapes prefix `?expr` to `__ss_exists(expr)`.
// `!?expr` is left as `!__ss_exists(expr)`.
// Returns true when a_out differs from a_source.
// Infix `a->f` is emitted as `a.<gmArrowFieldPrefix>f`. The parser strips the
// prefix and flags the DOT node with CTN_ARROW so assignments through it copy a
// vector2D before writing (PS3 vector2D is a value type).
#define gmArrowFieldPrefix "__ssarrow_"
#define gmArrowFieldPrefixLen 10

bool gmRewriteExists(const char* a_source, std::string& a_out);

#endif // _GMEXISTS_H_
