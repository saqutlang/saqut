// Type checker: structs (#315, DECISIONS.md L-7.1-7.4). A struct is a nominal reference type.
// Names are declared first, fields resolved after, so a field may name a struct declared later.
// A struct may refer to itself only through opt (an opt field can be null; an array can be
// empty); containing itself directly could never be built.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <functional>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// `{field = value, ...}`: the struct comes from the context; every field that is not an opt is
// required; an omitted opt field is null.
Ty TypeChecker::checkStructLiteral(const SyntaxNode &node, Ty hint) {
    if (!hint.is(TyKind::Struct)) {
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
    for (const SyntaxNode *initializer : node.children) {
        std::string name(initializer->text);
        if (context_.isProbe(name))
            context_.probe(Probe::Kind::Field, hint);
        int index = info.fieldIndex(name);
        if (index < 0) {
            report(DiagnosticCode::UndefinedName, *initializer,
                   "`" + info.name + "` has no field `" + name + "`",
                   "available: " + fieldList(info));
            ok = false;
            if (!initializer->children.empty())
                checkValue(*initializer->children[0], Ty::Error);
            continue;
        }
        if (given[index]) {
            report(DiagnosticCode::DuplicateDeclaration, *initializer,
                   "field `" + name + "` is given twice");
            ok = false;
        }
        given[index] = true;
        if (initializer->children.empty())
            continue;
        Ty expected = substitute(info.fields[index].type, bindingsOf(hint));
        Ty actual = checkValue(*initializer->children[0], expected);
        if (actual != Ty::Error && expected != Ty::Error && !types_.accepts(expected, actual)) {
            report(DiagnosticCode::TypeMismatch, *initializer->children[0],
                   "field `" + name + "`: expected " + tyName(expected) + ", found " +
                       tyName(actual));
            ok = false;
        }
    }
    std::string missing;
    for (size_t i = 0; i < info.fields.size(); ++i)
        if (!given[i] && !info.fields[i].type.is(TyKind::Optional))
            missing += (missing.empty() ? "" : ", ") + info.fields[i].name;
    if (!missing.empty() && compilerMutation() != 57) { // mutation 57: a missing field is accepted
        report(DiagnosticCode::TypeMismatch, node,
               "missing field(s) of `" + info.name + "`: " + missing,
               "every field that is not an opt must be given");
        ok = false;
    }
    return ok ? hint : Ty::Error;
}

std::string TypeChecker::fieldList(const StructInfo &info) {
    std::string text;
    for (const FieldInfo &field : info.fields)
        text += (text.empty() ? "" : ", ") + field.name;
    return text;
}

// `p.field`: the field's type; the emitter reads it by index.
Ty TypeChecker::checkFieldAccess(const SyntaxNode &node, Ty base) {
    const StructInfo &info = *base.structInfo();
    std::string name(node.text);
    int index = info.fieldIndex(name);
    if (index < 0) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no field `" + name + "`", "available: " + fieldList(info));
        return Ty::Error;
    }
    program_.fieldIndices[&node] = index;
    return substitute(info.fields[index].type, bindingsOf(base)); // `Pair<int, string>.first`
}

} // namespace saqut::compiler
