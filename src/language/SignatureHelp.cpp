// signaturesAt: the call is found in the tokens (CallSite.h); what it names is read from the
// checked program, the type of a receiver from a check with a placeholder (RepairedText.h).
#include "compiler/BuiltinMembers.h"
#include "compiler/ProgramInfo.h"
#include "language/Analysis.h"
#include "language/CallSite.h"
#include "language/CursorContext.h"
#include "language/Index.h"
#include "language/RepairedText.h"
#include "language/SignatureLabels.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

using Signatures = std::vector<CallSignature>;

// The variables, classes and receiver types around a call, from a check that reaches the
// placeholder written in place of its name.
struct Surroundings {
    std::optional<compiler::CheckedProgram> checked;

    const compiler::Probe &probe() const { return checked->program().record.probe; }
};

Surroundings surroundingsOf(const compiler::CheckedProgram &original,
                            const frontend::SourceFile &file, const CallSite &call) {
    Surroundings result;
    std::string_view head = file.text().substr(0, call.nameEnd);
    for (const std::string &candidate : repairedTexts(head, call.nameEnd)) {
        result.checked.emplace(checkWith(original, file.name(), candidate));
        if (result.probe().kind != compiler::Probe::Kind::None)
            break;
    }
    return result;
}

const compiler::ModuleScope *moduleOf(const compiler::CheckedProgram &checked, uint32_t id) {
    return id < checked.program().modules.size() ? checked.program().modules[id].get() : nullptr;
}

Signatures constructors(const compiler::CheckedProgram &checked, const compiler::StructInfo &type) {
    if (type.classInfo == nullptr || type.classInfo->isInterface)
        return {};
    if (type.classInfo->constructor == nullptr)
        return {composedSignature(type.name, {})};
    return {declaredSignature(checked, *type.classInfo->constructor)};
}

// A parameter of function type: `callback(int, string)`.
Signatures localFunction(const compiler::CheckedProgram &checked, const SyntaxNode &node) {
    auto declared = checked.program().record.declaredTypes.find(&node);
    if (declared == checked.program().record.declaredTypes.end() ||
        !declared->second.is(TyKind::Function))
        return {};
    const frontend::SourceFile *file = checked.sources().fileById(node.span.file);
    const SyntaxNode *type = node.children.empty() ? nullptr : node.children.front();
    if (file == nullptr || type == nullptr || type->kind != NodeKind::FunctionType ||
        type->children.empty())
        return {};
    auto written = [&](const SyntaxNode &part) {
        return std::string(file->text().substr(part.span.begin, part.span.end - part.span.begin));
    };
    std::vector<std::string> parameters;
    for (size_t i = 1; i < type->children.size(); ++i)
        parameters.push_back(written(*type->children[i]));
    return {
        composedSignature(written(*type->children[0]) + " " + std::string(node.text), parameters)};
}

Signatures builtinFunction(const std::string &name) {
    if (name == "print")
        return {composedSignature("void print", {"value : any"})};
    if (name == "Error")
        return {composedSignature("Error Error",
                                  {"message : string", "type : ErrorType", "code : string"}),
                composedSignature("Error Error", {"message : string", "cause : Error"})};
    if (name == "weak")
        return {composedSignature("weak<T> weak", {"object : T"})};
    if (name == "channel")
        return {composedSignature("channel<T>", {"capacity : int"})};
    if (name == "mutex" || name == "atomic")
        return {composedSignature(name + "<T>", {"value : T"})};
    return {};
}

// The functions a plain name means in `module`: every overload.
Signatures moduleFunctions(const compiler::CheckedProgram &checked,
                           const compiler::ModuleScope &module, const std::string &name) {
    Signatures result;
    auto found = module.functions.find(name);
    if (found == module.functions.end())
        return result;
    for (const compiler::FunctionInfo *function : found->second) {
        if (function->node != nullptr)
            result.push_back(declaredSignature(checked, *function));
        if (compilerMutation() == 551) // mutation 551: one overload only
            break;
    }
    return result;
}

