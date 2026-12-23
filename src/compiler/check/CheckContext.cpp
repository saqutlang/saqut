// See CheckContext.h.
#include "compiler/check/CheckContext.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

using frontend::NodeKind;

void CheckContext::report(DiagnosticCode code, const SyntaxNode &node, std::string message,
                          std::string hint) {
    sink.error(code, node.span, std::move(message), std::move(hint));
}

void CheckContext::expectUnknown(const SyntaxNode &value) {
    // mutation 647: a literal of an unknown type is reported too
    if (!unknownTypeReported || compilerMutation() == 647)
        return;
    switch (value.kind) {
    case NodeKind::ArrayLiteral:
    case NodeKind::Paren:
        for (const SyntaxNode *child : value.children)
            expectUnknown(*child);
        break;
    case NodeKind::StructLiteral:
        for (const SyntaxNode *field : value.children)
            if (!field->children.empty())
                expectUnknown(*field->children[0]);
        break;
    case NodeKind::Null:
        break;
    default:
        return;
    }
    unknownExpected.insert(&value);
}

Ty CheckContext::record(const SyntaxNode &node, Ty type) {
    program.types[&node] = type;
    return type;
}

void CheckContext::probe(Probe::Kind kind, Ty subject) {
    Probe &result = program.record.probe;
    if (result.kind != Probe::Kind::None)
        return; // the first visit knows the scope
    result.kind = kind;
    result.subject = subject;
    result.module = module;
    result.currentClass = body.currentClass;
    for (const auto &scope : body.scopes) // outer first: an inner declaration replaces it
        for (const auto &[name, symbol] : scope)
            if (compilerMutation() == 284) // mutation 284: the outermost declaration wins
                result.locals.emplace(name, symbol.declaredAt);
            else
                result.locals[name] = symbol.declaredAt;
}

} // namespace saqut::compiler
