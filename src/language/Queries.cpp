// The requests that read a checked program (the textDocument/* queries and the standard sources).
#include "language/LanguageServer.h"

#include "driver/StandardLibrary.h"
#include "language/ProtocolConversion.h"
#include "language/Uri.h"

namespace saqut::language {

namespace json = llvm::json;

namespace {

struct Target {
    const Analysis *analysis = nullptr;
    const frontend::SourceFile *file = nullptr;
};

// The program and file a URI names. A standard file is part of every program, so any open
// document's check serves it.
Target targetOf(DocumentStore &documents, const std::string &uri) {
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
    return {document->analysis.get(), document->analysis->file(document->path)};
}

std::optional<std::string> standardText(llvm::StringRef uri) {
    std::optional<std::string> file = standardFileFromUri(uri);
    if (!file)
        return std::nullopt;
    for (const driver::StandardSource &source : driver::standardSources())
        if (driver::standardFileName(source.name) == *file)
            return source.text;
    return std::nullopt;
}

// The character that opened the list; 0 when the user asked for it.
char triggerOf(const json::Object &params) {
    const json::Object *context = params.getObject("context");
    llvm::StringRef typed =
        context ? context->getString("triggerCharacter").value_or("") : llvm::StringRef();
    return typed.size() == 1 ? typed.front() : 0;
}

} // namespace

json::Value LanguageServer::query(llvm::StringRef method, const json::Object &params) {
    if (method == "saqut/standardSource") {
        std::optional<std::string> text = standardText(params.getString("uri").value_or(""));
        if (!text)
            return nullptr;
        return json::Object{{"text", jsonText(*text)}};
    }
    const json::Object *item = params.getObject("textDocument");
    std::string uri = item ? item->getString("uri").value_or("").str() : std::string();
    Target target = targetOf(documents_, uri);
    if (!target.file)
        return nullptr;
    LineIndex lines(target.file->text());
    if (method == "textDocument/documentSymbol")
        return symbolsJson(lines, target.analysis->symbols(*target.file));
    const json::Object *position = params.getObject("position");
    if (!position)
        return nullptr;
    int64_t line = position->getInteger("line").value_or(-1);
    int64_t character = position->getInteger("character").value_or(-1);
    if (line < 0 || character < 0 || line > UINT32_MAX || character > UINT32_MAX)
        return nullptr;
    size_t offset = lines.offsetAt({static_cast<uint32_t>(line), static_cast<uint32_t>(character)});
    UriOf uriOf = [this](const frontend::SourceFile &file, bool isStandard) {
        return publisher_.uriOf(file, isStandard);
    };
    if (method == "textDocument/definition") {
        auto definition = target.analysis->definitionAt(*target.file, offset);
        return definition ? definitionJson(*definition, uriOf, linkSupport_) : json::Value(nullptr);
    }
    if (method == "textDocument/hover") {
        auto hover = target.analysis->hoverAt(*target.file, offset);
        return hover ? hoverJson(lines, *hover) : json::Value(nullptr);
    }
    if (method == "textDocument/completion")
        return completionsJson(
            lines, target.analysis->completionsAt(*target.file, offset, triggerOf(params)));
    std::vector<Location> uses = target.analysis->referencesAt(*target.file, offset);
    const json::Object *context = params.getObject("context");
    if (context && !context->getBoolean("includeDeclaration").value_or(true) && !uses.empty())
        uses.erase(uses.begin()); // the declaration comes first
    return locationsJson(uses, uriOf);
}

} // namespace saqut::language
