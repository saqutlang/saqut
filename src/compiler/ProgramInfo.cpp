// Semantic type helpers (issue #312).
#include "compiler/ProgramInfo.h"

namespace saqut::compiler {

const char *tyName(Ty type) {
    switch (type) {
    case Ty::Error:
        return "<error>";
    case Ty::Void:
        return "void";
    case Ty::Bool:
        return "bool";
    case Ty::Byte:
        return "byte";
    case Ty::Int:
        return "int";
    case Ty::Uint:
        return "uint";
    case Ty::Long:
        return "long";
    case Ty::Ulong:
        return "ulong";
    case Ty::Double:
        return "double";
    case Ty::String:
        return "string";
    }
    return "<error>";
}

bool isIntegerTy(Ty type) {
    return type == Ty::Byte || type == Ty::Int || type == Ty::Uint || type == Ty::Long ||
           type == Ty::Ulong;
}

bool isSignedIntegerTy(Ty type) { return type == Ty::Int || type == Ty::Long; }

bool isNumericTy(Ty type) { return isIntegerTy(type) || type == Ty::Double; }

unsigned bitsOf(Ty type) {
    switch (type) {
    case Ty::Byte:
        return 8;
    case Ty::Int:
    case Ty::Uint:
        return 32;
    case Ty::Long:
    case Ty::Ulong:
    case Ty::Double:
        return 64;
    default:
        return 0;
    }
}

} // namespace saqut::compiler
