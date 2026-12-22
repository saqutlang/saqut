// The HeavyIR verifier (hir::verify, declared in HIR.h): the module declarations first, then every
// function in order.
#include "heavyir/VerifierDeclarations.h"
#include "heavyir/VerifierFunction.h"

namespace saqut::hir {

std::vector<std::string> verify(const Module &m) {
    verification::Report report;
    // the checks of weak_new / weak_get create box types on demand
    auto &types = const_cast<TypeContext &>(m.types);
    verification::verifyTypeDefinitions(report, types);
    verification::verifyFunctionTables(report, types);
    verification::verifyGlobals(report, m);
    for (auto &f : m.functions()) {
        if (f->isExtern)
            verification::verifyExternFunction(report, *f);
        else
            verification::verifyFunction(report, types, *f);
    }
    return report.take();
}

} // namespace saqut::hir
