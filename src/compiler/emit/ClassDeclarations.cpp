// ClassDeclarations: see ClassDeclarations.h.
#include "compiler/emit/ClassDeclarations.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

static std::string classSymbol(const StructInfo &info) {
    return "sqt." + info.module->symbolPrefix() + info.name;
}

// The method that fills slot `slot` of `owner`'s table for an object of class `type`.
static const MethodInfo *implementation(const StructInfo &type, const StructInfo &owner, int slot) {
    const MethodInfo &wanted = *owner.classInfo->newSlots[slot];
    for (const StructInfo *x = &type; x != nullptr; x = x->classInfo->base)
        for (const auto &method : x->classInfo->methods) {
            bool fills =
                owner.classInfo->isInterface
                    ? method->name == wanted.name
                    : method->isVirtual && method->slotOwner == &owner && method->slot == slot;
            if (fills)
                return method.get();
        }
    return nullptr; // the checker proved every slot is filled
}

// The tables an object of `type` carries: the base's first (same order), then its own virtual
// table, then interfaces it adds (docs/heavyir-lowering.md "Function tables").
void ClassDeclarations::declareClassTables(const StructInfo &type) {
    std::vector<const StructInfo *> owners;
    std::vector<const StructInfo *> chain;
    for (const StructInfo *x = &type; x != nullptr; x = x->classInfo->base)
        chain.insert(chain.begin(), x);
    for (const StructInfo *x : chain) {
        if (types_.methodTable(*x) != nullptr)
            owners.push_back(x);
        for (const StructInfo *interface : x->classInfo->interfaces)
            if (std::find(owners.begin(), owners.end(), interface) == owners.end())
                owners.push_back(interface);
    }
    hir::TypeDef *definition =
        types_.structDefinition(Ty::structOf(const_cast<StructInfo *>(&type)));
    for (const StructInfo *owner : owners) {
        std::vector<hir::Function *> functions;
        for (size_t k = 0; k < owner->classInfo->newSlots.size(); ++k)
            functions.push_back(
                functions_.functionOf(implementation(type, *owner, static_cast<int>(k))->function));
        builder_.addTableImplementation(definition, types_.methodTable(*owner), functions);
    }
}

// Types, method functions, init functions and tables of every non-generic class, before any
// body (a generic class is copied per type arguments when it is used).
void ClassDeclarations::declareClasses() {
    for (const auto &method : program_.methods) {
        StructInfo &type = *method->methodOf;
        if (type.classInfo->isInterface || !type.typeParameters.empty() || method->isConstructor ||
            isUnusedStandardClass(type))
            continue;
        hir::TypeDef *definition = types_.structDefinition(Ty::structOf(&type));
        std::vector<hir::Type *> parameters{definition->type};
        std::vector<std::string> names{"this"};
        for (size_t i = 0; i < method->parameters.size(); ++i) {
            parameters.push_back(types_.hirType(method->parameters[i]));
            names.push_back(method->parameterNames[i]);
        }
        functions_.addSiteParameters(*method, parameters, names);
        hir::Function *function =
            builder_.declareFunction(classSymbol(type) + "." + method->name,
                                     types_.hirType(method->returnType), parameters, names);
        builder_.setFunctionDebugName(function, type.name + "." + method->name);
        builder_.setFunctionDebugKind(function, "method");
        builder_.setFunctionDebugOwner(function, definition);
        builder_.setFunctionDebugSelf(function, 0);
        functions_.define(*method, function);
        functions_.enqueue({method.get(), function});
    }
    for (const auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface &&
            info->typeParameters.empty() && !isUnusedStandardClass(*info)) {
            functions_.classInit(Ty::structOf(info.get()));
            declareClassTables(*info);
        }
}

// An `atomic<T>` class the program never names is not compiled (it would cost every start).
bool ClassDeclarations::isUnusedStandardClass(const StructInfo &type) const {
    for (const auto &[name, info] : program_.syncStructs)
        if (info == &type && type.typeParameters.empty())
            return program_.usedAtomics.count(&type) == 0;
    return false;
}

} // namespace saqut::compiler::emit
