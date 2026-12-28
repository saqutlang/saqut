// `workspace/symbol`: the declarations of every .sqt file of the project whose name holds the
// letters of the query in order. Outlines are read from the syntax trees and kept until the file
// changes.
#include "language/FeatureSupport.h"
#include "language/Features.h"
#include "language/Uri.h"

#include <filesystem>
#include <map>
#include <set>

namespace saqut::language {

namespace json = llvm::json;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr size_t kMaxResults = 500;

struct Entry {
    std::string name;
    std::string container;
    int kind = 0; // the protocol's SymbolKind
    Position begin, end;
};

struct Outline {
    size_t stamp = 0;
    std::vector<Entry> entries;
};

class Collector {
  public:
    explicit Collector(const ParsedText &text) : file_(*text.file), lines_(text.file->text()) {}

    void item(const SyntaxNode &node, const std::string &container) {
        switch (node.kind) {
        case NodeKind::Function:
            add(node, container, 12);
            break;
        case NodeKind::Method:
            add(node, container, 6);
            break;
        case NodeKind::Field:
            add(node, container, 8);
            break;
        case NodeKind::EnumMember:
            add(node, container, 22);
            break;
        case NodeKind::Class:
            type(node, container, 5);
            break;
        case NodeKind::Struct:
        case NodeKind::ExternHandle:
            type(node, container, 23);
            break;
        case NodeKind::Interface:
            type(node, container, 11);
            break;
        case NodeKind::Enum:
            type(node, container, 10);
            break;
        case NodeKind::Let:
        case NodeKind::Const:
            for (const SyntaxNode *declarator : node.children)
                add(*declarator, container, node.kind == NodeKind::Const ? 14 : 13);
            break;
        case NodeKind::MemberGroup:
        case NodeKind::ExternBlock:
            for (const SyntaxNode *child : node.children)
                item(*child, container);
            break;
        default:
            break;
        }
    }

    std::vector<Entry> entries;

  private:
    void type(const SyntaxNode &node, const std::string &container, int kind) {
        add(node, container, kind);
        for (const SyntaxNode *child : node.children)
            item(*child, std::string(node.text));
    }

    void add(const SyntaxNode &node, const std::string &container, int kind) {
        frontend::SourceSpan span;
        if (node.text.starts_with("__") || !writtenName(file_, node, span))
            return;
        entries.push_back({std::string(node.text), container, kind, lines_.positionAt(span.begin),
                           lines_.positionAt(span.end)});
    }

    const frontend::SourceFile &file_;
    LineIndex lines_;
};

// ASCII letters compare without case; other bytes must be equal.
bool matches(std::string_view name, std::string_view query) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    size_t at = 0;
    for (char c : name)
        if (at < query.size() && lower(c) == lower(query[at]))
            ++at;
    return at == query.size();
}

std::set<std::string> projectPaths(FeatureContext &context) {
    std::set<std::string> paths;
    std::string first;
    for (const auto &[uri, document] : context.documents.all())
        if (std::filesystem::path(document.key).extension() == ".sqt") {
            paths.insert(document.key);
            if (first.empty())
                first = document.key;
        }
    for (const ProjectFile *file : context.project.files(first, context.documents))
        paths.insert(file->path);
    return paths;
}

const std::vector<Entry> &outlineOf(const std::string &path, const std::string &text) {
    static std::map<std::string, Outline> cache;
    if (cache.size() > 2 * ProjectIndex::kMaxFiles)
        cache.clear();
    size_t stamp = std::hash<std::string>()(text);
    Outline &outline = cache[path];
    if (outline.stamp != stamp) {
        ParsedText parsed = parseText(path, text);
        Collector collector(parsed);
        for (const SyntaxNode *item : parsed.tree.root->children)
            collector.item(*item, {});
        outline = {stamp, std::move(collector.entries)};
    }
    return outline.entries;
}

} // namespace

json::Value workspaceSymbols(FeatureContext &context, const json::Object &params) {
    std::string query = params.getString("query").value_or("").str();
    json::Array result;
    for (const std::string &path : projectPaths(context)) {
        std::optional<std::string> text = textOfFile(context.documents, path);
        if (!text || text->size() > ProjectIndex::kMaxFileBytes)
            continue;
        Document *open = context.documents.findByKey(path);
        std::string uri = open ? open->uri : uriFromPath(path);
        for (const Entry &entry : outlineOf(path, *text)) {
            if (!matches(entry.name, query))
                continue;
            json::Object range{{"start", positionJson(entry.begin)},
                               {"end", positionJson(entry.end)}};
            json::Object symbol{
                {"name", jsonText(entry.name)},
                {"kind", entry.kind},
                {"location", json::Object{{"uri", jsonText(uri)}, {"range", std::move(range)}}}};
            if (!entry.container.empty())
                symbol["containerName"] = jsonText(entry.container);
            result.push_back(std::move(symbol));
            if (result.size() >= kMaxResults)
                return result;
        }
    }
    return result;
}

} // namespace saqut::language
