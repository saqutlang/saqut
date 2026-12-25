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
        module->enums["ErrorType"] = program_.errorTypeEnum;
        modules_.declareModuleTypes(*module);
    }
    for (auto &module : program_.modules)
        modules_.importNames(*module, true);
    // before anything walks the fields of an instance: that walk would not end
    if (rejectInfiniteGenerics(program_, context_.sink))
        return false;
    for (auto &info : program_.structs)
        if (info->node != nullptr) { // the built-in ones have their fields already
            module_ = info->module;
            if (info->classInfo != nullptr)
                declarer_.resolveClass(*info);
            else if (info->layout != nullptr)
                modules_.resolveExternStruct(*info);
            else
                declarer_.resolveStructFields(*info);
        }
    declarer_.checkStructCycles();
    for (auto &info : program_.structs)
        if (info->layout != nullptr)
            modules_.layOutExternStruct(*info);
    return true;
}

void TypeChecker::declareValues() {
    for (auto &module : program_.modules)
        modules_.declareModuleValues(*module);
    for (auto &module : program_.modules)
        modules_.rejectExposedHandles(*module);
    for (auto &module : program_.modules)
        modules_.importNames(*module, false);
    module_ = program_.modules[0].get();
    modules_.checkMain(*module_->unit);
}

void TypeChecker::checkBody(FunctionInfo &info) {
    module_ = info.module;
    if (module_->tree != nullptr)
        module_->tree->parseBody(*info.node->children[2]);
    info.skipped = false;
    bodies_.checkFunctionBody(info);
}

void TypeChecker::checkBodies() {
    bodies_.checkModuleValues();
    for (auto &info : program_.functions) {
        if (info->foreign)
            continue;
        if (program_.lazyStandard && info->module->isStandard)
            info->skipped = true;
        else
            checkBody(*info);
    }
    for (auto &info : program_.structs)
        if (info->classInfo != nullptr && !info->classInfo->isInterface &&
            info->classInfo->state == 2) {
            module_ = info->module;
            uses_.beginUseNode(info.get(), info->name + " field defaults");
            bodies_.checkFieldDefaults(*info);
            uses_.endUseNode();
        }
    for (size_t i = 0; i < program_.methods.size(); ++i) {
        FunctionInfo &method = *program_.methods[i];
        if (method.node->children[2]->kind == NodeKind::Missing)
            continue; // an interface method
        // the methods of a std class that is not generic are all compiled (`Random`)
        if (program_.lazyStandard && method.module->isStandard &&
            !method.methodOf->typeParameters.empty())
            method.skipped = true;
        else
            checkBody(method);
    }
    checkReachedStandard();
}

void TypeChecker::checkWholeProgram() {
    bodies_.scopes.finishSharedReads();
    bodies_.threads.checkThreadGlobals();
    rejectInfiniteGenerics(program_, context_.sink); // calls: their type arguments are known now
    if (context_.sink.errorCount() == 0)
        checkOwnership(program_, context_.sink);
    analyzeInitialization(program_, context_.sink);
}

} // namespace saqut::compiler