Signatures plainCall(const compiler::CheckedProgram &original, const frontend::SourceFile &file,
                     const CallSite &call) {
    Surroundings around = surroundingsOf(original, file, call);
    const auto &locals = around.probe().locals;
    if (auto local = locals.find(call.name); local != locals.end() && local->second != nullptr)
        return localFunction(*around.checked, *local->second); // it shadows every function
    if (const compiler::ModuleScope *module = moduleOf(original, file.id())) {
        Signatures result = moduleFunctions(original, *module, call.name);
        if (!result.empty())
            return result;
    }
    // the open call may have swallowed the declarations behind it: close it and check again
    std::string closed(file.text());
    closed.insert(call.nameEnd, "();\n");
    compiler::CheckedProgram patched = checkWith(original, file.name(), closed);
    if (const compiler::ModuleScope *module = moduleOf(patched, file.id())) {
        Signatures result = moduleFunctions(patched, *module, call.name);
        if (!result.empty())
            return result;
    }
    return builtinFunction(call.name);
}

Signatures newCall(const compiler::CheckedProgram &original, const frontend::SourceFile &file,
                   const CallSite &call) {
    const compiler::ModuleScope *module = moduleOf(original, file.id());
    if (module == nullptr)
        return {};
    auto found = module->structs.find(call.name);
    if (found != module->structs.end())
        return constructors(original, *found->second);
    return builtinFunction(call.name);
}

// `super(`: the constructor of the base of the class written around the cursor.
Signatures superCall(const compiler::CheckedProgram &original, const frontend::SourceFile &file,
                     const CallSite &call) {
    const compiler::ModuleScope *module = moduleOf(original, file.id());
    if (module == nullptr)
        return {};
    for (const SyntaxNode *item : module->unit->children) {
        if (item->kind != NodeKind::Class || item->span.begin > call.nameBegin ||
            item->span.end < call.nameBegin)
            continue;
        auto found = module->structs.find(std::string(item->text));
        if (found != module->structs.end() && found->second->classInfo != nullptr &&
            found->second->classInfo->base != nullptr)
            return constructors(original, *found->second->classInfo->base);
    }
    return {};
}

// What the receiver's type says about the type parameters of a member (`T[]` against `Point[]`).
void bind(Ty declared, Ty actual, compiler::TypeBindings &bindings) {
    if (declared.is(TyKind::TypeParameter)) {
        bindings.emplace_back(declared.typeParameter(), actual);
        return;
    }
    if (declared.kind() != actual.kind())
        return;
    if (declared.is(TyKind::Array) || declared.is(TyKind::Optional)) {
        bind(declared.element(), actual.element(), bindings);
        return;
    }
    std::vector<Ty> from = declared.parameters(), to = actual.parameters();
    for (size_t i = 0; i < from.size() && i < to.size(); ++i)
        bind(from[i], to[i], bindings);
}

// The std/ functions written as `value.name()` (or `type.name()`), for this receiver.
Signatures standardMembers(const compiler::CheckedProgram &checked, Ty receiver,
                           const std::string &name, bool typeForm) {
    Signatures result;
    for (const auto &function : checked.program().functions) {
        if (function->name != name || function->parameterNames.empty() ||
            function->typeMember != typeForm ||
            function->parameterNames[0] != (typeForm ? "type" : "self") ||
            !function->module->isStandard)
            continue;
        Ty self = function->parameters[0];
        bool generic = compiler::containsTypeParameter(self);
        if (self == receiver || (generic && self.kind() == receiver.kind())) {
            compiler::TypeBindings bindings;
            if (!typeForm)
                bind(self, receiver, bindings);
            result.push_back(declaredSignature(checked, *function,
                                               compilerMutation() != 552, // mutation 552: self
                                               bindings));
        }
    }
    return result;
}

Signatures builtinMember(const std::string &name,
                         const std::optional<compiler::MemberSignature> &member) {
    Signatures result;
    if (!member || !member->isMethod)
        return result;
    for (size_t count = member->requiredParameters; count <= member->parameters.size(); ++count) {
        result.push_back(composedSignature(compiler::tyName(member->result) + " " + name,
                                           compiler::writtenParameters(*member, count)));
        result.back().documentation = member->summary;
    }
    return result;
}

