// HIR generation: classes (DECISIONS.md L-7.5-7.9, docs/heavyir-lowering.md "Function tables").
// The backend knows no classes; this file maps them onto mechanisms:
//  - a class is an obj whose layout prefix is its base class (`obj Dog : Animal`);
//  - a method is a function taking the receiver first; `virtual` methods of a class form its
//    function table (`C.virtual`), an interface is a table of its own, an interface value is
//    anyobj<I>;
//  - the constructor is an init function that returns the field values as a value struct
//    (`C.fields`); `new` makes the object from it in one obj_new, so no half-built object exists.
#include "support/CompilerMutation.h"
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
hir::TypeDef *HirEmitter::fieldsStruct(Ty classType) {
    auto found = fieldStructs_.find(classType);
    if (found != fieldStructs_.end())
        return found->second;
    const StructInfo &type = *classType.structInfo();
    hir::TypeDef *definition =
        builder_.declareStruct(structDefinition(classType)->name + ".fields");
    builder_.setTypeDebugKind(definition, "constructor result");
    fieldStructs_[classType] = definition;
    for (size_t i = 0; i < type.fields.size(); ++i)
        builder_.addField(definition, type.fields[i].name, hirType(fieldType(classType, i)));
    return definition;
}

// The init function of a class type (a generic class: one per set of type arguments); its body
// is queued here.
hir::Function *HirEmitter::classInit(Ty classType) {
    auto found = classInits_.find(classType);
    if (found != classInits_.end())
        return found->second;
    const StructInfo &type = *classType.structInfo();
    FunctionInfo *constructor = type.classInfo->constructor;
    TypeBindings bindings = bindingsOf(classType);
    std::vector<hir::Type *> parameters;
    std::vector<std::string> names;
    if (constructor != nullptr)
        for (size_t i = 0; i < constructor->parameters.size(); ++i) {
            parameters.push_back(hirType(substitute(constructor->parameters[i], bindings)));
            names.push_back(constructor->parameterNames[i]);
        }
    hir::Function *function =
        builder_.declareFunction(structDefinition(classType)->name + ".init",
                                 fieldsStruct(classType)->type, parameters, names);
    std::vector<OwnedParameter> owned = ownedConstructorParameters(constructor, classType);
    for (size_t i = 0; i < owned.size(); ++i)
        if (owned[i].owned)
            builder_.setParameterOwned(function, i);
    builder_.setFunctionDebugName(function, tyName(classType));
    builder_.setFunctionDebugKind(function, "constructor");
    classInits_[classType] = function;
    pending_.push_back({constructor, function, bindings, nullptr, classType});
    return function;
}

// A method's function for a class type: a generic class gets one copy per set of type arguments.
hir::Function *HirEmitter::methodFunction(FunctionInfo &method, Ty classType) {
    if (classType.parameters().empty())
        return hirFunctions_.at(&method);
    InstanceKey key = emit::instanceKey(&method, {classType});
    auto found = instances_.find(key);
    if (found != instances_.end())
        return found->second;
    TypeBindings bindings = bindingsOf(classType);
    hir::TypeDef *definition = structDefinition(classType);
    std::vector<hir::Type *> parameters{definition->type};
    std::vector<std::string> names{"this"};
    for (size_t i = 0; i < method.parameters.size(); ++i) {
        parameters.push_back(hirType(substitute(method.parameters[i], bindings)));
        names.push_back(method.parameterNames[i]);
    }
    hir::Function *function = builder_.declareFunction(
        definition->name + "." + method.name, hirType(substitute(method.returnType, bindings)),
        parameters, names);
    builder_.setFunctionDebugName(function, tyName(classType) + "." + method.name);
    builder_.setFunctionDebugKind(function, "method");
    builder_.setFunctionDebugOwner(function, definition);
    builder_.setFunctionDebugSelf(function, 0);
    instances_[key] = function;
    pending_.push_back({&method, function, bindings});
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
    hir::TypeDef *definition = structDefinition(Ty::structOf(const_cast<StructInfo *>(&type)));
    for (const StructInfo *owner : owners) {
        std::vector<hir::Function *> functions;
        for (size_t k = 0; k < owner->classInfo->newSlots.size(); ++k)
            functions.push_back(
                hirFunctions_.at(implementation(type, *owner, static_cast<int>(k))->function));
        builder_.addTableImplementation(definition, methodTable(*owner), functions);
    }
}

