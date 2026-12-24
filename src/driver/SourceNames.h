// The names the functions of a program have in its source, by symbol name.
#pragma once

#include "backend/PerfMap.h"
#include "heavyir/HIR.h"

namespace saqut::driver {

// Functions the compiler made for itself have no source name and are not listed.
backend::SourceNames sourceNames(const hir::Module &module);

// The same without the helpers of the standard library that it does not export: the compiler calls
// them for the user (`n as string`), who never wrote their names (`ir --why`).
backend::SourceNames publicSourceNames(const hir::Module &module);

} // namespace saqut::driver
