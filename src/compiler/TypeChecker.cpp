// Type checker: declarations, scopes and the entry point (issue #312). Statements are in
// TypeCheckerStmt.cpp, expressions in TypeCheckerExpr.cpp.
#include "compiler/TypeChecker.h"
#include "compiler/Ownership.h"

#include "support/CompilerMutation.h"
#include "compiler/InfiniteGenerics.h"
#include "compiler/InitializationOrder.h"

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
    : sink_(sink), program_(program) {}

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
    if (isProbe(typeNode.text))
        probe(Probe::Kind::Type);
    if (typeNode.kind == NodeKind::ArrayType) {
        Ty element = resolveType(*typeNode.children[0]);
        if (element == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, typeNode, "an array of void does not exist");
            return Ty::Error;
        }
        return element == Ty::Error ? Ty::Error : Ty::arrayOf(element);
    }
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "channel")
        return resolveChannelType(typeNode);
    if (typeNode.kind == NodeKind::NamedType &&
        (typeNode.text == "mutex" || typeNode.text == "atomic") && !typeNode.children.empty())
        return resolveSyncType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "shared" &&
        typeNode.children.size() == 1)
        return resolveSharedType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "Result" &&
        typeNode.children.size() == 1) {
        Ty success = resolveType(*typeNode.children[0]);
        if (success == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, typeNode, "`Result<void>` does not exist yet");
            return Ty::Error;
        }
        return success == Ty::Error ? Ty::Error : Ty::resultOf(success);
    }
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "weak" &&
        typeNode.children.size() == 1) {
        Ty target = resolveType(*typeNode.children[0]);
        if (target == Ty::Error)
            return Ty::Error;
        if (!isWeakTarget(target)) {
            report(DiagnosticCode::TypeMismatch, typeNode,
                   "`weak<T>` needs a class type, found " + tyName(target),
                   "numbers, strings, arrays, structs and interfaces cannot be weak targets");
            return Ty::Error;
        }
        return Ty::weakOf(target);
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
    if (typeNode.kind == NodeKind::NamedType && typeNode.children.empty())
        for (TypeParameterInfo *parameter : typeParameters_)
            if (parameter->name == typeNode.text)
                return Ty::typeParameterOf(parameter);
    if (typeNode.kind == NodeKind::NamedType && !typeNode.children.empty())
        return resolveGenericType(typeNode);       // DECISIONS.md L-7.7
    if (typeNode.kind == NodeKind::FunctionType) { // DECISIONS.md L-5.2, 5.4
        report(DiagnosticCode::InvalidFunctionValue, typeNode,
               "a function type can only be the type of a parameter",
               "a function cannot be stored, returned or kept in a field; pass a lambda as an "
               "argument instead");
        return Ty::Error;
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
    auto userStruct = module_->structs.find(std::string(typeNode.text));
    if (it == names.end() && userStruct != module_->structs.end()) {
        if (!userStruct->second->typeParameters.empty()) {
            report(DiagnosticCode::TypeMismatch, typeNode,
                   "`" + userStruct->second->name + "` is generic: write its type arguments",
                   "for example `" + userStruct->second->name + "<int>`");
            return Ty::Error;
        }
        return Ty::structOf(userStruct->second);
    }
    auto userEnum = module_->enums.find(std::string(typeNode.text));
    if (it == names.end() && userEnum != module_->enums.end())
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
    symbol.id = ++symbolCounter_;
    symbol.declaredAt = &node;
    scopes_.back()[name] = symbol;
    if (program_.editor)
        program_.record.declaredTypes[&node] = symbol.type;
    return true;
}

void TypeChecker::declareFunction(const SyntaxNode &node) {
    std::string name(node.text);
    auto info = std::make_unique<FunctionInfo>();
    info->name = name;
    info->node = &node;
    info->typeParameters = declareTypeParameters(typeParameterList(node));
    typeParameters_ = info->typeParameters;
    info->returnType = resolveType(*node.children[0]);
    const SyntaxNode &parameters = *node.children[1];
    for (const SyntaxNode *parameter : parameters.children) {
        info->parameterNames.push_back(std::string(parameter->text));
        info->parameters.push_back(resolveParameterType(*parameter->children[0]));
    }
    typeParameters_.clear();
    if (!info->typeParameters.empty() && !parameters.children.empty() &&
        parameters.children.back()->variadic)
        report(DiagnosticCode::InvalidVariadic, *parameters.children.back(),
               "a generic function cannot have a variadic parameter yet");
    info->assignedParameters.assign(info->parameters.size(), false);
    info->capturedParameters.assign(info->parameters.size(), false);
    if (!parameters.children.empty() && parameters.children.back()->variadic) {
        Ty type = info->parameters.back();
        info->variadic = type.is(TyKind::Array);
        if (!info->variadic && type != Ty::Error)
            report(DiagnosticCode::InvalidVariadic, *parameters.children.back(),
                   "a variadic parameter must have an array type, found " + tyName(type),
                   "`..." + info->parameterNames.back() + " : " + tyName(type) + "[]`");
    }
    info->module = module_;
    info->exported = node.exported;
    bool typeForm = !info->parameterNames.empty() && info->parameterNames[0] == "type";
    info->typeMember = typeForm;
    bool memberForm = !info->parameterNames.empty() && (info->parameterNames[0] == "self" || typeForm);
    if (memberForm && !declareStandardMember(*info, node))
        return;
    if (memberForm) { // K-78: a member is kept out of the function table
        program_.functions.push_back(std::move(info));
        return;
    }
    if (name == "print") {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "`print` is a builtin function and cannot be redefined");
        return;
    }
    if (module_->values.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "`" + name + "` is already declared in this file");
        return;
    }
    // Overloads (#309 round 7): the same name with another parameter list. The same parameter
    // types again is a duplicate, also when only the return type differs (2.0.2, #330).
    std::vector<FunctionInfo *> &overloads = module_->functions[name];
    for (const FunctionInfo *existing : overloads) {
        if (!existing->typeParameters.empty() || !info->typeParameters.empty()) {
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "function `" + name +
                       "` is already defined; a generic function is not "
                       "overloaded");
            return;
        }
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
    if (module_->isStandard && info->overloadIndex == 0)
        program_.standardFunctions[name] = info.get();
    program_.functions.push_back(std::move(info));
}

