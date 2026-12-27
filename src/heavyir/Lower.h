// HeavyIR -> LightIR lowering. Instruction by instruction, expanded in place; control flow
// is not restructured. All LightIR instructions that come out of one HeavyIR instruction
// inherit its source location. Table: docs/heavyir-lowering.md
#pragma once

#include "heavyir/HIR.h"
#include "lightir/IR.h"

#include <memory>
#include <string>

namespace saqut::hir {

struct LowerOptions {
    // Debug information: source locations, the DWARF type model, debug tags, .saqut_debug.
    // When off, none of them reach LightIR. Type descriptors are always produced.
    bool debug = false;
    // `bench --profile` (K-146): locations, names and definition lines only; the code is the same
    // as without them.
    bool profile = false;
    // `ir --why`: locations and names only, for LLVM's optimization remarks. The code is the same.
    bool linesForRemarks = false;
    // every count of a reference says what it is (`saqut lab`); the code is the same
    bool markCounters = false;
};

// The module must be verified (verify returns empty).
std::unique_ptr<lir::Module> lower(const Module &m, const LowerOptions &opts = {});

} // namespace saqut::hir
