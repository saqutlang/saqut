// Internal to the HeavyIR verifier: the declarations of a module (types, function tables, globals,
// extern functions).
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/VerifierReport.h"

namespace saqut::hir::verification {

void verifyTypeDefinitions(Report &report, const TypeContext &types);
void verifyFunctionTables(Report &report, const TypeContext &types);
void verifyGlobals(Report &report, const Module &module);
void verifyExternFunction(Report &report, const Function &function);

} // namespace saqut::hir::verification
