#include "heavyir/VerifierFunction.h"
#include "heavyir/VerifierFlow.h"
#include "heavyir/VerifierInstruction.h"
#include "heavyir/VerifierTypeRules.h"
#include "heavyir/VerifierVariables.h"

namespace saqut::hir::verification {

namespace {

// debug tags must point at existing types/fields/functions/parameters
void checkDebugTags(Report &report, const TypeContext &types, const Function &f) {
    auto E = [&](const std::string &m) { report.add("@" + f.name + ": debug: " + m); };
    if (f.dbgOwner && !types.getDef(f.dbgOwner->name))
        E("the owner type is not defined");
    if (f.dbgSelf >= 0) {
        if (f.dbgSelf >= (int)f.params.size())
            E("self parameter " + std::to_string(f.dbgSelf) + " does not exist (the function has " +
              std::to_string(f.params.size()) + " parameter(s))");
        else if (!f.dbgOwner)
            E("self is given but there is no owner type (owner)");
        else if (f.params[f.dbgSelf]->type != f.dbgOwner->type)
            E("the self parameter has type " + f.params[f.dbgSelf]->type->str() +
              ", the owner type is " + f.dbgOwner->name);
    }
}

void checkSignature(Report &report, const Function &f) {
    for (auto &p : f.params) {
        std::string why;
        if (!isWellFormed(p->type, why))
            report.at(nullptr, nullptr, "%" + p->name + ": " + why);
        if (p->owned && !p->type->hasRefs())
            report.at(nullptr, nullptr,
                      "@" + f.name + ": parameter " + std::to_string(p->index + 1) +
                          " is owned but " + p->type->str() + " contains no references");
    }
    if (f.retType->isStackBound())
        report.at(nullptr, nullptr,
                  "@" + f.name + " returns " + f.retType->str() + "; " + kStackBoundRule);
}

InstructionPositions positionsOf(const Function &f) {
    InstructionPositions positions;
    for (auto &bb : f.blocks)
        for (size_t i = 0; i < bb->insts.size(); ++i)
            positions[bb->insts[i].get()] = i;
    return positions;
}

void checkBlock(Report &report, TypeContext &types, const Function &f, const Block &bb,
                const InstructionPositions &positions) {
    bool anyTerm = false;
    for (auto &I : bb.insts)
        anyTerm |= I->isTerminator();
    if (!anyTerm)
        report.at(nullptr, &bb,
                  "block '" + bb.name + "' does not end with a terminator (ret/br/unreachable)");
    for (size_t i = 0; i < bb.insts.size(); ++i) {
        auto &I = *bb.insts[i];
        if (I.isTerminator() && i + 1 < bb.insts.size())
            report.at(bb.insts[i + 1].get(), &bb,
                      "unreachable instruction: block '" + bb.name +
                          "' already ended with a terminator");
        InstructionCheck check{report, types, &f, &bb, I, i, opName(I.op)};
        verifyInstruction(check, positions);
    }
}

} // namespace

void verifyFunction(Report &report, TypeContext &types, const Function &f) {
    report.setFunction(&f);
    checkDebugTags(report, types, f);
    checkSignature(report, f);
    verifyVariables(report, types, f);
    const InstructionPositions positions = positionsOf(f);
    for (auto &bb : f.blocks)
        checkBlock(report, types, f, *bb, positions);
    verifyDefiniteAssignment(report, f);
    verifyUninitializedFill(report, f);
}

} // namespace saqut::hir::verification
