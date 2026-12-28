// HeavyIR instruction rules: structs, objects, their fields, globals, optionals and late
// initialization.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkConstruction(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    bool obj = I.op == Op::ObjNew;
    if (!T->def || T->def->isObj != obj) {
        check.error(check.name + ": " + T->str() + (obj ? " is not an obj" : " is not a struct"));
        return;
    }
    if (obj && T->def->atomicRc) {
        check.error(check.name + ": " + T->str() + " is atomic_rc; only the runtime creates it");
        return;
    }
    std::vector<int> count(T->def->fields.size(), 0);
    for (size_t k = 0; k < I.fieldOrder.size(); ++k) {
        int fi = I.fieldOrder[k];
        if (fi < 0)
            continue;
        if (++count[fi] > 1)
            check.error(check.name + ": field '" + T->def->fields[fi].name + "' given twice");
        check.operandType(k, T->def->fields[fi].type,
                          ("field '" + T->def->fields[fi].name + "'").c_str());
    }
    for (size_t k = 0; k < count.size(); ++k)
        if (!count[k])
            check.error(check.name + ": field '" + T->def->fields[k].name +
                        "' is missing (an uninitialized field is not allowed)");
}

void checkFieldAccess(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    if (!T->def) {
        check.error(check.name + ": " + T->str() + " is not a type with fields");
        return;
    }
    check.operandType(0, T, "target");
    if (I.op == Op::FieldSet) {
        if (!T->def->isObj && (I.ops.empty() || I.ops[0]->vkind != ValueKind::Var))
            check.error("field_set: a struct is a value type; only a struct in a $variable can be "
                        "modified");
        check.operandType(1, T->def->fields[I.field].type, "value");
    }
}

void checkGlobalAccess(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    if (!I.global) {
        check.error(check.name + ": the global is missing");
        return;
    }
    check.require(T == I.global->type, "global @" + I.global->name + " has type " +
                                           I.global->type->str() + ", the instruction says " +
                                           T->str());
    if (I.op == Op::GlobalStore)
        check.operandType(0, I.global->type, "value");
}

void checkOptional(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.require(T->isRef(), "opt wraps only obj, string or array");
    if (I.op == Op::OptSome)
        check.operandType(0, T, "value");
    if (I.op == Op::OptIs || I.op == Op::OptUnwrap)
        check.operandType(0, check.types.optTy(T), "operand");
}

void checkInit(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    auto *x = I.ops.empty() ? nullptr : I.ops[0];
    if (!x || x->vkind != ValueKind::Var) {
        check.error("init: the target must be a $variable");
        return;
    }
    if (!static_cast<const Var *>(x)->uninit)
        check.error("init: $" + x->name +
                    " is not declared uninit; it already has an initial value");
    check.operandType(0, T, "target");
    check.operandType(1, T, "value");
}

} // namespace saqut::hir::verification
