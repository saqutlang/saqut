// Internal to the HeavyIR verifier: the checks over the whole control flow graph of a function.
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/VerifierReport.h"

namespace saqut::hir::verification {

// every uninit $variable is initialized exactly once before any use (VerifierAssignment.cpp)
void verifyDefiniteAssignment(Report &report, const Function &function);

// array_new_uninit / string_new_uninit are filled before anything else sees them
// (VerifierUninitializedFill.cpp)
void verifyUninitializedFill(Report &report, const Function &function);

} // namespace saqut::hir::verification
