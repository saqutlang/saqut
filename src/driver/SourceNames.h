// The names the functions of a program have in its source, by symbol name.
#pragma once

#include "backend/PerfMap.h"
#include "heavyir/HIR.h"

namespace saqut::driver {

// Functions the compiler made for itself have no source name and are not listed.
backend::SourceNames sourceNames(const hir::Module &module);

} // namespace saqut::driver
