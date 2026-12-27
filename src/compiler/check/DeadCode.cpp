// Which files get the warnings of DeadCode.h, and which values may be dropped unnoticed.
#include "compiler/check/DeadCode.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::compiler {

namespace {

bool isInert(Ty type, std::unordered_set<const TyData *> &seen) {
    switch (type.kind()) {
    case TyKind::Error:
    case TyKind::Function:
    case TyKind::TypeParameter: // it may be bound to a class
        return false;
    case TyKind::Array:
    case TyKind::Optional:
    case TyKind::Result:
        return isInert(type.element(), seen);
    case TyKind::Struct:
        break;
    default:
        return true;
    }
    if (!seen.insert(type.data()).second)
        return true; // a struct that names itself: decided by its other fields
    const StructInfo &info = *type.structInfo();
    bool container = info.module != nullptr && info.module->isStandard &&
                     (info.name == "Map" || info.name == "Set");
    if (container) {
        for (Ty argument : type.parameters())
            if (!isInert(argument, seen))
                return false;
        return true;
    }
    // mutation 1264: a class or a handle is dropped like a number
    if ((info.classInfo != nullptr || info.externHandle) && compilerMutation() != 1264)
        return false;
    for (const FieldInfo &field : info.fields)
        if (!isInert(substitute(field.type, bindingsOf(type)), seen))
            return false;
    return true;
}

} // namespace

bool isInertType(Ty type) {
    std::unordered_set<const TyData *> seen;
    return isInert(type, seen);
}

void warnDeadCode(TypedProgram &program) {
    for (auto &module : program.modules) {
        if (module->index != 0 && (!program.wholeFileSet || module->isStandard))
            continue;
        if (module->index == 0 && module->isStandard)
            continue;
        const frontend::SyntaxNode &unit = *module->unit;
        warnUnusedLocals(program, unit);
        warnUnusedImports(program, unit);
        warnUnreachableCode(program, unit);
    }
}

} // namespace saqut::compiler
