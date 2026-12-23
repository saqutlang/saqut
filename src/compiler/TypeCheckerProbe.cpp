// Completion support (DECISIONS.md K-136): an editor checks the file with a placeholder name at the
// cursor; where the checker meets it, it notes what could be written there.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

// `object.<cursor>`
void TypeChecker::probeMember(const SyntaxNode &node) {
    const SyntaxNode &object = *node.children[0];
    Ty typeName = typeNameOf(object);
    if (typeName != Ty::Error) {
        context_.probe(Probe::Kind::TypeMember, typeName);
        return;
    }
    Ty base =
        object.kind == NodeKind::This ? checkThis(object, true) : checkValue(object, Ty::Error);
    context_.probe(Probe::Kind::Member, base);
}

} // namespace saqut::compiler
