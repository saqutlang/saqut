// BodyChecker: `let`/`const` without a written type (DECISIONS.md L-1.1). A literal or `new T(...)`
// gives the type; every other initializer is an error whose hint names the type when it is known.
// From here on the declaration is checked and emitted exactly like a typed one.
#include "compiler/check/BodyChecker.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// Forms that only have a type when the context gives one: checking them without one would add a
// second, misleading diagnostic.
bool needsContext(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Paren:
        return needsContext(*node.children[0]);
    case NodeKind::Null:
    case NodeKind::Lambda:
    case NodeKind::ArrayLiteral:
    case NodeKind::StructLiteral:
    case NodeKind::CopyArgument:
    case NodeKind::ShareArgument:
    case NodeKind::MoveArgument:
        return true;
    default:
        return false;
    }
}

bool canBeWritten(Ty type) {
    return type != Ty::Error && type != Ty::Void && !type.is(TyKind::Function);
}

} // namespace

// An integer literal is `int` (L-2.4): one that does not fit asks for a written type.
bool BodyChecker::reportWideLiteral(const SyntaxNode &declarator, bool isConst) {
    const SyntaxNode *literal = declarator.children[1];
    bool negated = literal->kind == NodeKind::Unary;
    if (negated)
        literal = literal->children[0];
    if (literal->kind != NodeKind::Integer)
        return false;
    bool fits = !literal->wide && literalFits(Ty::Int, literal->integerValue, negated);
    if (fits || compilerMutation() == 603) // mutation 603: no range check without a type
        return false;
    const char *wider = "decimal";
    if (!literal->wide && literalFits(Ty::Long, literal->integerValue, negated))
        wider = "long";
    else if (!literal->wide && !negated)
        wider = "ulong";
    context_.report(DiagnosticCode::LiteralOutOfRange, *declarator.children[1],
                    "the literal " + std::string(negated ? "-" : "") + std::string(literal->text) +
                        " does not fit int",
                    "write the type: `" + std::string(isConst ? "const " : "let ") +
                        std::string(declarator.text) + " : " + wider + " = ...`");
    return true;
}

InferredType BodyChecker::inferDeclaredType(const SyntaxNode &declarator, bool isConst) {
    const SyntaxNode &initializer = *declarator.children[1];
    Ty literal = literalTypeOf(initializer);
    if (literal != Ty::Error) {
        if (reportWideLiteral(declarator, isConst))
            return {Ty::Error, true};
        return {literal, false};
    }
    size_t before = context_.sink.errorCount();
    bool plainNew = isPlainNew(initializer);
    Ty actual = Ty::Error;
    // mutation 608: a form that needs a context is checked without one
    bool unchecked = needsContext(initializer) && compilerMutation() != 608;
    if (!unchecked)
        actual = expressions.checkValue(initializer, Ty::Error);
    bool reported = context_.sink.errorCount() != before;
    if (plainNew && actual != Ty::Error)
        return {actual, true};
    // an initializer with an error of its own stays with that one; a silent failure never does
    if (!reported && (unchecked || actual != Ty::Error ||
                      (before == 0 && compilerMutation() != 607))) // mutation 607: silent cycle
        reportMissingType(declarator, actual);
    return {canBeWritten(actual) ? actual : Ty(Ty::Error), true};
}

void BodyChecker::reportMissingType(const SyntaxNode &declarator, Ty actual) {
    if (compilerMutation() == 604) // mutation 604: any initializer gives the type
        return;
    std::string name(declarator.text);
    bool known = canBeWritten(actual) && compilerMutation() != 605; // mutation 605: no real type
    context_.report(
        DiagnosticCode::MissingTypeAnnotation, declarator,
        "`" + name + "` has no type: only a literal or `new T(...)` lets you leave it out",
        "write `" + name + " : " + (known ? tyName(actual) : std::string("type")) + "`");
}

// Globals whose type comes from checking their initializer go first, each after the ones its
// initializer names; a cycle leaves a type unknown and is reported.
void BodyChecker::checkModuleValues() {
    std::unordered_set<const ModuleValueInfo *> visited;
    for (auto &value : context_.program.values)
        if (needsCheckedType(*value))
            checkAfterDependencies(*value, *value->value, visited);
    for (auto &value : context_.program.values)
        if (!needsCheckedType(*value))
            checkModuleValue(*value);
}

bool BodyChecker::needsCheckedType(const ModuleValueInfo &value) const {
    return value.value != nullptr && isUntypedDeclarator(*value.node) &&
           literalTypeOf(*value.value) == Ty::Error;
}

void BodyChecker::checkAfterDependencies(ModuleValueInfo &value, const SyntaxNode &node,
                                         std::unordered_set<const ModuleValueInfo *> &visited) {
    bool root = &node == value.value;
    if (root && !visited.insert(&value).second)
        return;
    if (node.kind == NodeKind::Name && compilerMutation() != 606) { // mutation 606: source order
        auto found = value.module->values.find(std::string(node.text));
        if (found != value.module->values.end() && needsCheckedType(*found->second))
            checkAfterDependencies(*found->second, *found->second->value, visited);
    }
    if (node.kind == NodeKind::Member && node.children[0]->kind == NodeKind::Name) { // `C.x`
        auto found = value.module->structs.find(std::string(node.children[0]->text));
        if (found != value.module->structs.end() && found->second->classInfo != nullptr) {
            auto member = found->second->classInfo->staticValues.find(std::string(node.text));
            if (member != found->second->classInfo->staticValues.end() &&
                needsCheckedType(*member->second))
                checkAfterDependencies(*member->second, *member->second->value, visited);
        }
    }
    for (const SyntaxNode *child : node.children)
        checkAfterDependencies(value, *child, visited);
    if (root)
        checkModuleValue(value);
}

} // namespace saqut::compiler
