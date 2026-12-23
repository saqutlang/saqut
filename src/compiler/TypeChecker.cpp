// Type checker: declarations, scopes and the entry point (issue #312). Statements are in
// TypeCheckerStmt.cpp, expressions in TypeCheckerExpr.cpp.
#include "compiler/TypeChecker.h"
#include "compiler/Ownership.h"

#include "compiler/InfiniteGenerics.h"
#include "compiler/InitializationOrder.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

std::string ModuleScope::symbolPrefix() const {
    if (index == 0 || compilerMutation() == 68) // mutation 68: no prefix, private names clash
        return "";
    return "m" + std::to_string(index) + ".";
}

TypeChecker::TypeChecker(frontend::DiagnosticSink &sink, TypedProgram &program)
    : context_{sink, program, nullptr, {}} {}

const Symbol *TypeChecker::lookup(const std::string &name) const {
    for (auto it = body_.scopes.rbegin(); it != body_.scopes.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end())
            return &found->second;
    }
    return nullptr;
}

// #332: shadowing is allowed. Only the innermost scope is searched for a clash; `lookup` finds the
// innermost declaration. The parameters and the top level of the body share one scope (C++ rule),
// so redeclaring a parameter there stays an error; an inner block may shadow it.
bool TypeChecker::declare(const SyntaxNode &node, const std::string &name, Symbol symbol) {
    bool clash = body_.scopes.back().count(name) != 0;
    if (compilerMutation() == 16) // mutation 16: the old rule, no shadowing at all
        clash = lookup(name) != nullptr;
    if (clash) {
        const Symbol *existing = lookup(name);
        if (existing != nullptr && existing->isParameter)
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "`" + name + "` is already a parameter of this function",
                   "declare it in an inner block or use a different name");
        else
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "`" + name + "` is already declared in this scope");
        return false;
    }
    symbol.id = ++symbolCounter_;
    symbol.declaredAt = &node;
    body_.scopes.back()[name] = symbol;
    if (program_.editor)
        program_.record.declaredTypes[&node] = symbol.type;
    return true;
}

void TypeChecker::checkFunctionBody(FunctionInfo &info) {
    body_ = BodyState{};
    body_.function.current = &info;
    uses_.beginUseNode(&info, UseGraphRecorder::functionDisplayName(info));
    body_.currentClass = info.methodOf;
    body_.typeParameters = info.typeParameters;
    if (info.methodOf != nullptr)
        body_.typeParameters = info.methodOf->typeParameters;
    pushScope();
    const SyntaxNode &parameters = *info.node->children[1];
    for (size_t i = 0; i < parameters.children.size(); ++i) {
        const SyntaxNode &parameter = *parameters.children[i];
        if (info.parameters[i] == Ty::Void)
            report(DiagnosticCode::TypeMismatch, parameter, "a parameter cannot have type void");
        Symbol symbol{info.parameters[i], false, true, i};
        symbol.owner = &info;
        declare(parameter, info.parameterNames[i], symbol);
    }
    if (info.isConstructor)
        beginConstructor(info);
    // same scope as the parameters (mutation 19: the body gets a scope of its own)
    bool terminates = checkBlock(*info.node->children[2], compilerMutation() == 19);
    if (info.isConstructor && !terminates)
        checkConstructorComplete(*info.node);
    if (!terminates && info.returnType != Ty::Void && info.returnType != Ty::Error)
        report(DiagnosticCode::MissingReturn, *info.node,
               "function `" + info.name + "` must return a value of type " +
                   tyName(info.returnType) + " on every path",
               "add a `return` at the end of the function");
    popScope();
    body_ = BodyState{};
    uses_.endUseNode();
}

// Every stage runs over all files before the next one starts: a signature or a field may name a
// type of another file, and imports are circular (DECISIONS.md K-46). Types are imported before the
// struct fields are resolved; functions and values after all of them are declared.
void TypeChecker::check() {
    if (!declareTypes())
        return;
    declareValues();
    checkBodies();
    checkWholeProgram();
}

bool TypeChecker::declareTypes() {
    modules_.declareBuiltins();
    module_ = program_.modules[0].get();
    declarer_.declareErrorType();
    for (auto &module : program_.modules) {
        module->structs["Error"] = program_.errorStruct; // built in, visible in every file
        modules_.declareModuleTypes(*module);
    }
    for (auto &module : program_.modules)
        modules_.importNames(*module, true);
    // before anything walks the fields of an instance: that walk would not end
    if (rejectInfiniteGenerics(program_, context_.sink))
        return false;
    for (auto &info : program_.structs)
        if (info.get() != program_.errorStruct) {
            module_ = info->module;
            if (info->classInfo != nullptr)
                declarer_.resolveClass(*info);
            else
                declarer_.resolveStructFields(*info);
        }
    declarer_.checkStructCycles();
    return true;
}

void TypeChecker::declareValues() {
    for (auto &module : program_.modules)
        modules_.declareModuleValues(*module);
    for (auto &module : program_.modules)
        modules_.importNames(*module, false);
    module_ = program_.modules[0].get();
    modules_.checkMain(*module_->unit);
}

void TypeChecker::checkBodies() {
    for (auto &value : program_.values)
        checkModuleValue(*value);
    for (auto &info : program_.functions) {
        module_ = info->module;
        checkFunctionBody(*info);
    }
    for (auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface &&
            info->classInfo->state == 2) {
            module_ = info->module;
            uses_.beginUseNode(info.get(), info->name + " field defaults");
            checkFieldDefaults(*info);
            uses_.endUseNode();
        }
    for (size_t i = 0; i < program_.methods.size(); ++i) {
        FunctionInfo &method = *program_.methods[i];
        if (method.node->children[2]->kind == NodeKind::Missing)
            continue; // an interface method
        module_ = method.module;
        checkFunctionBody(method);
    }
}

void TypeChecker::checkWholeProgram() {
    finishSharedReads();
    checkThreadGlobals();
    rejectInfiniteGenerics(program_, context_.sink); // calls: their type arguments are known now
    if (context_.sink.errorCount() == 0)
        checkOwnership(program_, context_.sink);
    analyzeInitialization(program_, context_.sink);
}

} // namespace saqut::compiler