// An `atomic<T>` class the program never names is not compiled (it would cost every start).
bool HirEmitter::isUnusedStandardClass(const StructInfo &type) const {
    for (const auto &[name, info] : program_.syncStructs)
        if (info == &type && type.typeParameters.empty())
            return program_.usedAtomics.count(&type) == 0;
    return false;
}

// Types, method functions, init functions and tables of every non-generic class, before any
// body (a generic class is copied per type arguments when it is used).
void HirEmitter::declareClasses() {
    for (const auto &method : program_.methods) {
        StructInfo &type = *method->methodOf;
        if (type.classInfo->isInterface || !type.typeParameters.empty() || method->isConstructor ||
            isUnusedStandardClass(type))
            continue;
        hir::TypeDef *definition = structDefinition(Ty::structOf(&type));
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
        pending_.push_back({method.get(), function});
    }
    for (const auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface &&
            info->typeParameters.empty() && !isUnusedStandardClass(*info)) {
            classInit(Ty::structOf(info.get()));
            declareClassTables(*info);
        }
}

// A class without a constructor: its init function only runs the base's and the defaults.
void HirEmitter::emitImplicitInit(const PendingBody &body) {
    const StructInfo &type = *body.classType.structInfo();
    emit::FunctionState previous = std::move(state_);
    state_ = {};
    state_.bindings = body.bindings;
    if (compilerMutation() == 235) { // mutation 235: the call site of the previous body is kept
        state_.siteFile = previous.siteFile;
        state_.siteLine = previous.siteLine;
        state_.siteColumn = previous.siteColumn;
    }
    builder_.beginFunction(body.function);
    locate(*type.node);
    builder_.setLocation(body.function, {fileId_, 0, 0});
    pushScope();
    beginConstructorBody(body.classType, false);
    emitConstructorReturn();
    state_.scopes.clear();
    roots_.instrument(body.function);
    builder_.endFunction();
}

// One local per field (placeholders until assigned), then the base part and the defaults unless
// the body starts with `super(...)` (they run right after it then).
void HirEmitter::beginConstructorBody(Ty classType, bool explicitSuper) {
    const StructInfo &type = *classType.structInfo();
    state_.constructing = &type;
    state_.constructingType = classType;
    state_.fieldLocals.clear();
    state_.fieldWritten.assign(type.fields.size(), false);
    state_.topLevelAssignments.clear();
    if (state_.info != nullptr && state_.info->node != nullptr)
        for (const SyntaxNode *statement : state_.info->node->children[2]->children)
            if (statement->kind == NodeKind::Assignment)
                state_.topLevelAssignments.insert(statement);
    for (size_t i = 0; i < type.fields.size(); ++i) {
        Ty field = fieldType(classType, i);
        hir::Var *local = declareLocal(field, "this." + type.fields[i].name);
        builder_.markVariableArtificial(local);
        keepReference(local, field);
        state_.fieldLocals.push_back(local);
    }
    const StructInfo *base = type.classInfo->base;
    if (explicitSuper)
        return;
    if (base != nullptr)
        storeBaseFields(builder_.call(classInit(Ty::structOf(const_cast<StructInfo *>(base))), {}),
                        *base);
    emitFieldDefaults(type);
}

// The base init's result moves field by field into the locals (it is not released: emptied).
void HirEmitter::storeBaseFields(hir::Value *fields, const StructInfo &base) {
    hir::Type *structT = fieldsStruct(Ty::structOf(const_cast<StructInfo *>(&base)))->type;
    for (size_t i = 0; i < base.fields.size(); ++i) {
        Ty type = base.fields[i].type;
        Val value{builder_.fieldGet(structT, fields, static_cast<int>(i)),
                  isReferenceTy(type) ? Own::Owned : Own::Plain, type};
        storeIntoVariable(state_.fieldLocals[i], value, true);
        state_.fieldWritten[i] = true;
    }
}

void HirEmitter::emitFieldDefaults(const StructInfo &type) {
    const ClassInfo &details = *type.classInfo;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        const SyntaxNode *value = details.fieldDefaults[i];
        if (value == nullptr || details.fieldOwner[i] != &type)
            continue;
        Val result = convertTo(emitExpression(*value), fieldType(state_.constructingType, i));
        storeIntoVariable(state_.fieldLocals[i], result, true);
        state_.fieldWritten[i] = true;
    }
}

