// Type checker: declarations, scopes and the entry point (issue #312). Statements are in
// TypeCheckerStmt.cpp, expressions in TypeCheckerExpr.cpp.
#include "compiler/TypeChecker.h"

#include "compiler/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

TypeChecker::TypeChecker(const frontend::SourceFile &file, frontend::DiagnosticSink &sink,
                         TypedProgram &program)
    : file_(file), sink_(sink), program_(program) {}

void TypeChecker::report(DiagnosticCode code, const SyntaxNode &node, std::string message,
                         std::string hint) {
    sink_.error(code, node.span, std::move(message), std::move(hint));
}

// print(string) and print(int) are hand-written builtins bound to the runtime (#312 extra step A).
// TEMPORARY: they move into the `native fn` registry when #320 (host boundary) lands.
void TypeChecker::declareBuiltins() {
    auto add = [&](Ty parameter, const char *externName) {
        auto info = std::make_unique<FunctionInfo>();
        info->name = "print";
        info->returnType = Ty::Void;
        info->parameters = {parameter};
        info->parameterNames = {"value"};
        info->builtin = true;
        info->externName = externName;
        program_.builtins.push_back(std::move(info));
    };
    add(Ty::String, "print_str");
    add(Ty::Int, "print_i64");
}

Ty TypeChecker::resolveType(const SyntaxNode &typeNode) {
    if (typeNode.kind == NodeKind::Missing)
        return Ty::Error; // the parser already reported the missing type
    if (typeNode.kind == NodeKind::ArrayType) {
        Ty element = resolveType(*typeNode.children[0]);
        if (element == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, typeNode, "an array of void does not exist");
            return Ty::Error;
        }
        return element == Ty::Error ? Ty::Error : Ty::arrayOf(element);
    }
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "Result" &&
        typeNode.children.size() == 1) {
        Ty success = resolveType(*typeNode.children[0]);
        if (success == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, typeNode, "`Result<void>` does not exist yet");
            return Ty::Error;
        }
        return success == Ty::Error ? Ty::Error : Ty::resultOf(success);
    }
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "opt" &&
        typeNode.children.size() == 1) {
        Ty inner = resolveType(*typeNode.children[0]);
        if (inner == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, typeNode, "`opt<void>` does not exist");
            return Ty::Error;
        }
        return inner == Ty::Error ? Ty::Error : Ty::optionalOf(inner);
    }
    if (typeNode.kind != NodeKind::NamedType || !typeNode.children.empty()) {
        report(DiagnosticCode::NotSupportedYet, typeNode, "this type form is not supported yet");
        return Ty::Error;
    }
    static const std::unordered_map<std::string, Ty> names = {
        {"void", Ty::Void},   {"bool", Ty::Bool},     {"byte", Ty::Byte},
        {"int", Ty::Int},     {"uint", Ty::Uint},     {"long", Ty::Long},
        {"ulong", Ty::Ulong}, {"double", Ty::Double}, {"string", Ty::String}};
    auto it = names.find(std::string(typeNode.text));
    auto userStruct = program_.structsByName.find(std::string(typeNode.text));
    if (it == names.end() && userStruct != program_.structsByName.end())
        return Ty::structOf(userStruct->second);
    auto userEnum = program_.enumsByName.find(std::string(typeNode.text));
    if (it == names.end() && userEnum != program_.enumsByName.end())
        return Ty::enumOf(userEnum->second);
    if (it == names.end()) {
        report(DiagnosticCode::NotSupportedYet, typeNode,
               "unknown or unsupported type `" + std::string(typeNode.text) + "`");
        return Ty::Error;
    }
    return it->second;
}

const TypeChecker::Symbol *TypeChecker::lookup(const std::string &name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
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
    bool clash = scopes_.back().count(name) != 0;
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
    scopes_.back()[name] = symbol;
    return true;
}

