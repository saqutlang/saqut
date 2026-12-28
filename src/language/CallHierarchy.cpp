// `textDocument/prepareCallHierarchy` and `callHierarchy/incomingCalls`, `outgoingCalls`. An item
// carries the file and byte offset of the function's name, from which the next step starts.
#include "driver/StandardLibrary.h"
#include "frontend/DeclarationText.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"
#include "language/Index.h"
#include "language/ProjectReferences.h"
#include "language/Uri.h"

#include <filesystem>
#include <map>

namespace saqut::language {

namespace json = llvm::json;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr size_t kMaxCallers = 500;

bool isCallable(const SyntaxNode &node) {
    return node.kind == NodeKind::Function || node.kind == NodeKind::Method;
}

std::optional<json::Object> itemOf(FeatureContext &context, const frontend::SourceFile &file,
                                   const SyntaxNode &node) {
    frontend::SourceSpan name;
    if (!isCallable(node) || !writtenName(file, node, name))
        return std::nullopt;
    LineIndex lines(file.text());
    std::string stem = std::filesystem::path(file.name()).stem().string();
    bool embedded =
        driver::findStandardSource(stem) && file.name() == driver::standardFileName(stem);
    frontend::SourceSpan whole = node.span;
    whole.begin = std::min(whole.begin, name.begin);
    whole.end = std::max(whole.end, name.end);
    return json::Object{
        {"name", jsonText(node.text)},
        {"kind", node.kind == NodeKind::Method ? 6 : 12},
        {"detail", jsonText(frontend::declarationHeader(file, node))},
        {"uri", jsonText(context.publisher.uriOf(file, embedded))},
        {"range", rangeJson(lines, whole)},
        {"selectionRange", rangeJson(lines, name)},
        {"data", json::Object{{"file", jsonText(file.name())}, {"offset", int64_t(name.begin)}}}};
}

// The program that holds an item's file: the open document's, else a check of its own.
struct Opened {
    std::unique_ptr<Analysis> own;
    const Analysis *analysis = nullptr;
    const frontend::SourceFile *file = nullptr;
    size_t offset = 0;
};

Opened openItem(FeatureContext &context, const json::Object &params) {
    Opened opened;
    const json::Object *item = params.getObject("item");
    const json::Object *data = item ? item->getObject("data") : nullptr;
    if (!data)
        return opened;
    std::string name = data->getString("file").value_or("").str();
    opened.offset = static_cast<size_t>(data->getInteger("offset").value_or(0));
    FeatureTarget target =
        featureTarget(context.documents, item->getString("uri").value_or("").str());
    opened.analysis = target.analysis;
    opened.file = target.file;
    if (!opened.file && !name.empty()) {
        opened.own = Analysis::analyze(name, [&](const std::string &path, std::string &why) {
            std::optional<std::string> text = textOfFile(context.documents, path);
            if (!text)
                why = "cannot read";
            return text;
        });
        opened.analysis = opened.own.get();
        opened.file = opened.analysis->file(name);
    }
    return opened;
}

// The calls collected per function, in the order they were found.
class Calls {
  public:
    explicit Calls(const char *side) : side_(side) {}

    void add(const std::string &key, json::Object item, json::Value range) {
        auto [found, fresh] = places_.try_emplace(key, list_.size());
        if (fresh && list_.size() < kMaxCallers)
            list_.push_back({std::move(item), {}});
        if (found->second < list_.size())
            list_[found->second].second.push_back(std::move(range));
    }

    json::Array take() {
        json::Array result;
        for (auto &[item, ranges] : list_)
            result.push_back(
                json::Object{{side_, std::move(item)}, {"fromRanges", std::move(ranges)}});
        return result;
    }

