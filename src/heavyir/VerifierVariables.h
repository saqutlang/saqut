// Internal to the HeavyIR verifier: the $variable declarations of a function.
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/VerifierReport.h"

namespace saqut::hir::verification {

void verifyVariables(Report &report, TypeContext &types, const Function &function);

} // namespace saqut::hir::verification
