// FunctionDeclarations: see FunctionDeclarations.h.
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/OwnedParameterAnalysis.h"
#include "compiler/emit/ReachabilityAnalysis.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <stdexcept>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void FunctionDeclarations::declareFunctions() {
    std::unordered_set<const void *> reachable = reachability_.reachableFunctions();
    for (auto &info : program_.functions) {
        if (info->module->isStandard && reachable.count(info.get()) == 0 &&
            compilerMutation() != 135) // mutation 135: unreachable std functions are compiled too
            continue;
        declareOne(*info);
    }
}

void FunctionDeclarations::declareOne(FunctionInfo &info) {
    if (!info.typeParameters.empty() || hirFunctions_.count(&info) != 0 || info.foreign)
        return;       // a generic function is copied per call (functionInstance)
    if (info.skipped) // the checker did not expect this call (check/CheckStandard.cpp)
        throw std::logic_error("std function " + info.name + " was not checked");
    std::vector<hir::Type *> parameters;
    std::vector<std::string> parameterNames = info.parameterNames;
    for (Ty parameter : info.parameters)
        parameters.push_back(types_.hirType(parameter));
    callSites_.addSiteParameters(info, parameters, parameterNames);
    // user functions live under a prefix so they can never clash with runtime symbols or `main`
    std::string symbol = "sqt." + info.module->symbolPrefix() + info.name;
    // a std member is not in the module's table of names: a helper there may have its name
    bool member = info.module->isStandard && !info.parameterNames.empty() &&
                  (info.parameterNames[0] == "self" || info.typeMember);
    if (member && info.module->functions.count(info.name) != 0 &&
        compilerMutation() != 985) // mutation 985: the two get one symbol
        symbol += ".member";
    if (info.overloadIndex != 0) // overloads share a name (#309 round 7)
        symbol += "." + std::to_string(info.overloadIndex);
    hir::Function *function = builder_.declareFunction(symbol, types_.hirType(info.returnType),
                                                       parameters, parameterNames);
    builder_.setFunctionDebugName(function, info.name);
    hirFunctions_[&info] = function;
    pending_.push_back({&info, function});
}

// The std function `name` that the compiler binds (a conversion of `as`, the letter count): it is
// declared on first use together with what it calls, and every call of it is inlined.
hir::Function *FunctionDeclarations::standardFunction(const std::string &name) {
    FunctionInfo *info = program_.standardFunctions.at(name);
    std::vector<const void *> work = {info};
    std::unordered_set<const void *> seen = {info};
    while (!work.empty()) {
        const void *owner = work.back();
        work.pop_back();
        FunctionInfo &callee = *static_cast<FunctionInfo *>(const_cast<void *>(owner));
        if (callee.module != nullptr && !callee.primitive && !callee.builtin)
            declareOne(callee);
        auto node = program_.useGraph.find(owner);
        if (node == program_.useGraph.end())
            continue;
        for (const auto &call : node->second.calls)
            if (seen.insert(call.target).second)
                work.push_back(call.target);
    }
    hir::Function *function = hirFunctions_.at(info);
    if (compilerMutation() != 126) // mutation 126: the binding is an ordinary call again
        builder_.setAlwaysInline(function);
    return function;
}

void FunctionDeclarations::addSiteParameters(const FunctionInfo &info,
                                             std::vector<hir::Type *> &parameters,
                                             std::vector<std::string> &names) {
    callSites_.addSiteParameters(info, parameters, names);
}

