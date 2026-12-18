// HIR generation: classes (docs/LANGUAGE.md 7.5-7.9, docs/heavyir-lowering.md "Function tables").
// The backend knows no classes; this file maps them onto mechanisms:
//  - a class is an obj whose layout prefix is its base class (`obj Dog : Animal`);
//  - a method is a function taking the receiver first; `virtual` methods of a class form its
//    function table (`C.virtual`), an interface is a table of its own, an interface value is
//    anyobj<I>;
//  - the constructor is an init function that returns the field values as a value struct
//    (`C.fields`); `new` makes the object from it in one obj_new, so no half-built object exists.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool HirEmitter::isClass(Ty type) {
    return type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr;
}

bool HirEmitter::isInterface(Ty type) {
    return isClass(type) && type.structInfo()->classInfo->isInterface;
}

static std::string classSymbol(const StructInfo &info) {
    return "sqt." + info.module->symbolPrefix() + info.name;
}

hir::FnTable *HirEmitter::methodTable(const StructInfo &owner) {
    auto found = tables_.find(&owner);
    if (found != tables_.end())
        return found->second;
    const ClassInfo &details = *owner.classInfo;
    hir::FnTable *table = nullptr;
    if (details.isInterface || !details.newSlots.empty()) {
        table = builder_.declareFunctionTable(classSymbol(owner) +
                                              (details.isInterface ? "" : ".virtual"));
        tableOwners_[table] = &owner;
        for (const MethodInfo *method : details.newSlots) {
            std::vector<hir::Type *> parameters;
            for (Ty parameter : method->function->parameters)
                parameters.push_back(hirType(parameter));
            builder_.addSlot(
                table, method->name,
                builder_.functionType(hirType(method->function->returnType), parameters));
        }
    }
    tables_[&owner] = table;
    return table;
}

// The fields of a class as a value struct: what its init function (constructor) returns.
hir::TypeDef *HirEmitter::fieldsStruct(const StructInfo &type) {
    auto found = fieldStructs_.find(&type);
    if (found != fieldStructs_.end())
        return found->second;
    hir::TypeDef *definition = builder_.declareStruct(classSymbol(type) + ".fields");
    builder_.setTypeDebugKind(definition, "constructor result");
    fieldStructs_[&type] = definition;
    for (const FieldInfo &field : type.fields)
        builder_.addField(definition, field.name, hirType(field.type));
    return definition;
}

hir::Function *HirEmitter::classInit(const StructInfo &type) {
    auto found = classInits_.find(&type);
    if (found != classInits_.end())
        return found->second;
    const FunctionInfo *constructor = type.classInfo->constructor;
    std::vector<hir::Type *> parameters;
    std::vector<std::string> names;
    if (constructor != nullptr)
        for (size_t i = 0; i < constructor->parameters.size(); ++i) {
            parameters.push_back(hirType(constructor->parameters[i]));
            names.push_back(constructor->parameterNames[i]);
        }
    hir::Function *function = builder_.declareFunction(classSymbol(type) + ".init",
                                                       fieldsStruct(type)->type, parameters, names);
    builder_.setFunctionDebugName(function, type.name);
    builder_.setFunctionDebugKind(function, "constructor");
    if (constructor != nullptr)
        hirFunctions_[constructor] = function;
    classInits_[&type] = function;
    return function;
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
void HirEmitter::declareClassTables(const StructInfo &type) {
    std::vector<const StructInfo *> owners;
    std::vector<const StructInfo *> chain;
    for (const StructInfo *x = &type; x != nullptr; x = x->classInfo->base)
        chain.insert(chain.begin(), x);
    for (const StructInfo *x : chain) {
        if (methodTable(*x) != nullptr)
            owners.push_back(x);
        for (const StructInfo *interface : x->classInfo->interfaces)
            if (std::find(owners.begin(), owners.end(), interface) == owners.end())
                owners.push_back(interface);
    }
    hir::TypeDef *definition = structDefinition(const_cast<StructInfo *>(&type));
    for (const StructInfo *owner : owners) {
        std::vector<hir::Function *> functions;
        for (size_t k = 0; k < owner->classInfo->newSlots.size(); ++k)
            functions.push_back(
                hirFunctions_.at(implementation(type, *owner, static_cast<int>(k))->function));
        builder_.addTableImplementation(definition, methodTable(*owner), functions);
    }
}

// Types, method functions, init functions and tables of every class, before any body.
void HirEmitter::declareClasses() {
    for (const auto &method : program_.methods) {
        const StructInfo &type = *method->methodOf;
        if (type.classInfo->isInterface)
            continue;
        if (method->isConstructor) {
            classInit(type);
            continue;
        }
        hir::TypeDef *definition = structDefinition(const_cast<StructInfo *>(&type));
        std::vector<hir::Type *> parameters{definition->type};
        std::vector<std::string> names{"this"};
        for (size_t i = 0; i < method->parameters.size(); ++i) {
            parameters.push_back(hirType(method->parameters[i]));
            names.push_back(method->parameterNames[i]);
        }
        hir::Function *function = builder_.declareFunction(
            classSymbol(type) + "." + method->name, hirType(method->returnType), parameters, names);
        builder_.setFunctionDebugName(function, type.name + "." + method->name);
        builder_.setFunctionDebugKind(function, "method");
        builder_.setFunctionDebugOwner(function, definition);
        builder_.setFunctionDebugSelf(function, 0);
        hirFunctions_[method.get()] = function;
    }
    for (const auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface) {
            classInit(*info);
            declareClassTables(*info);
        }
}

// A class without a constructor: its init function only runs the base's and the defaults.
void HirEmitter::emitImplicitInit(const StructInfo &type) {
    hir::Function *function = classInit(type);
    scopes_.clear();
    loops_.clear();
    terminated_ = false;
    info_ = nullptr;
    builder_.beginFunction(function);
    fileName_ = nullptr;
    locate(*type.node);
    builder_.setLocation(function, {fileId_, 0, 0});
    parameterCopies_.clear();
    environment_ = nullptr;
    shape_ = nullptr;
    self_ = nullptr;
    pushScope();
    beginConstructorBody(type, false);
    emitConstructorReturn();
    scopes_.clear();
    builder_.endFunction();
}

// One local per field (placeholders until assigned), then the base part and the defaults unless
// the body starts with `super(...)` (they run right after it then).
void HirEmitter::beginConstructorBody(const StructInfo &type, bool explicitSuper) {
    constructing_ = &type;
    fieldLocals_.clear();
    for (const FieldInfo &field : type.fields) {
        hir::Var *local = declareLocal(field.type, "this." + field.name);
        builder_.markVariableArtificial(local);
        keepReference(local, field.type);
        fieldLocals_.push_back(local);
    }
    const StructInfo *base = type.classInfo->base;
    if (explicitSuper)
        return;
    if (base != nullptr)
        storeBaseFields(builder_.call(classInit(*base), {}), *base);
    emitFieldDefaults(type);
}

// The base init's result moves field by field into the locals (it is not released: emptied).
void HirEmitter::storeBaseFields(hir::Value *fields, const StructInfo &base) {
    hir::Type *structT = fieldsStruct(base)->type;
    for (size_t i = 0; i < base.fields.size(); ++i) {
        Ty type = base.fields[i].type;
        Val value{builder_.fieldGet(structT, fields, static_cast<int>(i)),
                  isReferenceTy(type) ? Own::Owned : Own::Plain, type};
        storeIntoVariable(fieldLocals_[i], value, true);
    }
}

void HirEmitter::emitFieldDefaults(const StructInfo &type) {
    const ClassInfo &details = *type.classInfo;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        const SyntaxNode *value = details.fieldDefaults[i];
        if (value == nullptr || details.fieldOwner[i] != &type)
            continue;
        Val result = convertTo(emitExpression(*value), type.fields[i].type);
        storeIntoVariable(fieldLocals_[i], result, true);
    }
}

