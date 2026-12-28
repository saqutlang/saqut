// `textDocument/typeDefinition` (the type of the thing under the cursor) and
// `textDocument/implementation` (the classes behind an interface, a base class or one of their
// methods).
#include "compiler/ProgramInfo.h"
#include "compiler/TypeTable.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"
#include "language/Index.h"
#include "language/ProjectReferences.h"
#include "language/Signature.h"
#include "language/Uri.h"

#include <deque>
#include <map>
#include <set>

namespace saqut::language {

namespace json = llvm::json;
using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The classes and project files looked at for one request.
constexpr size_t kMaxImplementations = 64;

bool isTypeDeclaration(const SyntaxNode &node) {
    return node.kind == NodeKind::Class || node.kind == NodeKind::Struct ||
           node.kind == NodeKind::Interface || node.kind == NodeKind::Enum ||
           node.kind == NodeKind::ExternHandle;
}

// The type a name stands for: of the expression that writes it, else of its declaration.
Ty typeUnder(const compiler::CheckedProgram &checked, const Occurrence &found) {
    const compiler::TypedProgram &program = checked.program();
    if (found.node)
        if (auto type = program.types.find(found.node);
            type != program.types.end() && type->second != Ty::Error)
            return type->second;
    const SyntaxNode *declaration = found.declaration;
    if (!declaration)
        return Ty::Error;
    for (const auto &function : program.functions)
        if (function->node == declaration)
            return function->returnType;
    for (const auto &module : program.modules)
        for (const auto &[name, structure] : module->structs)
            for (const compiler::FieldInfo &field : structure->fields)
                if (field.node == declaration)
                    return field.type;
    return SignatureWriter(checked).typeOf(*declaration);
}

// What `opt<T[]>` and its like hold, down to a named type.
const SyntaxNode *namedTypeNode(Ty type) {
    while (type.is(TyKind::Array) || type.is(TyKind::Optional) || type.is(TyKind::Result) ||
           type.is(TyKind::Weak) || type.is(TyKind::Function))
        type = type.element();
    if (type.is(TyKind::Struct))
        return type.structInfo()->node;
    if (type.is(TyKind::Enum))
        return type.enumInfo()->node;
    return nullptr;
}

// A declaration of a class or interface that the search starts from or has reached.
struct Declared {
    std::string path;
    size_t name = 0; // byte offset of its name
};

class Implementations {
  public:
    Implementations(FeatureContext &context, std::string method)
        : context_(context), method_(std::move(method)) {}

    json::Array run(const Analysis &analysis, const Declared &start) {
        std::deque<Declared> queue{start};
        std::set<std::pair<std::string, size_t>> seen{{canonicalPath(start.path), start.name}};
        const Analysis *current = &analysis;
        std::unique_ptr<Analysis> own;
        while (!queue.empty() && seen.size() <= kMaxImplementations) {
            Declared next = queue.front();
            queue.pop_front();
            if (!current) {
                own = Analysis::analyze(next.path, [&](const std::string &path, std::string &why) {
                    std::optional<std::string> text = textOfFile(context_.documents, path);
                    if (!text)
                        why = "cannot read";
                    return text;
                });
                current = own.get();
            }
            if (const frontend::SourceFile *file = current->file(next.path))
                for (const Declared &derived : derivedFrom(*current, *file, next.name))
                    if (seen.insert({canonicalPath(derived.path), derived.name}).second)
                        queue.push_back(derived);
            current = nullptr;
        }
        return std::move(result_);
    }

  private:
    const ParsedText *parsed(const std::string &path) {
        auto found = files_.find(path);
        if (found == files_.end()) {
            std::optional<std::string> text = textOfFile(context_.documents, path);
            if (!text)
                return nullptr;
            found = files_.emplace(path, parseText(path, *text)).first;
        }
        return &found->second;
    }

    // The classes that name the declaration at `offset` in `extends` or `implements`.
    std::vector<Declared> derivedFrom(const Analysis &analysis, const frontend::SourceFile &file,
                                      size_t offset) {
        std::vector<Declared> derived;
        References references =
            projectReferences(analysis, file, offset, context_.project, context_.documents);
        for (const Location &use : references.uses) {
            if (use.isStandard)
                continue;
            const ParsedText *text = parsed(use.file->name());
            if (!text)
                continue;
            std::vector<const SyntaxNode *> chain = nodesAt(*text->tree.root, use.span.begin);
            const SyntaxNode *owner = nullptr;
            bool isBase = false;
            for (const SyntaxNode *node : chain) {
                if (node->kind == NodeKind::Class || node->kind == NodeKind::Interface)
                    owner = node;
                if (node->kind == NodeKind::ClassBase || node->kind == NodeKind::ClassInterfaces)
                    isBase = true;
            }
            frontend::SourceSpan name;
            if (!owner || !isBase || !writtenName(*text->file, *owner, name))
                continue;
            derived.push_back({use.file->name(), name.begin});
            report(*text, *owner, name);
        }
        return derived;
    }

