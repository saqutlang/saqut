// ExpressionChecker: array and struct literals and `a[i]` (DECISIONS.md L-7, L-9).
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// `[a, b]`: the element type comes only from the context (`let a : int[] = [1, 2];`); without one
// the literal is an error (DECISIONS.md L-9.2), also `[]`.
Ty ExpressionChecker::checkArrayLiteral(const SyntaxNode &node, Ty hint) {
    if (!hint.is(TyKind::Array)) {
        if (context_.expectsUnknown(node))
            ; // the unknown type is reported
        else if (hint != Ty::Error)
            report(DiagnosticCode::TypeMismatch, node,
                   "an array literal cannot be used as " + tyName(hint));
        else
            report(DiagnosticCode::TypeMismatch, node,
                   "the element type of this array literal is not known",
                   "declare it first: `let values : int[] = [1, 2];`");
        for (const SyntaxNode *element : node.children)
            checkValue(*element, Ty::Error);
        return Ty::Error;
    }
    Ty element = hint.element();
    bool ok = true;
    for (const SyntaxNode *item : node.children) {
        Ty actual = checkValue(*item, element);
        if (actual == Ty::Error) {
            ok = false;
        } else if (!types_.accepts(element, actual) && compilerMutation() != 37) { // mutation 37
            report(DiagnosticCode::TypeMismatch, *item,
                   "array element: expected " + tyName(element) + ", found " + tyName(actual),
                   TypeResolver::resultHint(element, actual, check_.canPropagate()));
            ok = false;
        }
    }
    return ok ? hint : Ty::Error;
}

// `{field = value, ...}`: the struct comes from the context; every field that is not an opt is
// required; an omitted opt field is null.
Ty ExpressionChecker::checkStructLiteral(const SyntaxNode &node, Ty hint) {
    if (!hint.is(TyKind::Struct)) {
        if (!context_.expectsUnknown(node))
            report(DiagnosticCode::TypeMismatch, node,
                   hint == Ty::Error ? std::string("the struct type of this literal is not known")
                                     : "a struct literal cannot be used as " + tyName(hint),
                   "declare it first: `let p : Point = {x = 1, y = 2};`");
        for (const SyntaxNode *field : node.children)
            if (!field->children.empty())
                checkValue(*field->children[0], Ty::Error);
        return Ty::Error;
    }
    const StructInfo &info = *hint.structInfo();
    if (info.externHandle) { // only C makes one
        report(DiagnosticCode::TypeMismatch, node,
               "`" + info.name + "` is a handle of a C library: it cannot be written as a literal",
               "a function of the `extern` block that returns it gives one");
        for (const SyntaxNode *field : node.children)
            if (!field->children.empty())
                checkValue(*field->children[0], Ty::Error);
        return Ty::Error;
    }
    if (info.classInfo != nullptr) { // DECISIONS.md L-7.5: `new` only
        report(DiagnosticCode::TypeMismatch, node,
               "`" + info.name + "` is a class: create it with `new " + info.name + "(...)`");
        for (const SyntaxNode *field : node.children)
            if (!field->children.empty())
                checkValue(*field->children[0], Ty::Error);
        return Ty::Error;
    }
    std::vector<bool> given(info.fields.size(), false);
    bool ok = true;
    for (const SyntaxNode *initializer : node.children)
        ok = checkFieldInitializer(*initializer, hint, given) && ok;
    std::string missing;
    // `Error` needs only its message: `type` is Other and `code` "" (DECISIONS.md K-169)
    bool isError = hint.structInfo() == program_.errorStruct;
    for (size_t i = 0; i < info.fields.size(); ++i)
        if (!given[i] && !info.fields[i].type.is(TyKind::Optional) &&
            !(isError && info.fields[i].name != "message"))
            missing += (missing.empty() ? "" : ", ") + info.fields[i].name;
    if (!missing.empty() && compilerMutation() != 57) { // mutation 57: a missing field is accepted
        report(DiagnosticCode::TypeMismatch, node,
               "missing field(s) of `" + info.name + "`: " + missing,
               "every field that is not an opt must be given");
        ok = false;
    }
    return ok ? hint : Ty::Error;
}

// One `name = value` of a struct literal. False: it was reported.
bool ExpressionChecker::checkFieldInitializer(const SyntaxNode &initializerNode, Ty hint,
                                              std::vector<bool> &given) {
    const SyntaxNode *initializer = &initializerNode;
    const StructInfo &info = *hint.structInfo();
    bool ok = true;
    std::string name(initializer->text);
    if (context_.isProbe(name))
        context_.probe(Probe::Kind::Field, hint);
    int index = info.fieldIndex(name);
    if (index < 0) {
        report(DiagnosticCode::UndefinedName, *initializer,
               "`" + info.name + "` has no field `" + name + "`",
               "available: " + MemberChecker::fieldList(info));
        ok = false;
        if (!initializer->children.empty())
            checkValue(*initializer->children[0], Ty::Error);
        return false;
    }
    if (name == "stack" && hint.structInfo() == program_.errorStruct) {
        report(DiagnosticCode::TypeMismatch, *initializer,
               "the `stack` of an Error cannot be given: the program records it");
        if (!initializer->children.empty())
            checkValue(*initializer->children[0], Ty::Error);
        return false;
    }
    if (given[index]) {
        report(DiagnosticCode::DuplicateDeclaration, *initializer,
               "field `" + name + "` is given twice");
        ok = false;
    }
    given[index] = true;
    if (initializer->children.empty())
        return ok;
    Ty expected = substitute(info.fields[index].type, bindingsOf(hint));
    if (expected == Ty::Error)
        context_.expectUnknown(*initializer->children[0]);
    Ty actual = checkValue(*initializer->children[0], expected);
    if (actual != Ty::Error && expected != Ty::Error && !types_.accepts(expected, actual)) {
        report(DiagnosticCode::TypeMismatch, *initializer->children[0],
               "field `" + name + "`: expected " + tyName(expected) + ", found " + tyName(actual),
               TypeResolver::resultHint(expected, actual, check_.canPropagate()));
        ok = false;
    }
    return ok;
}

// `a[i]`: arrays only (a string is indexed with `s.at(i)`); the index is an int.
Ty ExpressionChecker::checkIndex(const SyntaxNode &node) {
    Ty base = demand(*node.children[0], checkValue(*node.children[0], Ty::Error));
    Ty index = checkValue(*node.children[1], Ty::Int);
    if (index != Ty::Error && index != Ty::Int)
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "an index must be int, found " + tyName(index),
               "convert explicitly, for example `i as int`");
    if (base == Ty::Error)
        return Ty::Error;
    if (!base.is(TyKind::Array)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "only an array can be indexed, found " + tyName(base));
        return Ty::Error;
    }
    if (index != Ty::Int)
        return Ty::Error;
    return base.isShared() ? Ty::sharedOf(base.element()) : base.element();
}

} // namespace saqut::compiler
