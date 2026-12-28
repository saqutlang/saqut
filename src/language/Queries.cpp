// The requests that read a checked program (the textDocument/* queries and the standard sources).
#include "language/LanguageServer.h"

#include "driver/StandardLibrary.h"
#include "language/AutoImport.h"
#include "language/HintActions.h"
#include "language/ImportActions.h"
#include "language/ProjectReferences.h"
#include "language/ProtocolConversion.h"
#include "language/Rename.h"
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
    if (method == "textDocument/codeAction")
        return codeActions(params, *target.analysis, *target.file, uri);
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
    if (method == "textDocument/signatureHelp") {
        auto help = target.analysis->signaturesAt(*target.file, offset);
        return help ? signatureHelpJson(*help) : json::Value(nullptr);
    }
    if (method == "textDocument/completion")
        return completion(*target.analysis, *target.file, uri, offset, triggerOf(params));
    References references =
        projectReferences(*target.analysis, *target.file, offset, project_, documents_);
    std::vector<Location> &uses = references.uses;
    const json::Object *context = params.getObject("context");
    if (context && !context->getBoolean("includeDeclaration").value_or(true) && !uses.empty())
        uses.erase(uses.begin()); // the declaration comes first
    return locationsJson(uses, uriOf);
}

} // namespace saqut::language

namespace saqut::language {

// One edit over the whole document: the editor keeps the cursor where the text did not change.
llvm::json::Value LanguageServer::formatting(const llvm::json::Object &params) {
    const llvm::json::Object *item = params.getObject("textDocument");
    Document *document =
        item ? documents_.find(item->getString("uri").value_or("").str()) : nullptr;
    if (!document)
        return nullptr;
    std::optional<std::string> text = formattedText(document->text, document->path);
    if (!text)
        return nullptr;
    llvm::json::Array edits;
    if (*text != document->text) {
        LineIndex lines(document->text);
        frontend::SourceSpan whole{0, 0, document->text.size()};
        edits.push_back(
            llvm::json::Object{{"range", rangeJson(lines, whole)}, {"newText", jsonText(*text)}});
    }
    return edits;
}

// The names in scope, then the ones an import would bring (only into a document of the editor's
// own: the standard library is read only).
llvm::json::Value LanguageServer::completion(const Analysis &analysis,
                                             const frontend::SourceFile &file,
                                             const std::string &uri, size_t offset, char typed) {
    CompletionSlot slot = CompletionSlot::None;
    std::vector<Completion> list = analysis.completionsAt(file, offset, typed, &slot);
    bool incomplete = false;
    Document *document = documents_.find(uri);
    if (document != nullptr && slot != CompletionSlot::None)
        incomplete = addAutoImports(list, file, offset, slot,
                                    importCandidates(project_, documents_, document->path));
    return completionsJson(LineIndex(file.text()), list, incomplete);
}

llvm::json::Value LanguageServer::codeActions(const llvm::json::Object &params,
                                              const Analysis &analysis,
                                              const frontend::SourceFile &file,
                                              const std::string &uri) {
    const llvm::json::Object *range = params.getObject("range");
    if (range == nullptr || documents_.find(uri) == nullptr)
        return llvm::json::Array();
    LineIndex lines(file.text());
    auto offsetOf = [&](llvm::StringRef name) -> std::optional<size_t> {
        const llvm::json::Object *position = range->getObject(name);
        if (position == nullptr)
            return std::nullopt;
        int64_t line = position->getInteger("line").value_or(-1);
        int64_t character = position->getInteger("character").value_or(-1);
        if (line < 0 || character < 0 || line > UINT32_MAX || character > UINT32_MAX)
            return std::nullopt;
        return lines.offsetAt({static_cast<uint32_t>(line), static_cast<uint32_t>(character)});
    };
    std::optional<size_t> begin = offsetOf("start"), end = offsetOf("end");
    if (!begin || !end)
        return llvm::json::Array();
    llvm::json::Value actions =
        importActionsJson(analysis, file, *begin, *end, uri, project_, documents_);
    return withHintActions(std::move(actions), analysis, file, *begin, *end, uri);
}

// A workspace edit: every range of every file becomes the new name.
llvm::json::Value LanguageServer::rename(llvm::StringRef method, const llvm::json::Object &params,
                                         std::string &refusal) {
    const llvm::json::Object *item = params.getObject("textDocument");
    const llvm::json::Object *position = params.getObject("position");
    std::string uri = item ? item->getString("uri").value_or("").str() : std::string();
    if (standardFileFromUri(uri)) {
        refusal = "the standard library is read only";
        return nullptr;
    }
    Target target = targetOf(documents_, uri);
    int64_t line = position ? position->getInteger("line").value_or(-1) : -1;
    int64_t character = position ? position->getInteger("character").value_or(-1) : -1;
    if (!target.file || line < 0 || character < 0 || line > UINT32_MAX || character > UINT32_MAX) {
        refusal = "there is no name here that can be renamed";
        return nullptr;
    }
    LineIndex lines(target.file->text());
    size_t offset = lines.offsetAt({static_cast<uint32_t>(line), static_cast<uint32_t>(character)});
    if (method == "textDocument/prepareRename") {
        RenameTarget found = renameTargetAt(*target.analysis, *target.file, offset);
        refusal = found.refusal;
        if (!refusal.empty())
            return nullptr;
        return llvm::json::Object{{"range", rangeJson(lines, found.span)},
                                  {"placeholder", jsonText(found.name)}};
    }
    std::string newName = params.getString("newName").value_or("").str();
    RenameAnswer answer =
        renameAt(*target.analysis, *target.file, offset, newName, project_, documents_);
    refusal = answer.refusal;
    if (!refusal.empty())
        return nullptr;
    llvm::json::Object changes;
    for (const auto &[path, renamed] : answer.files) {
        Document *open = documents_.findByKey(path);
        LineIndex places(renamed.text);
        llvm::json::Array edits;
        for (const RenameRange &range : renamed.ranges)
            edits.push_back(
                llvm::json::Object{{"range", rangeJson(places, {0, range.begin, range.end})},
                                   {"newText", jsonText(newName)}});
        changes[open ? open->uri : uriFromPath(path)] = std::move(edits);
    }
    return llvm::json::Object{{"changes", std::move(changes)}};
}

} // namespace saqut::language
