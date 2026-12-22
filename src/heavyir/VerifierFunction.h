// Internal to the HeavyIR verifier: one function with a body (debug tags, parameters, $variables,
// blocks and the checks over the whole control flow graph).
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/VerifierReport.h"

namespace saqut::hir::verification {

void verifyFunction(Report &report, TypeContext &types, const Function &function);

} // namespace saqut::hir::verification
