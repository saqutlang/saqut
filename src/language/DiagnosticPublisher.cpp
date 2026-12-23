#include "language/DiagnosticPublisher.h"

#include "driver/StandardLibrary.h"
#include "language/AutoImport.h"
#include "language/Positions.h"
#include "language/ProtocolConversion.h"
#include "language/Uri.h"

#include <llvm/Support/raw_ostream.h>

#include <cstdio>
#include <exception>

namespace saqut::language {

namespace json = llvm::json;

namespace {

std::string serialize(const json::Value &value) {
    std::string out;
    llvm::raw_string_ostream(out) << value;
    return out;
}

bool isStandardName(const std::string &name) { return name.starts_with("std/"); }

} // namespace

namespace {

frontend::Diagnostic hinted(frontend::Diagnostic problem, const frontend::SourceFile &file,
                            ImportHints &hints) {
    if (problem.suggestion.empty() && !isStandardName(file.name()))
        problem.suggestion = hints.hint(problem, file);
    return problem;
}

} // namespace

std::string DiagnosticPublisher::uriOf(const frontend::SourceFile &file, bool isStandard) const {
    if (isStandard)
        return standardUri(file.name());
    std::string key = canonicalPath(file.name());
    if (Document *open = documents_.findByKey(key))
        return open->uri;
    return uriFromPath(key);
}

void DiagnosticPublisher::check(Document &document) {
    document.analysis.reset();
    document.reported.clear();
    document.dependencies.clear();
    document.importFailed = false;
    auto reader = [this, &document](const std::string &path,
                                    std::string &error) -> std::optional<std::string> {
        std::string key = canonicalPath(path);
        if (key == document.key)
            return document.text;
        if (Document *open = documents_.findByKey(key))
            return open->text;
        // an import that failed to load is still a dependency: opening it must check us again
        document.dependencies.insert(key);
        return driver::readSourceFromDisk(path, error);
    };
    try {
        document.analysis = Analysis::analyze(document.path, reader);
    } catch (const std::exception &failure) {
        std::fprintf(stderr, "saqut lsp: check of %s failed: %s\n", document.path.c_str(),
                     failure.what());
        return;
    }
    const compiler::SourceSet &sources = document.analysis->checked().sources();
    for (const auto &file : sources.files)
        if (!isStandardName(file->name()))
            document.dependencies.insert(canonicalPath(file->name()));
    std::map<uint32_t, LineIndex> indexes;
    ImportHints hints(project_, documents_);
    for (const frontend::Diagnostic &problem : document.analysis->problems()) {
        const frontend::SourceFile *file = sources.fileById(problem.span.file);
        if (!file)
            continue;
        if (problem.code == frontend::DiagnosticCode::InvalidImport)
            document.importFailed = true;
        const LineIndex &lines = indexes.try_emplace(file->id(), file->text()).first->second;
        document.reported[uriOf(*file, isStandardName(file->name()))].push_back(
            diagnosticJson(lines, hinted(problem, *file, hints)));
    }
}

bool DiagnosticPublisher::pending() const {
    for (const auto &[uri, document] : documents_.all())
        if (document.dirty)
            return true;
    return !checked_.empty();
}

void DiagnosticPublisher::flush(const Outdated &outdated) {
    for (auto &[uri, document] : documents_.all()) {
        if (!document.dirty)
            continue;
        check(document);
        document.dirty = false;
        checked_.insert(uri);
    }
    if (!checked_.empty() && !outdated())
        publish();
}

void DiagnosticPublisher::publish() {
    std::map<std::string, json::Array> merged;
    std::map<std::string, std::set<std::string>> seen;
    for (const auto &[uri, document] : documents_.all())
        for (const auto &[target, list] : document.reported)
            for (const json::Value &diagnostic : list)
                if (seen[target].insert(serialize(diagnostic)).second)
                    merged[target].push_back(diagnostic);
    // every checked document gets a list (possibly empty), and so does every file that had one
    for (const std::string &uri : checked_)
        if (documents_.find(uri))
            merged.try_emplace(uri);
    for (const auto &[uri, text] : published_)
        merged.try_emplace(uri);
    for (auto &[uri, list] : merged) {
        Document *document = documents_.find(uri);
        bool empty = list.empty();
        std::string text = serialize(json::Value(json::Array(list)));
        auto last = published_.find(uri);
        bool same = last != published_.end() && last->second == text;
        if (same && !checked_.count(uri))
            continue;
        json::Object params{{"uri", jsonText(uri)}, {"diagnostics", std::move(list)}};
        if (document)
            params["version"] = document->version;
        send_(json::Object{{"jsonrpc", "2.0"},
                           {"method", "textDocument/publishDiagnostics"},
                           {"params", std::move(params)}});
        if (empty)
            published_.erase(uri);
        else
            published_[uri] = std::move(text);
    }
    checked_.clear();
}

} // namespace saqut::language