// The end of a constructor (or `return;` in it): the locals become the result struct.
void HirEmitter::emitConstructorReturn() {
    const StructInfo &type = *constructing_;
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        Val value = readBinding({fieldLocals_[i], type.fields[i].type});
        if (compilerMutation() != 90) // mutation 90: the result borrows from the dying locals
            value = makeOwned(value);
        fields.push_back({static_cast<int>(i), value.value});
    }
    hir::Instruction *result = builder_.structNew(fieldsStruct(type)->type, fields);
    releaseScopes(0);
    builder_.ret(result);
    terminated_ = true;
}

bool HirEmitter::startsWithSuper(const FunctionInfo &constructor) {
    const SyntaxNode &body = *constructor.node->children[2];
    if (body.children.empty() || body.children[0]->kind != NodeKind::ExpressionStatement)
        return false;
    const SyntaxNode &expression = *body.children[0]->children[0];
    return expression.kind == NodeKind::Call && expression.children[0]->kind == NodeKind::Super;
}

HirEmitter::Val HirEmitter::emitSuperCall(const SyntaxNode &node) {
    const StructInfo &base = *program_.constructorCalls.at(&node);
    std::vector<Val> arguments = initArguments(node, base);
    locate(node);
    hir::Instruction *fields = builder_.call(classInit(base), valuesOf(arguments));
    for (const Val &argument : arguments)
        releaseIfOwned(argument);
    storeBaseFields(fields, base);
    emitFieldDefaults(*constructing_);
    return {nullptr, Own::Plain, Ty::Void};
}

// The arguments of `new C(...)` / `super(...)`, converted to the constructor's parameters.
std::vector<HirEmitter::Val> HirEmitter::initArguments(const SyntaxNode &node,
                                                       const StructInfo &type) {
    std::vector<const SyntaxNode *> nodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = emitOperands(nodes);
    const FunctionInfo *constructor = type.classInfo->constructor;
    for (size_t i = 0; i < arguments.size(); ++i) {
        arguments[i] = retainIfFromContainer(arguments[i], 40, 58); // rule 1
        arguments[i] = convertTo(arguments[i], constructor->parameters[i]);
    }
    return arguments;
}

std::vector<hir::Value *> HirEmitter::valuesOf(const std::vector<Val> &values) {
    std::vector<hir::Value *> result;
    for (const Val &value : values)
        result.push_back(value.value);
    return result;
}

// `new C(...)`: the init function's struct, moved field by field into one obj_new (+1).
HirEmitter::Val HirEmitter::emitNew(const SyntaxNode &node) {
    const StructInfo &type = *program_.constructorCalls.at(&node);
    std::vector<Val> arguments = initArguments(node, type);
    locate(node);
    hir::Instruction *fields = builder_.call(classInit(type), valuesOf(arguments));
    if (compilerMutation() != 8)
        for (const Val &argument : arguments)
            releaseIfOwned(argument);
    hir::Type *structT = fieldsStruct(type)->type;
    std::vector<hir::FieldValue> values;
    for (size_t i = 0; i < type.fields.size(); ++i)
        values.push_back(
            {static_cast<int>(i), builder_.fieldGet(structT, fields, static_cast<int>(i))});
    Ty classType = typeOf(node);
    return {builder_.objNew(hirType(classType), values), Own::Owned, classType};
}

} // namespace saqut::compiler
