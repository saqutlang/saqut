// The body of one function in .hir text.
#pragma once

#include "heavyir/PrinterNames.h"

namespace saqut::hir::printing {

// the "var" lines and the blocks between the braces
void printBody(std::string &out, const Function *function, ValueNames &names);

} // namespace saqut::hir::printing
