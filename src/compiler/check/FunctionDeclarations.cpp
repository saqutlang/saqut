// ModuleDeclarer: functions, their overloads, the builtins and `main`.
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// print(string) and print(int) are hand-written builtins bound to the runtime (#312 extra step A).
// TEMPORARY: they move into the `native fn` registry when #320 (host boundary) lands.
void ModuleDeclarer::declareBuiltins() {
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

void ModuleDeclarer::declareFunction(const SyntaxNode &node) {
    std::unique_ptr<FunctionInfo> info = resolveSignature(node);
    if (node.children[2]->kind == NodeKind::ForeignBody)
        declareForeignBody(*info, node);
    bool typeForm = !info->parameterNames.empty() && info->parameterNames[0] == "type";
    info->typeMember = typeForm;
    bool memberForm =
        !info->parameterNames.empty() && (info->parameterNames[0] == "self" || typeForm);
    if (memberForm && !standard_.declareStandardMember(*info, node))
        return;
    if (memberForm) { // K-78: a member is kept out of the function table
        program_.functions.push_back(std::move(info));
        return;
    }
    registerOverload(std::move(info), node);
}

std::unique_ptr<FunctionInfo>
ModuleDeclarer::resolveSignature(const SyntaxNode &node,
                                 const std::vector<TypeParameterInfo *> &inherited) {
    std::string name(node.text);
    auto info = std::make_unique<FunctionInfo>();
    info->name = name;
    info->node = &node;
    info->typeParameters =
        inherited.empty()
            ? types_.declareTypeParameters(TypeResolver::typeParameterList(node))
            : inherited;
    body_.typeParameters = info->typeParameters;
    info->returnType = types_.resolveType(*node.children[0]);
    const SyntaxNode &parameters = *node.children[1];
    for (const SyntaxNode *parameter : parameters.children) {
        info->parameterNames.push_back(std::string(parameter->text));
        info->parameters.push_back(types_.resolveParameterType(*parameter->children[0]));
    }
    body_.typeParameters.clear();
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
    return info;
}

bool ModuleDeclarer::fitsOverloads(const FunctionInfo &info,
                                   const std::vector<FunctionInfo *> &overloads,
                                   const SyntaxNode &node) {
    const std::string &name = info.name;
    for (const FunctionInfo *existing : overloads) {
        if (existing->external) {
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "`" + name + "` is defined twice: it is already a function of an `extern` block",
                   "a C function has one signature; give the saQut function another name");
            return false;
        }
        if (!existing->typeParameters.empty() || !info.typeParameters.empty()) {
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "function `" + name +
                       "` is already defined; a generic function is not "
                       "overloaded");
            return false;
        }
        if (existing->parameters != info.parameters)
            continue;
        report(DiagnosticCode::DuplicateDeclaration, node,
               "function `" + name + "` is already defined with the same parameter types",
               existing->returnType != info.returnType
                   ? "functions that differ only in their return type are not allowed"
                   : "");
        return false;
    }
    return true;
}

// Adds a function to the module's table of callable names.
void ModuleDeclarer::registerOverload(std::unique_ptr<FunctionInfo> info, const SyntaxNode &node) {
    const std::string &name = info->name;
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
    if (!fitsOverloads(*info, overloads, node))
        return;
    info->overloadIndex = overloads.size();
    overloads.push_back(info.get());
    if (module_->isStandard && info->overloadIndex == 0)
        program_.standardFunctions[name] = info.get();
    program_.functions.push_back(std::move(info));
}

void ModuleDeclarer::checkMain(const SyntaxNode &unit) {
    auto it = module_->functions.find("main");
    if (it == module_->functions.end() || it->second.empty()) {
        // mutation 282: an editor needs main; mutation 1177: `check` needs it
        if ((!program_.editor || compilerMutation() == 282) &&
            (!program_.wholeFileSet || compilerMutation() == 1177))
            report(DiagnosticCode::MissingMain, unit,
                   "no main function: define `int main() { ... }`");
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

} // namespace saqut::compiler
