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

void TypeChecker::declareStruct(const SyntaxNode &node) {
    std::string name(node.text);
    if (name.empty())
        return; // the parser reported the missing name
    if (module_->structs.count(name) != 0 || typeKeyword(name) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "type `" + name + "` is already defined");
        return;
    }
    auto info = std::make_unique<StructInfo>();
    info->name = name;
    info->node = &node;
    info->module = module_;
    info->typeParameters = types_.declareTypeParameters(TypeResolver::typeParameterList(node));
    module_->structs[name] = info.get();
    program_.structs.push_back(std::move(info));
}

void TypeChecker::resolveStructFields(StructInfo &info) {
    body_.typeParameters = info.typeParameters; // a generic struct's fields may use them
    for (const SyntaxNode *field : info.node->children) {
        if (field->kind != NodeKind::Field || field->children.empty())
            continue; // a method (reported by the parser) or a broken field
        std::string name(field->text);
        Ty type = types_.resolveType(*field->children[0]);
        if (type == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *field, "a field cannot have type void");
            type = Ty::Error;
        }
        if (info.fieldIndex(name) >= 0) {
            report(DiagnosticCode::DuplicateDeclaration, *field,
                   "field `" + name + "` is already defined in `" + info.name + "`");
            continue;
        }
        info.fields.push_back({name, type, field});
    }
    body_.typeParameters.clear();
}

// A struct that contains itself through struct-typed fields (not opt, not array) is an error.
void TypeChecker::checkStructCycles() {
    for (auto &info : program_.structs) {
        std::vector<const StructInfo *> path;
        std::function<bool(const StructInfo &)> reaches = [&](const StructInfo &current) {
            for (const FieldInfo &field : current.fields) {
                if (!field.type.is(TyKind::Struct))
                    continue;
                const StructInfo *next = field.type.structInfo();
                if (next == info.get())
                    return true;
                if (std::find(path.begin(), path.end(), next) != path.end())
                    continue;
                path.push_back(next);
                if (reaches(*next))
                    return true;
            }
            return false;
        };
        if (compilerMutation() != 56 && reaches(*info)) // mutation 56: no recursion check
            report(DiagnosticCode::TypeMismatch, *info->node,
                   "struct `" + info->name + "` contains itself, so it could never be built",
                   "make the field an opt: `next : opt<" + info->name + ">`");
    }
}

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
