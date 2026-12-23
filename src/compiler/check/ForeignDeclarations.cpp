// ModuleDeclarer: `int name(...) : symbol from "runtime";`, a function of the standard library
// whose body is C++ (DECISIONS.md K-129). It is called like a runtime primitive;
// tools/GenerateForeign.cpp writes its C prototype from the same declaration.
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

namespace {

// What C++ sees: scalars and pointers to heap objects (a channel is one, borrowed).
// tools/GenerateForeign.cpp has the same list.
bool crossesToCpp(Ty type) {
    return type == Ty::Bool || type == Ty::Byte || type == Ty::Int || type == Ty::Uint ||
           type == Ty::Long || type == Ty::Ulong || type == Ty::Double || type == Ty::String ||
           type.is(TyKind::Array) || isChannelTy(type);
}

} // namespace

void ModuleDeclarer::declareForeignBody(FunctionInfo &info, const SyntaxNode &node) {
    const SyntaxNode &body = *node.children[2];
    info.foreign = true;
    info.primitive = true; // no body to check or emit; calls go straight to the symbol
    info.externName = std::string(body.text);
    if (!module_->isStandard && compilerMutation() != 341) { // mutation 341: users may declare them
        report(DiagnosticCode::UnsupportedSyntax, node,
               "a function without a body is only allowed in the standard library",
               "write the body in `{ ... }`");
        return;
    }
    if (!body.children.empty() && body.children[0]->text != "\"runtime\"")
        report(DiagnosticCode::UnsupportedSyntax, *body.children[0],
               "the only source of a function without a body is \"runtime\"");
    if (!info.typeParameters.empty())
        report(DiagnosticCode::UnsupportedSyntax, node, "a foreign function cannot be generic");
    for (Ty parameter : info.parameters)
        if (parameter != Ty::Error && !crossesToCpp(parameter))
            report(DiagnosticCode::TypeMismatch, node,
                   tyName(parameter) + " cannot be passed to C++",
                   "only numbers, bool, string and arrays cross");
    if (info.returnType != Ty::Error && info.returnType != Ty::Void &&
        !crossesToCpp(info.returnType))
        report(DiagnosticCode::TypeMismatch, node,
               tyName(info.returnType) + " cannot be returned from C++",
               "only numbers, bool, string and arrays cross");
}

} // namespace saqut::compiler
