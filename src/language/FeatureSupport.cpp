// See FeatureSupport.h.
#include "language/FeatureSupport.h"

#include "driver/ModuleLoader.h"
#include "frontend/Parser.h"
#include "language/Uri.h"

namespace saqut::language {

namespace json = llvm::json;
using frontend::SyntaxNode;

std::string uriOfRequest(const json::Object &params) {
    const json::Object *item = params.getObject("textDocument");
    return item ? item->getString("uri").value_or("").str() : std::string();
}

FeatureTarget featureTarget(DocumentStore &documents, const std::string &uri) {
    if (std::optional<std::string> standard = standardFileFromUri(uri)) {
        for (auto &[other, document] : documents.all())
            if (document.analysis)
                if (const frontend::SourceFile *file = document.analysis->file(*standard))
                    return {document.analysis.get(), file};
        return {};
    }
    Document *document = documents.find(uri);
    if (!document || !document->analysis)
        return {};
    const frontend::SourceFile *file = document->analysis->file(document->path);
    return file ? FeatureTarget{document->analysis.get(), file} : FeatureTarget{};
}

std::optional<size_t> offsetOfPosition(const LineIndex &lines, const json::Object *position) {
    if (!position)
        return std::nullopt;
    int64_t line = position->getInteger("line").value_or(-1);
    int64_t character = position->getInteger("character").value_or(-1);
    if (line < 0 || character < 0 || line > UINT32_MAX || character > UINT32_MAX)
        return std::nullopt;
    return lines.offsetAt({static_cast<uint32_t>(line), static_cast<uint32_t>(character)});
}

UriOf uriFunction(const FeatureContext &context) {
    const DiagnosticPublisher &publisher = context.publisher;
    return [&publisher](const frontend::SourceFile &file, bool isStandard) {
        return publisher.uriOf(file, isStandard);
    };
}

ParsedText parseText(const std::string &name, std::string_view text) {
    frontend::DiagnosticSink sink;
    ParsedText parsed;
    parsed.file =
        std::make_unique<frontend::SourceFile>(frontend::SourceFile::load(name, text, sink));
    parsed.tree = frontend::parseSourceUnit(*parsed.file, sink);
    return parsed;
}

std::optional<std::string> textOfFile(DocumentStore &documents, const std::string &path) {
    if (Document *open = documents.findByKey(canonicalPath(path)))
        return open->text;
    std::string reason;
    return driver::readSourceFromDisk(path, reason);
}

std::vector<const SyntaxNode *> nodesAt(const SyntaxNode &root, size_t offset) {
    std::vector<const SyntaxNode *> chain{&root};
    for (;;) {
        const SyntaxNode *next = nullptr;
        // the later child wins where two touch
        for (const SyntaxNode *child : chain.back()->children)
            if (child->span.begin <= offset && offset <= child->span.end &&
                child->span.begin < child->span.end)
                if (!next || offset < child->span.end)
                    next = child;
        if (!next)
            return chain;
        chain.push_back(next);
    }
}

bool writtenName(const frontend::SourceFile &file, const SyntaxNode &node,
                 frontend::SourceSpan &span) {
    const char *begin = file.text().data();
    if (node.text.empty() || node.text.data() < begin ||
        node.text.data() + node.text.size() > begin + file.size())
        return false;
    size_t offset = static_cast<size_t>(node.text.data() - begin);
    span = {file.id(), offset, offset + node.text.size()};
    return true;
}

} // namespace saqut::language
