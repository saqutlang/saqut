#include "heavyir/VerifierVariables.h"
#include "heavyir/VerifierInstruction.h"
#include "heavyir/VerifierTypeRules.h"

namespace saqut::hir::verification {

namespace {

// Errors about one $variable: at its declaration, or else under its name
void variableError(Report &report, const Function &f, const Var &v, const std::string &m) {
    report.add(v.textLine ? Report::position(v.textLine, v.textCol) + m
                          : "@" + f.name + ": $" + v.name + ": " + m);
}

// operands of an initial instruction: only constants, %param and an EARLIER declared $variable
void checkInitializerOperands(Report &report, const Function &f, const Var &v) {
    const Instruction *I = v.initInst;
    for (auto *op : I->ops)
        if (op && op->vkind == ValueKind::Var) {
            bool earlier = false;
            for (auto &w : f.vars) {
                if (w.get() == &v)
                    break;
                if (w.get() == op)
                    earlier = true;
            }
            if (!earlier)
                report.at(I, nullptr,
                          "$" + v.name + " initializer uses $" + op->name +
                              ", which is not declared yet");
            else if (static_cast<const Var *>(op)->uninit)
                report.at(I, nullptr,
                          "$" + v.name + " initializer cannot read uninit $" + op->name +
                              " (not initialized)");
        }
}

void checkInitialInstruction(Report &report, TypeContext &types, const Function &f, const Var &v) {
    const Instruction *I = v.initInst;
    // struct_new: it moves the fields, so the result is owned
    bool owned = I->op == Op::ObjNew || I->op == Op::ArrayNew || I->op == Op::ArrayNewZero ||
                 I->op == Op::StringConcat || I->op == Op::StringNew || I->op == Op::Call ||
                 I->op == Op::StructNew;
    if (!owned)
        report.at(I, nullptr,
                  std::string("$") + v.name +
                      ": the initial instruction must return an owned (+1) result (obj_new, "
                      "array_new, array_new_zero, struct_new, string_new, string_concat, call); '" +
                      opName(I->op) + "' is not allowed");
    else if (I->type != v.type)
        report.at(I, nullptr,
                  "$" + v.name + " has type " + v.type->str() +
                      ", the initial instruction's result has type " + I->type->str());
    checkInitializerOperands(report, f, v);
    InstructionCheck check{report, types, &f, nullptr, *I, 0, opName(I->op)};
    verifyInstruction(check, {});
}

void checkInitialValue(Report &report, const Function &f, const Var &v) {
    std::string why;
    if (!v.init) {
        variableError(report, f, v, "$" + v.name + " requires an initial value");
        return;
    }
    if (v.init->vkind == ValueKind::Inst || v.init->vkind == ValueKind::Var)
        variableError(report, f, v,
                      "$" + v.name +
                          " initial value must be a constant, a %param or a string literal");
    else if (!isConstantWellTyped(v.init, why))
        variableError(report, f, v, "$" + v.name + ": " + why);
    else if (v.init->type != v.type)
        variableError(report, f, v,
                      "$" + v.name + " has type " + v.type->str() + ", initial value has type " +
                          v.init->type->str());
}

void verifyVariable(Report &report, TypeContext &types, const Function &f, const Var &v) {
    std::string why;
    if (!isWellFormed(v.type, why))
        variableError(report, f, v, "$" + v.name + ": " + why);
    else if (v.type->isStackBound())
        variableError(report, f, v,
                      "$" + v.name + ": a $variable cannot be " + v.type->str() + "; " +
                          kStackBoundRule);
    if (v.initInst) {
        checkInitialInstruction(report, types, f, v);
        return;
    }
    if (v.uninit) {
        // uninit: only types that cannot be given an initial value (a non-null reference, a
        // struct containing references)
        if (!(v.type->isRef() || (v.type->isStruct() && !v.type->zeroable())))
            variableError(report, f, v,
                          "$" + v.name + ": " + v.type->str() +
                              ": uninit cannot be used for this type; only obj/string/array and "
                              "structs with reference fields can be uninit, "
                              "give other types a normal initial value");
        return;
    }
    checkInitialValue(report, f, v);
}

} // namespace

void verifyVariables(Report &report, TypeContext &types, const Function &f) {
    for (auto &v : f.vars)
        verifyVariable(report, types, f, *v);
}

} // namespace saqut::hir::verification
