// Completion support (DECISIONS.md K-136): an editor checks the file with a placeholder name at the
// cursor; where the checker meets it, it notes what could be written there.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

void TypeChecker::probe(Probe::Kind kind, Ty subject) {
    Probe &result = program_.record.probe;
    if (result.kind != Probe::Kind::None)
        return; // the first visit knows the scope
    result.kind = kind;
    result.subject = subject;
    result.module = module_;
    result.currentClass = body_.currentClass;
    for (const auto &scope : body_.scopes) // outer first: an inner declaration replaces it
        for (const auto &[name, symbol] : scope)
            if (compilerMutation() == 284) // mutation 284: the outermost declaration wins
                result.locals.emplace(name, symbol.declaredAt);
            else
                result.locals[name] = symbol.declaredAt;
}

// `object.<cursor>`
void TypeChecker::probeMember(const SyntaxNode &node) {
    const SyntaxNode &object = *node.children[0];
    Ty typeName = typeNameOf(object);
    if (typeName != Ty::Error) {
        probe(Probe::Kind::TypeMember, typeName);
        return;
    }
    Ty base =
        object.kind == NodeKind::This ? checkThis(object, true) : checkValue(object, Ty::Error);
    probe(Probe::Kind::Member, base);
}

} // namespace saqut::compiler