void TypeChecker::declareFunction(const SyntaxNode &node) {
    std::string name(node.text);
    auto info = std::make_unique<FunctionInfo>();
    info->name = name;
    info->node = &node;
    info->returnType = resolveType(*node.children[0]);
    const SyntaxNode &parameters = *node.children[1];
    for (const SyntaxNode *parameter : parameters.children) {
        info->parameterNames.push_back(std::string(parameter->text));
        info->parameters.push_back(resolveType(*parameter->children[0]));
    }
    info->assignedParameters.assign(info->parameters.size(), false);
    if (name == "print") {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "`print` is a builtin function and cannot be redefined");
        return;
    }
    // Overloads (#309 round 7): the same name with another parameter list. The same parameter
    // types again is a duplicate, also when only the return type differs (2.0.2, #330).
    std::vector<FunctionInfo *> &overloads = program_.byName[name];
    for (const FunctionInfo *existing : overloads) {
        if (existing->parameters != info->parameters)
            continue;
        report(DiagnosticCode::DuplicateDeclaration, node,
               "function `" + name + "` is already defined with the same parameter types",
               existing->returnType != info->returnType
                   ? "functions that differ only in their return type are not allowed"
                   : "");
        return;
    }
    info->overloadIndex = overloads.size();
    overloads.push_back(info.get());
    program_.functions.push_back(std::move(info));
}

void TypeChecker::checkMain(const SyntaxNode &unit) {
    auto it = program_.byName.find("main");
    if (it == program_.byName.end() || it->second.empty()) {
        report(DiagnosticCode::MissingMain, unit, "no main function: define `int main() { ... }`");
        return;
    }
    FunctionInfo *main = it->second.front();
    if (it->second.size() > 1)
        report(DiagnosticCode::DuplicateDeclaration, *it->second[1]->node,
               "`main` cannot be overloaded");
    program_.main = main;
    bool validReturn = main->returnType == Ty::Int || main->returnType == Ty::Void ||
                       main->returnType == Ty::Error;
    if (!main->parameters.empty() || !validReturn)
        report(DiagnosticCode::InvalidMain, *main->node,
               "main must be `int main()` or `void main()` without parameters",
               "command-line arguments are not supported yet");
}

void TypeChecker::checkFunctionBody(FunctionInfo &info) {
    current_ = &info;
    loopDepth_ = 0;
    scopes_.clear();
    pushScope();
    const SyntaxNode &parameters = *info.node->children[1];
    for (size_t i = 0; i < parameters.children.size(); ++i) {
        const SyntaxNode &parameter = *parameters.children[i];
        if (info.parameters[i] == Ty::Void)
            report(DiagnosticCode::TypeMismatch, parameter, "a parameter cannot have type void");
        declare(parameter, info.parameterNames[i], {info.parameters[i], false, true, i});
    }
    // same scope as the parameters (mutation 19: the body gets a scope of its own)
    bool terminates = checkBlock(*info.node->children[2], compilerMutation() == 19);
    if (!terminates && info.returnType != Ty::Void && info.returnType != Ty::Error)
        report(DiagnosticCode::MissingReturn, *info.node,
               "function `" + info.name + "` must return a value of type " +
                   tyName(info.returnType) + " on every path",
               "add a `return` at the end of the function");
    popScope();
    current_ = nullptr;
}

void TypeChecker::check(const SyntaxNode &unit) {
    declareBuiltins();
    declareErrorType();
    // Types first: a function signature or a field may name a struct declared further down.
    for (const SyntaxNode *item : unit.children)
        if (item->kind == NodeKind::Struct)
            declareStruct(*item);
        else if (item->kind == NodeKind::Enum)
            declareEnum(*item);
    for (auto &info : program_.structs)
        if (info.get() != program_.errorStruct)
            resolveStructFields(*info);
    checkStructCycles();
    for (const SyntaxNode *item : unit.children) {
        if (item->kind == NodeKind::Struct || item->kind == NodeKind::Enum) {
            continue;
        } else if (item->kind == NodeKind::Function) {
            declareFunction(*item);
        } else if (item->kind == NodeKind::Let || item->kind == NodeKind::Const) {
            report(DiagnosticCode::NotSupportedYet, *item,
                   "global variables are not supported yet");
        } else if (item->kind == NodeKind::Class || item->kind == NodeKind::Import) {
            report(DiagnosticCode::NotSupportedYet, *item,
                   "class and import declarations are not supported yet");
        } else {
            report(DiagnosticCode::NotSupportedYet, *item,
                   "top-level statements are not supported yet; put the code in a function");
        }
    }
    checkMain(unit);
    for (auto &info : program_.functions)
        checkFunctionBody(*info);
}

} // namespace saqut::compiler
