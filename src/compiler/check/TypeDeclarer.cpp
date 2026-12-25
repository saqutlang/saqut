// TypeDeclarer: structs, enums and the built-in Error.
#include "compiler/check/TypeDeclarer.h"
#include "runtime/error_kinds.h"
#include "support/CompilerMutation.h"
#include <algorithm>
#include <functional>
#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The built-in `Error { message, type, code, cause, stack }` and the enum `ErrorType` of its `type`
// (DECISIONS.md L-8.6, K-169), declared before the user's types.
void TypeDeclarer::declareErrorType() {
    auto kinds = std::make_unique<EnumInfo>();
    kinds->name = "ErrorType";
    for (const char *name : {
#define SAQUT_ERROR_KIND_NAME(kind) #kind,
             SAQUT_ERROR_KINDS(SAQUT_ERROR_KIND_NAME)
#undef SAQUT_ERROR_KIND_NAME
         })
        kinds->members.push_back({name, static_cast<int64_t>(kinds->members.size())});
    program_.errorTypeEnum = kinds.get();
    module_->enums["ErrorType"] = kinds.get();
    program_.enums.push_back(std::move(kinds));

    // the path of an Error (runtime/error_trail.h): no file can name this type
    auto trail = std::make_unique<StructInfo>();
    trail->name = "ErrorTrail";
    trail->fields.push_back({"site", Ty::String, nullptr});
    trail->fields.push_back({"before", Ty::optionalOf(Ty::structOf(trail.get())), nullptr});
    trail->fields.push_back({"count", Ty::Int, nullptr});
    trail->fields.push_back({"skipped", Ty::Int, nullptr});

    auto info = std::make_unique<StructInfo>();
    info->name = "Error";
    info->fields.push_back({"message", Ty::String, nullptr});
    info->fields.push_back({"type", Ty::enumOf(program_.errorTypeEnum), nullptr});
    info->fields.push_back({"code", Ty::String, nullptr});
    info->fields.push_back({"cause", Ty::optionalOf(Ty::structOf(info.get())), nullptr});
    info->fields.push_back({"stack", Ty::structOf(trail.get()), nullptr});
    program_.structs.push_back(std::move(trail));
    program_.errorStruct = info.get();
    module_->structs["Error"] = info.get();
    program_.structs.push_back(std::move(info));
}

void TypeDeclarer::declareStruct(const SyntaxNode &node) {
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

void TypeDeclarer::resolveStructFields(StructInfo &info) {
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
void TypeDeclarer::checkStructCycles() {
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
                   info->layout != nullptr // no `opt` field in C
                       ? std::string("a C struct holds its inner structs, not pointers to them")
                       : "make the field an opt: `next : opt<" + info->name + ">`");
    }
}

void TypeDeclarer::declareEnum(const SyntaxNode &node) {
    std::string name(node.text);
    if (name.empty())
        return;
    if (module_->structs.count(name) != 0 || module_->enums.count(name) != 0 ||
        typeKeyword(name) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "type `" + name + "` is already defined");
        return;
    }
    auto info = std::make_unique<EnumInfo>();
    info->name = name;
    info->node = &node;
    int64_t next = 0;
    std::set<int64_t> values;
    for (const SyntaxNode *member : node.children) {
        std::string memberName(member->text);
        if (info->memberIndex(memberName) >= 0) {
            report(DiagnosticCode::DuplicateDeclaration, *member,
                   "`" + name + "." + memberName + "` is defined twice");
            continue;
        }
        int64_t value = member->hasValue ? static_cast<int64_t>(member->integerValue) : next;
        if (value > INT32_MAX) {
            report(DiagnosticCode::LiteralOutOfRange, *member,
                   "an enum value must fit int, found " + std::to_string(value));
            value = 0;
        }
        if (!values.insert(value).second)
            report(DiagnosticCode::DuplicateDeclaration, *member,
                   "the value " + std::to_string(value) + " is used twice in `" + name + "`");
        info->members.push_back({memberName, value});
        next = value + 1;
    }
    module_->enums[name] = info.get();
    program_.enums.push_back(std::move(info));
}

} // namespace saqut::compiler