    void report(const ParsedText &text, const SyntaxNode &owner, frontend::SourceSpan name) {
        if (method_.empty())
            return add(text, name);
        for (const SyntaxNode *member : owner.children) {
            std::vector<const SyntaxNode *> members{member};
            if (member->kind == NodeKind::MemberGroup)
                members = member->children;
            for (const SyntaxNode *item : members) {
                frontend::SourceSpan span;
                bool hasBody =
                    !item->children.empty() && item->children.back()->kind == NodeKind::Block;
                if (item->kind == NodeKind::Method && item->text == method_ && hasBody &&
                    writtenName(*text.file, *item, span))
                    add(text, span);
            }
        }
    }

    void add(const ParsedText &text, frontend::SourceSpan span) {
        LineIndex lines(text.file->text());
        std::string uri = context_.publisher.uriOf(*text.file, false);
        if (reported_.insert({uri, span.begin}).second)
            result_.push_back(
                json::Object{{"uri", jsonText(uri)}, {"range", rangeJson(lines, span)}});
    }

    FeatureContext &context_;
    std::string method_; // empty: the classes themselves
    std::map<std::string, ParsedText> files_;
    std::set<std::pair<std::string, size_t>> reported_;
    json::Array result_;
};

struct Cursor {
    FeatureTarget target;
    std::vector<Occurrence> index;
    const Occurrence *found = nullptr;
};

Cursor cursorOf(FeatureContext &context, const json::Object &params) {
    Cursor cursor;
    cursor.target = featureTarget(context.documents, uriOfRequest(params));
    if (!cursor.target.file)
        return cursor;
    LineIndex lines(cursor.target.file->text());
    std::optional<size_t> offset = offsetOfPosition(lines, params.getObject("position"));
    if (!offset)
        return cursor;
    cursor.index = buildIndex(cursor.target.analysis->checked());
    cursor.found = occurrenceAt(cursor.index, cursor.target.file->id(), *offset);
    return cursor;
}

} // namespace

json::Value typeDefinition(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    if (!target.file)
        return nullptr;
    const compiler::CheckedProgram &checked = target.analysis->checked();
    QueryTypes types(checked);
    Cursor cursor = cursorOf(context, params);
    if (!cursor.found)
        return nullptr;
    const SyntaxNode *type = cursor.found->declaration;
    if (!type || !isTypeDeclaration(*type))
        type = namedTypeNode(typeUnder(checked, *cursor.found));
    frontend::SourceSpan name;
    if (!type || !nameSpanOf(checked, *type, name))
        return nullptr;
    const frontend::SourceFile *file = checked.sources().fileById(name.file);
    LineIndex lines(file->text());
    bool isStandard = checked.sources().modules[name.file].isStandard;
    return json::Object{{"uri", jsonText(context.publisher.uriOf(*file, isStandard))},
                        {"range", rangeJson(lines, name)}};
}

json::Value implementations(FeatureContext &context, const json::Object &params) {
    Cursor cursor = cursorOf(context, params);
    if (!cursor.found || !cursor.found->declaration)
        return nullptr;
    const compiler::CheckedProgram &checked = cursor.target.analysis->checked();
    const SyntaxNode *subject = cursor.found->declaration;
    std::string method;
    if (subject->kind == NodeKind::Method) {
        method = std::string(subject->text);
        const SyntaxNode *owner = nullptr;
        for (const auto &module : checked.program().modules)
            for (const auto &[name, structure] : module->structs)
                if (structure->classInfo)
                    for (const auto &own : structure->classInfo->methods)
                        if (own->node == subject)
                            owner = structure->node;
        subject = owner;
    }
    frontend::SourceSpan name;
    if (!subject || (subject->kind != NodeKind::Class && subject->kind != NodeKind::Interface) ||
        !nameSpanOf(checked, *subject, name))
        return nullptr;
    const frontend::SourceFile *file = checked.sources().fileById(name.file);
    return Implementations(context, std::move(method))
        .run(*cursor.target.analysis, {file->name(), name.begin});
}

} // namespace saqut::language
