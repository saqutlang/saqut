// HeavyIR instruction rules: function values and every kind of call, including the runtime.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkFunctionReference(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    check.require(I.callee && !I.callee->isExtern ? true : I.callee != nullptr, "no such function");
    if (I.callee && const_cast<Function *>(I.callee)->fnType() != I.type)
        check.error("fn_ref: @" + I.callee->name + " has type " +
                    const_cast<Function *>(I.callee)->fnType()->str());
    if (I.callee)
        for (auto &p : I.callee->params)
            if (p->owned)
                check.error("fn_ref: @" + I.callee->name +
                            " has an owned parameter; only a direct call can hand over a count");
}

void checkDirectCall(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    if (I.ops.size() != I.callee->params.size())
        check.error("@" + I.callee->name + " expects " + std::to_string(I.callee->params.size()) +
                    " arguments, got " + std::to_string(I.ops.size()));
    else
        for (size_t k = 0; k < I.ops.size(); ++k)
            check.operandType(k, I.callee->params[k]->type, "argument");
    if (I.type != I.callee->retType)
        check.error("call: @" + I.callee->name + " returns " + I.callee->retType->str());
}

void checkRuntimeCall(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    const char *signature = runtimeSignature(I.str);
    if (signature == nullptr) {
        check.error("call_runtime: @" + I.str + " is not a registered runtime symbol");
        return;
    }
    std::string actual = I.type->str() + " (";
    for (size_t k = 0; k < I.ops.size(); ++k)
        actual += (k ? ", " : "") + I.ops[k]->type->str();
    actual += ")";
    if (actual != signature)
        check.error("call_runtime: @" + I.str + " has the signature " + signature +
                    ", the call has " + actual);
}

void checkIndirectCall(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    auto *ft = I.ops.empty() ? nullptr : I.ops[0]->type;
    if (!ft || !ft->isFn()) {
        check.error("call: the called value is not a function pointer");
        return;
    }
    if (I.ops.size() - 1 != ft->params.size())
        check.error("call: the argument count does not match the function type");
    else
        for (size_t k = 1; k < I.ops.size(); ++k)
            check.operandType(k, ft->params[k - 1], "argument");
    if (I.type != ft->elem)
        check.error("call: the return type is " + ft->elem->str());
}

void checkBoundCall(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    auto *bt = I.ops.empty() ? nullptr : I.ops[0]->type;
    if (!bt || !bt->isBound()) {
        check.error("call_bound: the called value is not a bound function");
        return;
    }
    if (I.ops.size() - 1 != bt->params.size())
        check.error("call_bound: the argument count does not match the bound type");
    else
        for (size_t k = 1; k < I.ops.size(); ++k)
            check.operandType(k, bt->params[k - 1], "argument");
    if (I.type != bt->elem)
        check.error("call_bound: the return type is " + bt->elem->str());
}

void checkTableCall(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    auto *self = I.ops.empty() ? nullptr : I.ops[0]->type;
    bool carries = self && ((self->isAnyObj() && self->table == I.table) ||
                            (self->isObj() && self->def->tableIndex(I.table) >= 0));
    if (!carries) {
        check.error("call_table: the receiver " + (self ? self->str() : std::string("?")) +
                    " does not carry function table " + I.table->name);
        return;
    }
    const Type *slot = I.table->slots[I.field].type;
    if (I.ops.size() - 1 != slot->params.size())
        check.error("call_table: the argument count does not match " + I.table->name + "." +
                    I.table->slots[I.field].name);
    else
        for (size_t k = 1; k < I.ops.size(); ++k)
            check.operandType(k, slot->params[k - 1], "argument");
    if (I.type != slot->elem)
        check.error("call_table: the slot returns " + slot->elem->str());
}

} // namespace saqut::hir::verification