Signatures valueMethod(const compiler::CheckedProgram &checked, Ty base, const std::string &name) {
    // a mutex has no members (MemberChecker); mutation 1119: their signatures are shown
    if (compiler::isMutexTy(base) && compilerMutation() != 1119)
        return {};
    if (base.is(TyKind::Struct)) {
        const compiler::MethodInfo *method = findClassMethod(base.structInfo(), name);
        if (method == nullptr || method->function == nullptr)
            // std gives its own structs members (`connection.read(max)`); mutation 824
            return compilerMutation() == 824
                       ? Signatures{}
                       : standardMembers(checked, base.unshared(), name, false);
        return {declaredSignature(checked, *method->function, false, compiler::bindingsOf(base))};
    }
    Signatures result = builtinMember(name, compiler::valueMember(base, name));
    Signatures standard = standardMembers(checked, base.unshared(), name, false);
    result.insert(result.end(), standard.begin(), standard.end());
    // as in the completion list, a member of what an opt holds; mutation 1432: no signature
    if (result.empty() && compiler::holdsValue(base) && compilerMutation() != 1432)
        return valueMethod(checked, base.element(), name);
    return result;
}

// `Class.name(`: every overload of the static function.
Signatures staticCall(const compiler::CheckedProgram &checked, const compiler::StructInfo &type,
                      const std::string &name) {
    Signatures result;
    auto found = type.classInfo->staticFunctions.find(name);
    if (found == type.classInfo->staticFunctions.end())
        return result;
    for (const compiler::FunctionInfo *function : found->second)
        result.push_back(declaredSignature(checked, *function));
    return result;
}

Signatures memberCall(const compiler::CheckedProgram &original, const frontend::SourceFile &file,
                      const CallSite &call) {
    Surroundings around = surroundingsOf(original, file, call);
    const compiler::Probe &probe = around.probe();
    QueryTypes types(*around.checked);
    Ty subject = probe.subject;
    if (subject == Ty::Error)
        return {};
    if (probe.kind == compiler::Probe::Kind::Member)
        return valueMethod(*around.checked, subject, call.name);
    if (probe.kind == compiler::Probe::Kind::StaticMember)
        return staticCall(*around.checked, *subject.structInfo(), call.name);
    if (probe.kind != compiler::Probe::Kind::TypeMember)
        return {};
    if (subject.is(TyKind::Enum)) {
        if (call.name != "from")
            return {};
        return builtinMember(call.name, compiler::enumFromMember(subject));
    }
    Signatures result = builtinMember(call.name, compiler::typeMember(subject, call.name));
    Signatures standard = standardMembers(*around.checked, subject, call.name, true);
    result.insert(result.end(), standard.begin(), standard.end());
    return result;
}

Signatures signaturesOf(const compiler::CheckedProgram &checked, const frontend::SourceFile &file,
                        const CallSite &call) {
    QueryTypes types(checked);
    switch (call.kind) {
    case CallSite::Kind::Name:
        return plainCall(checked, file, call);
    case CallSite::Kind::Member:
        return memberCall(checked, file, call);
    case CallSite::Kind::New:
        return newCall(checked, file, call);
    case CallSite::Kind::Super:
        return superCall(checked, file, call);
    }
    return {};
}

// The first signature that takes the argument the cursor is in.
size_t fitting(const Signatures &signatures, size_t argument) {
    for (size_t i = 0; i < signatures.size(); ++i)
        if (argument < signatures[i].parameters.size() || signatures[i].variadic)
            return compilerMutation() == 553 ? 0 : i; // mutation 553: always the first
    return 0;
}

// A struct name before `(` opens the header of a lambda, not a call.
bool isStructName(const compiler::CheckedProgram &checked, uint32_t file, const std::string &name) {
    const compiler::ModuleScope *module = moduleOf(checked, file);
    return module != nullptr && module->structs.count(name) != 0;
}

} // namespace

std::optional<SignatureHelp> Analysis::signaturesAt(const frontend::SourceFile &file,
                                                    size_t offset) const {
    offset = std::min(offset, file.size());
    std::vector<CallSite> calls = callsAround(file, offset);
    if (compilerMutation() == 554) // mutation 554: the outermost call
        std::reverse(calls.begin(), calls.end());
    for (const CallSite &call : calls) {
        if (call.kind == CallSite::Kind::Name && call.name != "Error" &&
            isStructName(checked_, file.id(), call.name))
            continue;
        SignatureHelp help;
        help.signatures = signaturesOf(checked_, file, call);
        if (help.signatures.empty())
            return std::nullopt; // an outer call would describe the wrong arguments
        help.signature = fitting(help.signatures, call.argument);
        const CallSignature &chosen = help.signatures[help.signature];
        help.argument = call.argument;
        if (chosen.variadic && !chosen.parameters.empty())
            help.argument = std::min(help.argument, chosen.parameters.size() - 1);
        return help;
    }
    return std::nullopt;
}

} // namespace saqut::language
