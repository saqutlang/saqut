#include "heavyir/VerifierTypeRules.h"

namespace saqut::hir::verification {

bool isWellFormed(const Type *t, std::string &why) {
    switch (t->kind) {
    case TypeKind::Void:
        why = "void cannot be used here";
        return false;
    case TypeKind::Opt:
        if (!t->elem->isRef()) {
            why = "opt<" + t->elem->str() + ">: opt wraps only obj, string or array";
            return false;
        }
        return true;
    case TypeKind::Array:
        if (t->elem->isStackBound()) {
            why = t->str() + ": " + kStackBoundRule;
            return false;
        }
        return isWellFormed(t->elem, why);
    case TypeKind::Fn:
    case TypeKind::Bound:
        for (auto *p : t->params)
            if (!isWellFormed(p, why))
                return false;
        if (t->elem->isStackBound()) {
            why = t->str() + ": the return type cannot be stack-bound; " + kStackBoundRule;
            return false;
        }
        return t->elem->isVoid() || isWellFormed(t->elem, why);
    case TypeKind::StackRef:
        return isWellFormed(t->elem, why);
    default:
        return true;
    }
}

bool isConstantWellTyped(const Value *v, std::string &why) {
    switch (v->vkind) {
    case ValueKind::ConstNull:
        if (!v->type->isOpt()) {
            why = "null can only be opt<T>, " + v->type->str() + " is never null";
            return false;
        }
        return true;
    case ValueKind::ConstZero:
        if (!v->type->zeroable()) {
            why =
                "zeroinit is invalid for " + v->type->str() + " (it contains a non-null reference)";
            return false;
        }
        return true;
    case ValueKind::ConstStr:
        if (!v->type->isString()) {
            why = "a string literal cannot be " + v->type->str();
            return false;
        }
        return true;
    case ValueKind::ConstBool:
        if (!v->type->isBool()) {
            why = "true/false can only be bool";
            return false;
        }
        return true;
    case ValueKind::ConstInt:
        if (!v->type->isInt()) {
            why = "an integer constant cannot be " + v->type->str();
            return false;
        }
        return true;
    case ValueKind::ConstDec:
        if (!v->type->isDec()) {
            why = "a dec constant cannot be " + v->type->str();
            return false;
        }
        return true;
    case ValueKind::ConstFloat:
        if (!v->type->isFloat()) {
            why = "a float constant cannot be " + v->type->str();
            return false;
        }
        return true;
    default:
        return true;
    }
}

} // namespace saqut::hir::verification