void TypeChecker::checkMain(const SyntaxNode &unit) {
    auto it = module_->functions.find("main");
    if (it == module_->functions.end() || it->second.empty()) {
        if (!program_.editor || compilerMutation() == 282) // mutation 282: an editor needs main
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
    if (!main->typeParameters.empty())
        report(DiagnosticCode::InvalidMain, *main->node, "main cannot be generic");
    if (!main->parameters.empty() || !validReturn)
        report(DiagnosticCode::InvalidMain, *main->node,
               "main must be `int main()` or `void main()` without parameters",
               "command-line arguments are not supported yet");
}

void TypeChecker::checkFunctionBody(FunctionInfo &info) {
    current_ = &info;
    beginUseNode(&info, functionDisplayName(info));
    currentClass_ = info.methodOf;
    typeParameters_ = info.typeParameters;
    if (info.methodOf != nullptr)
        typeParameters_ = info.methodOf->typeParameters;
    loopDepth_ = 0;
    scopes_.clear();
    lateLocals_.clear();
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
    current_ = nullptr;
    graphOwner_ = nullptr;
    currentClass_ = nullptr;
    typeParameters_.clear();
}

// Every stage runs over all files before the next one starts: a signature or a field may name a
// type of another file, and imports are circular (DECISIONS.md K-46). Types are imported before the
// struct fields are resolved; functions and values after all of them are declared.
void TypeChecker::check() {
    declareBuiltins();
    module_ = program_.modules[0].get();
    declareErrorType();
    for (auto &module : program_.modules) {
        module->structs["Error"] = program_.errorStruct; // built in, visible in every file
        declareModuleTypes(*module);
    }
    for (auto &module : program_.modules)
        importNames(*module, true);
    // before anything walks the fields of an instance: that walk would not end
    if (rejectInfiniteGenerics(program_, sink_))
        return;
    for (auto &info : program_.structs)
        if (info.get() != program_.errorStruct) {
            module_ = info->module;
            if (info->classInfo != nullptr)
                resolveClass(*info);
            else
                resolveStructFields(*info);
        }
    checkStructCycles();
    for (auto &module : program_.modules)
        declareModuleValues(*module);
    for (auto &module : program_.modules)
        importNames(*module, false);
    module_ = program_.modules[0].get();
    checkMain(*module_->unit);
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
            beginUseNode(info.get(), info->name + " field defaults");
            checkFieldDefaults(*info);
            graphOwner_ = nullptr;
        }
    for (size_t i = 0; i < program_.methods.size(); ++i) {
        FunctionInfo &method = *program_.methods[i];
        if (method.node->children[2]->kind == NodeKind::Missing)
            continue; // an interface method
        module_ = method.module;
        checkFunctionBody(method);
    }
    finishSharedReads();
    checkThreadGlobals();
    rejectInfiniteGenerics(program_, sink_); // calls: their type arguments are known now
    if (sink_.errorCount() == 0)
        checkOwnership(program_, sink_);
    analyzeInitialization(program_, sink_);
}

} // namespace saqut::compiler
