// Which %temporaries have to live across a block split.
#pragma once

#include "heavyir/HIR.h"
#include <unordered_set>

namespace saqut::hir::lowering {

// If a splitting instruction lies between the definition of a %temporary and a use, it is moved
// into a $variable
void collectSpills(const Block &bb, bool overflowChecked,
                   std::unordered_set<const Instruction *> &spilled);

} // namespace saqut::hir::lowering
