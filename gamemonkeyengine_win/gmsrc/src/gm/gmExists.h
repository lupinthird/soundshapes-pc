/*
  See Copyright Notice in gmMachine.h
*/

#ifndef _GMEXISTS_H_
#define _GMEXISTS_H_

#include <string>

// Rewrite Sound Shapes prefix `?expr` to `__ss_exists(expr)`.
// `!?expr` is left as `!__ss_exists(expr)`.
// Returns true when a_out differs from a_source.
bool gmRewriteExists(const char* a_source, std::string& a_out);

#endif // _GMEXISTS_H_
