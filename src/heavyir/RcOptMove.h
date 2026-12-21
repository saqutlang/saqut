// rc-opt rule C: "move at the last use" (docs/heavyir-lowering.md "rc-opt", DECISIONS.md K-110).
// Called by rcOpt (RcOpt.cpp) once per function after the rules A and B.
#pragma once

#include "heavyir/CycleAnalysis.h"
#include "heavyir/RcOpt.h"

namespace saqut::hir {

// Deletes `retain A ... release V` pairs where A is V or an alias of it and the count V held can
// travel with A's single moving use. Counts the deleted pairs in `stats.moved`.
// A pair of a type that may cycle is kept: its release is the decrement that registers a cycle candidate,
// and a moved reference would leave a self-owning structure unregistered (K-110 with K-109).
void moveRetains(Function &function, const CycleAnalysis &cycles, RcOptStats &stats);

} // namespace saqut::hir