// The end of a constructor (or `return;` in it): the locals become the result struct.
void HirEmitter::emitConstructorReturn() {
    const StructInfo &type = *state_.constructing;
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        Val value = readBinding({state_.fieldLocals[i], fieldType(state_.constructingType, i)});
        if (compilerMutation() != 90) // mutation 90: the result borrows from the dying locals
            value = makeOwned(value);
        fields.push_back({static_cast<int>(i), value.value});
    }
    hir::Instruction *result = builder_.structNew(fieldsStruct(state_.constructingType)->type, fields);
    releaseUnmovedParameters();
    releaseScopes(0);
    builder_.ret(result);
    state_.terminated = true;
}

bool HirEmitter::startsWithSuper(const FunctionInfo &constructor) {
    const SyntaxNode &body = *constructor.node->children[2];
    if (body.children.empty() || body.children[0]->kind != NodeKind::ExpressionStatement)
        return false;
    const SyntaxNode &expression = *body.children[0]->children[0];
    return expression.kind == NodeKind::Call && expression.children[0]->kind == NodeKind::Super;
}

HirEmitter::Val HirEmitter::emitSuperCall(const SyntaxNode &node) {
    StructInfo &base = *program_.constructorCalls.at(&node);
    std::vector<Val> arguments = initArguments(node, Ty::structOf(&base));
    locate(node);
    hir::Function *init = classInit(Ty::structOf(&base));
    hir::Instruction *fields = builder_.call(init, valuesOf(arguments));
    releaseArgumentsAfterInit(init, arguments);
    storeBaseFields(fields, base);
    emitFieldDefaults(*state_.constructing);
    return {nullptr, Own::Plain, Ty::Void};
}

// The arguments of `new C(...)` / `super(...)`, converted to the constructor's parameters.
std::vector<HirEmitter::Val> HirEmitter::initArguments(const SyntaxNode &node, Ty classType) {
    std::vector<const SyntaxNode *> nodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = emitOperands(nodes);
    const FunctionInfo *constructor = classType.structInfo()->classInfo->constructor;
    const hir::Function *init = classInit(classType);
    for (size_t i = 0; i < arguments.size(); ++i) {
        bool owned = init->params[i]->owned;
        if (!owned)
            arguments[i] = retainIfFromContainer(arguments[i], 40, 58); // rule 1
        arguments[i] =
            convertTo(arguments[i], substitute(constructor->parameters[i], bindingsOf(classType)));
        // K-111: an owned parameter takes a +1. A fresh +1 temporary goes in as it is; anything
        // else (local, field, borrowed element) is retained right before the call.
        if (owned && arguments[i].own == Own::Borrowed && isReferenceTy(arguments[i].type) &&
            compilerMutation() !=
                168) { // mutation 168: a borrowed argument is handed over without its +1
            retainValue(arguments[i]);
            arguments[i].own = Own::Owned;
            arguments[i].fromContainer = false;
            arguments[i].fromField = false;
        }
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
    Ty classType = typeOf(node);
    const StructInfo &type = *classType.structInfo();
    // the value of `mutex<T>(v)` is not a constructor argument: it is stored once the object exists
    std::vector<Val> arguments =
        node.text == "mutex" ? std::vector<Val>{} : initArguments(node, classType);
    locate(node);
    if (isChannelTy(classType))
        arguments[0] = checkedCapacity(node, arguments[0]);
    if (isHandleTy(classType)) { // a runtime object, not an obj of the program's heap
        Val handle = emitNewHandle(classType, arguments);
        for (const Val &argument : arguments)
            releaseIfOwned(argument);
        if (node.text == "mutex")
            storeInNewMutex(node, handle);
        return handle;
    }
    hir::Function *init = classInit(classType);
    hir::Instruction *fields = builder_.call(init, valuesOf(arguments));
    if (compilerMutation() != 8)
        releaseArgumentsAfterInit(init, arguments);
    hir::Type *structT = fieldsStruct(classType)->type;
    std::vector<hir::FieldValue> values;
    for (size_t i = 0; i < type.fields.size(); ++i)
        values.push_back(
            {static_cast<int>(i), builder_.fieldGet(structT, fields, static_cast<int>(i))});
    Val object{builder_.objNew(hirType(classType), values), Own::Owned, classType};
    return object;
}

} // namespace saqut::compiler
