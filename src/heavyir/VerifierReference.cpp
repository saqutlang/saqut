// HeavyIR instruction rules: stack references, views, raw reference bits and weak boxes.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkVariableReference(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    auto *x = I.ops.empty() ? nullptr : I.ops[0];
    if (!x || x->vkind != ValueKind::Var) {
        check.error("var_ref: the operand must be a $variable");
        return;
    }
    check.operandType(0, T, "$variable");
    if (static_cast<const Var *>(x)->uninit)
        check.error(
            "var_ref: $" + x->name +
            " is declared uninit; only a $variable with an initial value can be referenced");
    if (I.type != check.types.stackRefTy(T))
        check.error("var_ref: the result must be " + check.types.stackRefTy(T)->str());
}

void checkReferenceLoad(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.stackRefTy(T), "reference");
    if (I.type != T)
        check.error("ref_load: the result must be " + T->str());
}

void checkReferenceStore(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.stackRefTy(T), "reference");
    check.operandType(1, T, "value");
    check.require(!T->isStackBound(),
                  "a stack-bound value cannot be stored through a reference (it "
                  "could outlive its frame)");
}

void checkBind(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    if (!T->isFn() || T->params.empty() || !T->params[0]->isStackRef()) {
        check.error("bind: the function type must take the environment as its first parameter: "
                    "fn(stackref<E>, ...) -> R");
        return;
    }
    check.operandType(0, T, "function");
    check.operandType(1, T->params[0]->elem, "environment");
    std::vector<Type *> rest(T->params.begin() + 1, T->params.end());
    if (I.type != check.types.boundTy(T->elem, rest))
        check.error("bind: the result must be " + check.types.boundTy(T->elem, rest)->str());
}

void checkObjectView(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
    if (!T->isObj() || !from || !from->isObj() || !from->def->hasPrefix(T->def))
        check.error("obj_view: " + (from ? from->str() : std::string("?")) +
                    " cannot be viewed as " + T->str() +
                    " (only as itself or one of its layout prefixes)");
}

void checkAnyObject(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
    if (!from || !from->isObj() || from->def->tableIndex(I.table) < 0)
        check.error("anyobj_from: " + (from ? from->str() : std::string("?")) +
                    " does not carry function table " + I.table->name);
}

void checkReferenceBits(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    const bool toBits = I.op == Op::RefBits;
    if (!T->isRef() && !(T->isOpt() && T->elem->isRef())) {
        check.error(std::string(toBits ? "ref_bits" : "bits_ref") + ": " + T->str() +
                    " is not a reference type (obj, string, array, anyobj)");
        return;
    }
    if (toBits) {
        check.operandType(0, T, "reference");
        if (I.type->kind != TypeKind::Int || I.type->bits != 64 || !I.type->isSigned)
            check.error("ref_bits: the result type is " + I.type->str() + ", not i64");
    } else {
        auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
        if (!from || from->kind != TypeKind::Int || from->bits != 64 || !from->isSigned)
            check.error("bits_ref: the operand is " + (from ? from->str() : std::string("?")) +
                        ", not i64");
        if (I.type != T)
            check.error("bits_ref: the result type is " + I.type->str());
    }
}

void checkWeak(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    const bool isNew = I.op == Op::WeakNew;
    if (!T->isObj()) {
        check.error(check.name + ": the target type must be an obj, found " + T->str());
        return;
    }
    TypeDef *box = check.types.weakBoxDef(T->def);
    // the box type of every target is made on demand; a box def is never a target itself
    if (T->def->name.compare(0, 5, "weak.") == 0)
        check.error(check.name + ": a weak box cannot be the target of a weak reference");
    check.operandType(0, isNew ? T : box->type, isNew ? "target" : "weak box");
    if (I.type != (isNew ? box->type : check.types.optTy(T)))
        check.error(check.name + ": the result type is " +
                    (isNew ? box->type->str() : check.types.optTy(T)->str()));
}

} // namespace saqut::hir::verification