// One copy of a generic function per set of (concrete) type arguments.
hir::Function *FunctionDeclarations::functionInstance(FunctionInfo &info,
                                                      const std::vector<Ty> &arguments) {
    InstanceKey key = instanceKey(&info, arguments);
    auto found = instances_.find(key);
    if (found != instances_.end())
        return found->second;
    if (info.skipped)
        throw std::logic_error("std function " + info.name + " was not checked");
    TypeBindings bindings;
    std::string debugName = info.name + "<";
    for (size_t i = 0; i < info.typeParameters.size(); ++i) {
        bindings.push_back({info.typeParameters[i], arguments[i]});
        debugName += (i == 0 ? "" : ", ") + tyName(arguments[i]);
    }
    std::vector<hir::Type *> parameters;
    std::vector<std::string> parameterNames = info.parameterNames;
    for (Ty parameter : info.parameters)
        parameters.push_back(types_.hirType(substitute(parameter, bindings)));
    callSites_.addSiteParameters(info, parameters, parameterNames);
    std::string symbol =
        "sqt." + info.module->symbolPrefix() + info.name + ".of." + std::to_string(++counter_);
    hir::Function *function = builder_.declareFunction(
        symbol, types_.hirType(substitute(info.returnType, bindings)), parameters, parameterNames);
    builder_.setFunctionDebugName(function, debugName + ">");
    // A std member that takes a function (`map`, `filter`, `reduce`...) is inlined into its caller:
    // only then the backend sees which lambda it calls, turns the call into a direct one and
    // inlines the lambda as well (K-74: the standard library must not be slower than a hand written
    // loop).
    bool takesFunction = false;
    for (Ty parameter : info.parameters)
        takesFunction = takesFunction || parameter.is(TyKind::Function);
    if (info.module->isStandard && takesFunction && compilerMutation() != 136)
        builder_.setAlwaysInline(function);
    instances_[key] = function;
    pending_.push_back({&info, function, bindings});
    return function;
}

// A method's function for a class type: a generic class gets one copy per set of type arguments.
hir::Function *FunctionDeclarations::methodFunction(FunctionInfo &method, Ty classType) {
    if (classType.parameters().empty())
        return hirFunctions_.at(&method);
    InstanceKey key = instanceKey(&method, {classType});
    auto found = instances_.find(key);
    if (found != instances_.end())
        return found->second;
    if (method.skipped)
        throw std::logic_error("std method " + method.name + " was not checked");
    TypeBindings bindings = bindingsOf(classType);
    hir::TypeDef *definition = types_.structDefinition(classType);
    std::vector<hir::Type *> parameters{definition->type};
    std::vector<std::string> names{"this"};
    for (size_t i = 0; i < method.parameters.size(); ++i) {
        parameters.push_back(types_.hirType(substitute(method.parameters[i], bindings)));
        names.push_back(method.parameterNames[i]);
    }
    callSites_.addSiteParameters(method, parameters, names);
    hir::Function *function = builder_.declareFunction(
        definition->name + "." + method.name,
        types_.hirType(substitute(method.returnType, bindings)), parameters, names);
    builder_.setFunctionDebugName(function, tyName(classType) + "." + method.name);
    builder_.setFunctionDebugKind(function, "method");
    builder_.setFunctionDebugOwner(function, definition);
    builder_.setFunctionDebugSelf(function, 0);
    instances_[key] = function;
    pending_.push_back({&method, function, bindings});
    return function;
}

// The init function of a class type (a generic class: one per set of type arguments); its body
// is queued here.
hir::Function *FunctionDeclarations::classInit(Ty classType) {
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
            parameters.push_back(types_.hirType(substitute(constructor->parameters[i], bindings)));
            names.push_back(constructor->parameterNames[i]);
        }
    hir::Function *function =
        builder_.declareFunction(types_.structDefinition(classType)->name + ".init",
                                 types_.fieldsStruct(classType)->type, parameters, names);
    std::vector<OwnedParameter> owned =
        ownedAnalysis_.ownedConstructorParameters(constructor, classType);
    for (size_t i = 0; i < owned.size(); ++i)
        if (owned[i].owned)
            builder_.setParameterOwned(function, i);
    builder_.setFunctionDebugName(function, tyName(classType));
    builder_.setFunctionDebugKind(function, "constructor");
    classInits_[classType] = function;
    pending_.push_back({constructor, function, bindings, nullptr, classType});
    return function;
}

// A generic callee: its type arguments at this call, concrete here.
TypeBindings FunctionDeclarations::callBindings(const SyntaxNode &call,
                                                const FunctionInfo &target) const {
    TypeBindings bindings;
    if (!target.typeParameters.empty()) {
        const std::vector<Ty> &written = context_.program.typeArguments.at(&call);
        for (size_t i = 0; i < written.size(); ++i)
            bindings.push_back({target.typeParameters[i], context_.concrete(written[i])});
    }
    return bindings;
}

} // namespace saqut::compiler::emit
