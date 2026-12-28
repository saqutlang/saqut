// `textDocument/semanticTokens` (full and range): what each name means, which the grammar of the
// editor cannot know. Keywords, literals and built-in names are left to the grammar.
#include "language/FeatureSupport.h"
#include "language/Features.h"
#include "language/Index.h"

#include <algorithm>
#include <unordered_set>

namespace saqut::language {

namespace json = llvm::json;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The legend: these numbers are the protocol's answer, in the order `initialize` names them.
enum Type {
    kClass,
    kInterface,
    kStruct,
    kEnum,
    kEnumMember,
    kTypeParameter,
    kParameter,
    kVariable,
    kProperty,
    kFunction,
    kMethod
};
constexpr const char *kTypeNames[] = {"class",      "interface",     "struct",    "enum",
                                      "enumMember", "typeParameter", "parameter", "variable",
                                      "property",   "function",      "method"};
constexpr const char *kModifierNames[] = {"declaration", "readonly", "static", "defaultLibrary"};
constexpr unsigned kDeclaration = 1, kReadonly = 2, kStatic = 4, kDefaultLibrary = 8;

struct Constants {
    std::unordered_set<const SyntaxNode *> readonly, statics;
};

Constants constantsOf(const compiler::CheckedProgram &checked) {
    Constants result;
    for (const auto &module : checked.sources().modules)
        for (const SyntaxNode *node : frontend::collectNodes(*module.unit)) {
            if (node->kind == NodeKind::Const)
                for (const SyntaxNode *declarator : node->children) {
                    result.readonly.insert(declarator);
                    if (node->modifier == "static")
                        result.statics.insert(declarator);
                }
            if ((node->kind == NodeKind::ForEachStatement ||
                 node->kind == NodeKind::ForEachExpression ||
                 node->kind == NodeKind::ForEachValue) &&
                node->isConst)
                result.readonly.insert(node);
            if (node->kind == NodeKind::Function && node->modifier == "static")
                result.statics.insert(node);
        }
    return result;
}

std::optional<Type> typeOf(const SyntaxNode &declaration) {
    switch (declaration.kind) {
    case NodeKind::Class:
        return kClass;
    case NodeKind::Interface:
        return kInterface;
    case NodeKind::Struct:
    case NodeKind::ExternHandle:
        return kStruct;
    case NodeKind::Enum:
        return kEnum;
    case NodeKind::EnumMember:
        return kEnumMember;
    case NodeKind::TypeParameter:
        return kTypeParameter;
    case NodeKind::Parameter:
        return kParameter;
    case NodeKind::Field:
        return kProperty;
    case NodeKind::Function:
        return kFunction;
    case NodeKind::Method: // a constructor is written with the class's name
        return !declaration.children.empty() && declaration.children[0]->kind == NodeKind::Missing
                   ? kClass
                   : kMethod;
    case NodeKind::Declarator:
    case NodeKind::Catch:
    case NodeKind::LockStatement:
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
    case NodeKind::ForEachValue:
        return kVariable;
    default:
        return std::nullopt;
    }
}

json::Value tokensOf(FeatureContext &context, const json::Object &params, size_t begin, size_t end,
                     const FeatureTarget &target) {
    const compiler::CheckedProgram &checked = target.analysis->checked();
    QueryTypes types(checked);
    std::vector<Occurrence> index = buildIndex(checked);
    std::erase_if(index, [&](const Occurrence &occurrence) {
        return occurrence.name.file != target.file->id() || occurrence.name.end < begin ||
               occurrence.name.begin > end || !occurrence.declaration;
    });
    std::stable_sort(index.begin(), index.end(), [](const Occurrence &a, const Occurrence &b) {
        return a.name.begin < b.name.begin;
    });
    Constants constants = constantsOf(checked);
    LineIndex lines(target.file->text());
    json::Array data;
    Position last;
    size_t written = 0;
    for (const Occurrence &occurrence : index) {
        const SyntaxNode &declaration = *occurrence.declaration;
        std::optional<Type> type = typeOf(declaration);
        // `this` and `super` stay the grammar's
        bool keyword = occurrence.node && (occurrence.node->kind == NodeKind::This ||
                                           occurrence.node->kind == NodeKind::Super);
        if (!type || keyword || occurrence.name.begin < written)
            continue;
        unsigned modifiers = 0;
        if (occurrence.isDeclaration)
            modifiers |= kDeclaration;
        if (constants.readonly.count(&declaration))
            modifiers |= kReadonly;
        if (constants.statics.count(&declaration))
            modifiers |= kStatic;
        if (checked.sources().modules[declaration.span.file].isStandard)
            modifiers |= kDefaultLibrary;
        Position start = lines.positionAt(occurrence.name.begin);
        Position stop = lines.positionAt(occurrence.name.end);
        if (stop.line != start.line)
            continue;
        uint32_t line = start.line - last.line;
        data.push_back(line);
        data.push_back(line == 0 ? start.character - last.character : start.character);
        data.push_back(stop.character - start.character);
        data.push_back(static_cast<int>(*type));
        data.push_back(modifiers);
        last = start;
        written = occurrence.name.end;
    }
    return json::Object{{"data", std::move(data)}};
}

} // namespace

json::Object semanticTokensCapability() {
    json::Array types, modifiers;
    for (const char *name : kTypeNames)
        types.push_back(name);
    for (const char *name : kModifierNames)
        modifiers.push_back(name);
    json::Object legend{{"tokenTypes", std::move(types)}, {"tokenModifiers", std::move(modifiers)}};
    return json::Object{{"legend", std::move(legend)}, {"full", true}, {"range", true}};
}

json::Value semanticTokensFull(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    if (!target.file)
        return nullptr;
    return tokensOf(context, params, 0, target.file->size(), target);
}

json::Value semanticTokensRange(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    const json::Object *range = params.getObject("range");
    if (!target.file || !range)
        return nullptr;
    LineIndex lines(target.file->text());
    std::optional<size_t> begin = offsetOfPosition(lines, range->getObject("start"));
    std::optional<size_t> end = offsetOfPosition(lines, range->getObject("end"));
    if (!begin || !end)
        return nullptr;
    return tokensOf(context, params, *begin, *end, target);
}

} // namespace saqut::language