  private:
    const char *side_;
    std::map<std::string, size_t> places_;
    std::vector<std::pair<json::Object, json::Array>> list_;
};

// The name a call or `new` calls by.
const SyntaxNode *calleeOf(const SyntaxNode &node) {
    if ((node.kind != NodeKind::Call && node.kind != NodeKind::New) || node.children.empty())
        return nullptr;
    const SyntaxNode *callee = node.children[0];
    bool named = callee->kind == NodeKind::Name || callee->kind == NodeKind::Member ||
                 callee->kind == NodeKind::NamedType;
    return named ? callee : nullptr;
}

} // namespace

json::Value prepareCallHierarchy(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    if (!target.file)
        return nullptr;
    LineIndex lines(target.file->text());
    std::optional<size_t> offset = offsetOfPosition(lines, params.getObject("position"));
    if (!offset)
        return nullptr;
    const compiler::CheckedProgram &checked = target.analysis->checked();
    QueryTypes types(checked);
    std::vector<Occurrence> index = buildIndex(checked);
    const Occurrence *found = occurrenceAt(index, target.file->id(), *offset);
    if (!found)
        return nullptr;
    const SyntaxNode *node = found->definition ? found->definition : found->declaration;
    if (!node)
        return nullptr;
    auto item = itemOf(context, *checked.sources().fileById(node->span.file), *node);
    if (!item)
        return nullptr;
    return json::Array{std::move(*item)};
}

json::Value incomingCalls(FeatureContext &context, const json::Object &params) {
    Opened opened = openItem(context, params);
    if (!opened.file)
        return nullptr;
    References references = projectReferences(*opened.analysis, *opened.file, opened.offset,
                                              context.project, context.documents);
    std::map<std::string, ParsedText> files;
    Calls calls("from");
    for (const Location &use : references.uses) {
        const std::string &path = use.file->name();
        auto found = files.find(path);
        if (found == files.end())
            found = files.emplace(path, parseText(path, use.file->text())).first;
        const ParsedText &parsed = found->second;
        const SyntaxNode *caller = nullptr;
        bool called = false;
        for (const SyntaxNode *node : nodesAt(*parsed.tree.root, use.span.begin)) {
            if (isCallable(*node))
                caller = node;
            frontend::SourceSpan name;
            if (const SyntaxNode *callee = calleeOf(*node))
                called = called ||
                         (writtenName(*parsed.file, *callee, name) && name.begin == use.span.begin);
        }
        if (!caller || !called)
            continue;
        if (auto item = itemOf(context, *parsed.file, *caller)) {
            LineIndex lines(parsed.file->text());
            std::string key = path + ":" + std::to_string(caller->span.begin);
            calls.add(key, std::move(*item), rangeJson(lines, use.span));
        }
    }
    return calls.take();
}

json::Value outgoingCalls(FeatureContext &context, const json::Object &params) {
    Opened opened = openItem(context, params);
    if (!opened.file)
        return nullptr;
    const compiler::CheckedProgram &checked = opened.analysis->checked();
    QueryTypes types(checked);
    const SyntaxNode *function = nullptr;
    for (const SyntaxNode *node :
         nodesAt(*checked.sources().modules[opened.file->id()].unit, opened.offset))
        if (isCallable(*node))
            function = node;
    if (!function)
        return json::Array();
    std::vector<Occurrence> index = buildIndex(checked);
    LineIndex lines(opened.file->text());
    Calls calls("to");
    for (const SyntaxNode *node : frontend::collectNodes(*function)) {
        const SyntaxNode *callee = calleeOf(*node);
        frontend::SourceSpan name;
        if (!callee || !writtenName(*opened.file, *callee, name))
            continue;
        const Occurrence *found = occurrenceAt(index, opened.file->id(), name.begin);
        if (!found)
            continue;
        const SyntaxNode *target = found->definition ? found->definition : found->declaration;
        if (!target)
            continue;
        const frontend::SourceFile &file = *checked.sources().fileById(target->span.file);
        if (auto item = itemOf(context, file, *target)) {
            std::string key = file.name() + ":" + std::to_string(target->span.begin);
            calls.add(key, std::move(*item), rangeJson(lines, name));
        }
    }
    return calls.take();
}

} // namespace saqut::language
