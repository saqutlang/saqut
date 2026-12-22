// The .hir text of literals, names and locations.
#pragma once

#include "heavyir/HIR.h"

#include <string>

namespace saqut::hir::printing {

// a quoted string literal
std::string escape(const std::string &s);
std::string fmtInt(const ConstInt *c);
std::string fmtFloat(double d);
// can the name be written as it is
bool nameOk(const std::string &s);
// "  @file:line:column", empty without a location
std::string locStr(const SrcLoc &l);

} // namespace saqut::hir::printing
