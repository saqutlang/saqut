// rc-opt rule C: "move at the last use" (docs/heavyir-lowering.md "rc-opt", DECISIONS.md K-110).
// Called by rcOpt (RcOpt.cpp) once per function after the rules A and B.
#pragma once

#include "heavyir/RcOpt.h"

namespace saqut::hir {

// Deletes `retain A ... release V` pairs where A is V or an alias of it and the count V held can
// travel with A's single moving use. Counts the deleted pairs in `stats.moved`.
void moveRetains(Function &function, RcOptStats &stats);

} // namespace saqut::hir
