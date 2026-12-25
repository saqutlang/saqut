// for-each over a class (DECISIONS.md K-161). The protocol is structural: a public `iterator()`
// returns an object with public `next() : bool` and `value()`, and `key()` for two names.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

namespace {

bool isObjectTy(Ty type) {
    return type.structInfo() != nullptr && type.structInfo()->classInfo != nullptr;
}

std::string keyword(const SyntaxNode &binding) { return binding.isConst ? "const " : "let "; }

} // namespace

MethodInfo *FlowChecker::walkMethod(const SyntaxNode &at, Ty owner, const std::string &name,
                                    Ty &result) {
    MethodInfo *method = TypeResolver::findMethod(owner.structInfo(), name);
    std::string full = "`" + tyName(owner) + "." + name + "`";
    if (method == nullptr) {
        report(DiagnosticCode::TypeMismatch, at,
               "for-each cannot walk this: `" + tyName(owner) + "` has no method `" + name + "()`",
               name == "iterator" ? "add `public W iterator()` that returns the walker"
                                  : "a walker needs `public bool next()` and `public T value()`");
        return nullptr;
    }
    if (method->access != "public" && compilerMutation() != 872) { // mutation 872
        report(DiagnosticCode::TypeMismatch, at, full + " must be public for for-each");
        return nullptr;
    }
    FunctionInfo signature = TypeResolver::boundSignature(*method->function, owner);
    if (!signature.parameters.empty() || !method->function->typeParameters.empty()) {
        report(DiagnosticCode::TypeMismatch, at, full + " must take no parameters for for-each");
        return nullptr;
    }
    result = signature.returnType;
    uses_.noteMethodCall(*method);
    return method;
}

void FlowChecker::checkClassForEach(const SyntaxNode &node, Ty declared, Ty sequence) {
    const SyntaxNode &source = *node.children[1];
    const SyntaxNode *second = node.children.size() > 3 ? node.children[3] : nullptr;
    TypedProgram::ClassLoop loop;
    Ty walker = Ty::Error, has = Ty::Error, valueType = Ty::Error, keyType = Ty::Error;
    loop.iterator = walkMethod(source, sequence, "iterator", walker);
    if (loop.iterator != nullptr && !isObjectTy(walker)) {
        bool wrapped = walker.is(TyKind::Result) || walker.is(TyKind::Optional);
        report(DiagnosticCode::TypeMismatch, source,
               "`iterator()` must return the walker object, found " + tyName(walker),
               wrapped ? "open it inside `iterator()` and return the object itself" : "");
        loop.iterator = nullptr;
    }
    if (loop.iterator != nullptr) {
        loop.next = walkMethod(source, walker, "next", has);
        if (loop.next != nullptr && has != Ty::Bool)
            report(DiagnosticCode::TypeMismatch, source,
                   "`" + tyName(walker) + ".next` must return bool, found " + tyName(has));
        loop.value = walkMethod(source, walker, "value", valueType);
        if (loop.value != nullptr && valueType == Ty::Void)
            report(DiagnosticCode::TypeMismatch, source,
                   "`" + tyName(walker) + ".value` must return the value, found void");
        ModuleScope *home = walker.structInfo()->module;
        if (home != nullptr && home->isStandard &&
            TypeResolver::findMethod(walker.structInfo(), "stale") != nullptr) {
            Ty unused = Ty::Error;
            loop.stale = walkMethod(source, walker, "stale", unused);
        }
        MethodInfo *key = TypeResolver::findMethod(walker.structInfo(), "key");
        if (second != nullptr) {
            loop.key = walkMethod(source, walker, "key", keyType);
        } else if (key != nullptr && key->access == "public" && key->function->parameters.empty() &&
                   compilerMutation() != 868) { // mutation 868: a map is walked with one name
            // `keys()` is offered only when the class has it (mutation 1016: always)
            MethodInfo *keys = TypeResolver::findMethod(sequence.structInfo(), "keys");
            bool walksKeys =
                keys != nullptr && keys->access == "public" && keys->function->parameters.empty();
            std::string hint = "write a name for the key and one for the value";
            if (walksKeys || compilerMutation() == 1016)
                hint += ", or walk `keys()`";
            report(DiagnosticCode::TypeMismatch, node,
                   "`" + tyName(sequence) + "` gives a key and a value in each round", hint);
        }
    }
    // the first name takes the key when there are two
    Ty first = second != nullptr ? keyType : valueType;
    if (declared != Ty::Error && first != Ty::Error && first != Ty::Void && declared != first &&
        compilerMutation() != 869) // mutation 869: the loop variable's type is not checked
        report(DiagnosticCode::TypeMismatch, node,
               "the loop variable has type " + tyName(declared) + " but " +
                   (second != nullptr ? "the keys are " : "the values are ") + tyName(first),
               "write `" + keyword(node) + std::string(node.text) + " : " + tyName(first) + "`");
    if (second != nullptr) {
        Ty written = types_.resolveType(*second->children[0]);
        if (written != Ty::Error && valueType != Ty::Error && valueType != Ty::Void &&
            written != valueType)
            report(DiagnosticCode::TypeMismatch, *second,
                   "the loop variable has type " + tyName(written) + " but the values are " +
                       tyName(valueType),
                   "write `" + std::string(second->text) + " : " + tyName(valueType) + "`");
    }
    if (loop.iterator != nullptr && loop.next != nullptr && loop.value != nullptr)
        program_.classLoops[&node] = loop;
    checkForEachBody(node, declared, false);
}

} // namespace saqut::compiler
