// The initializers that give a variable its type (DECISIONS.md L-1.1).
#include "compiler/check/InferredType.h"

#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// Only a written point: `1e5` is a double, but the decision names literals with a point.
Ty numberTypeOf(const SyntaxNode &node) {
    if (node.kind == NodeKind::Integer)
        return Ty::Int;
    bool pointed = node.text.find('.') != std::string_view::npos ||
                   compilerMutation() == 600; // mutation 600: `1e5` needs no type
    return node.kind == NodeKind::Double && pointed ? Ty::Double : Ty::Error;
}

} // namespace

Ty literalTypeOf(const SyntaxNode &initializer) {
    switch (initializer.kind) {
    case NodeKind::Bool:
        return Ty::Bool;
    case NodeKind::String:
        return Ty::String;
    case NodeKind::Integer:
    case NodeKind::Double:
        return numberTypeOf(initializer);
    case NodeKind::Unary:
        return initializer.text == "-" ? numberTypeOf(*initializer.children[0]) : Ty(Ty::Error);
    case NodeKind::Paren: // mutation 601: a parenthesized literal needs no type
        return compilerMutation() == 601 ? literalTypeOf(*initializer.children[0]) : Ty(Ty::Error);
    default:
        return Ty::Error;
    }
}

bool isPlainNew(const SyntaxNode &initializer) {
    // `channel<T>(n)`, `mutex<T>(v)` and `atomic<T>(v)` carry their keyword as the node's text
    return initializer.kind == NodeKind::New &&
           (initializer.text.empty() || compilerMutation() == 602); // mutation 602
}

bool isUntypedDeclarator(const SyntaxNode &declarator) {
    return declarator.children.size() > 1 && declarator.children[0]->kind == NodeKind::Missing;
}

} // namespace saqut::compiler
