// See AutoImport.h.
#include "language/AutoImport.h"

#include "frontend/Parser.h"
#include "language/Completion.h"
#include "language/CursorContext.h"
#include "language/Uri.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>
#include <unordered_set>

namespace saqut::language {

using driver::NameKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// More than this in one list only buries the names in scope.
constexpr size_t kMaxImported = 100;

bool isWordByte(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

// The editor filters too (fuzzily); this only drops what can never match what is typed.
bool matches(std::string_view word, std::string_view name) {
    size_t at = 0;
    for (char c : name)
        if (at < word.size() && lower(c) == lower(word[at]))
            ++at;
    return at == word.size();
}

bool startsWith(std::string_view name, std::string_view word) {
    return name.size() >= word.size() &&
           std::equal(word.begin(), word.end(), name.begin(),
                      [](char a, char b) { return lower(a) == lower(b); });
}

bool fits(CompletionSlot slot, NameKind kind) {
    if (slot == CompletionSlot::NewType)
        return kind == NameKind::Class;
    if (slot == CompletionSlot::Type && compilerMutation() != 542) // mutation 542: values as types
        return driver::accepts(driver::Wanted::Type, kind);
    return true;
}

SymbolKind symbolKind(NameKind kind) {
    switch (kind) {
    case NameKind::Function:
        return SymbolKind::Function;
    case NameKind::Struct:
        return SymbolKind::Struct;
    case NameKind::Class:
        return SymbolKind::Class;
    case NameKind::Interface:
        return SymbolKind::Interface;
    case NameKind::Enum:
        return SymbolKind::Enum;
    case NameKind::Constant:
        return SymbolKind::Constant;
    case NameKind::Variable:
        return SymbolKind::Variable;
    }
    return SymbolKind::Function;
}

// The names this file must not import: in scope at the cursor, declared or imported by the file.
std::unordered_set<std::string> takenNames(const std::vector<Completion> &list,
                                           const SyntaxNode &unit,
                                           const frontend::SourceFile &file) {
    std::unordered_set<std::string> taken = {"print", "Error", "weak"};
    for (const Completion &item : list)
        if (compilerMutation() != 543) // mutation 543: a name in scope is offered again
            taken.insert(item.name);
    for (const SyntaxNode *node : frontend::collectNodes(unit))
        if (node->kind == NodeKind::TypeParameter)
            taken.insert(std::string(node->text));
    for (const driver::ModuleName &own : driver::moduleNames(file, unit))
        taken.insert(own.name);
    for (const SyntaxNode *item : unit.children)
        if (item->kind == NodeKind::Import)
            for (const SyntaxNode *specifier : item->children)
                if (specifier->kind == NodeKind::ImportSpecifier)
                    taken.insert(std::string(specifier->children.empty()
                                                 ? specifier->text
                                                 : specifier->children[0]->text));
    return taken;
}

// False for an unsaved buffer: no path leads from it to a file.
bool hasDirectory(const std::string &path) {
    std::error_code ignored;
    return std::filesystem::is_directory(std::filesystem::path(canonicalPath(path)).parent_path(),
                                         ignored);
}

} // namespace

std::vector<ImportCandidate> importCandidates(ProjectIndex &index, DocumentStore &documents,
                                              const std::string &path) {
    std::vector<ImportCandidate> result;
    auto add = [&](const std::vector<driver::ModuleName> &names, const std::string &written,
                   const std::string &key) {
        for (const driver::ModuleName &declared : names)
            result.push_back({{declared.name, written, key}, &declared});
    };
    for (const driver::StandardModule &module : driver::standardModules())
        add(module.names, module.name, {});
    if (!hasDirectory(path))
        return result;
    for (const ProjectFile *file : index.files(path, documents))
        if (std::optional<std::string> written =
                driver::importPathFrom(canonicalPath(path), file->path))
            add(file->names, *written, file->path);
    return result;
}

bool addAutoImports(std::vector<Completion> &list, const frontend::SourceFile &file, size_t offset,
                    CompletionSlot slot, const std::vector<ImportCandidate> &candidates) {
    if (slot == CompletionSlot::None || namesSomethingNew(file, offset))
        return false;
    size_t begin = std::min(offset, file.size());
    while (begin > 0 && isWordByte(file.text()[begin - 1]))
        --begin;
    std::string_view word = file.text().substr(begin, std::min(offset, file.size()) - begin);

    frontend::DiagnosticSink sink;
    frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
    std::unordered_set<std::string> taken = takenNames(list, *tree.root, file);
    std::vector<const ImportCandidate *> chosen;
    for (const ImportCandidate &candidate : candidates)
        if (candidate.declared->exported && fits(slot, candidate.declared->kind) &&
            taken.count(candidate.target.name) == 0 && matches(word, candidate.target.name))
            chosen.push_back(&candidate);
    auto order = [&](const ImportCandidate *a, const ImportCandidate *b) {
        bool first = startsWith(a->target.name, word), second = startsWith(b->target.name, word);
        if (first != second)
            return first;
        if (a->target.name != b->target.name)
            return a->target.name < b->target.name;
        return a->target.path < b->target.path;
    };
    std::sort(chosen.begin(), chosen.end(), order);
    bool cut = chosen.size() > kMaxImported;
    if (cut)
        chosen.resize(kMaxImported);
    for (const ImportCandidate *candidate : chosen) {
        Completion item;
        item.name = candidate->target.name;
        item.detail = candidate->declared->signature;
        item.documentation = candidate->declared->documentation;
        item.kind = symbolKind(candidate->declared->kind);
        item.origin = candidate->target.path;
        // `~` sorts behind every name, so names in scope stay on top
        item.sortText = compilerMutation() == 545 // mutation 545: imports sort among the rest
                            ? item.name
                            : "~" + item.name + " " + item.origin;
        item.additionalEdits = importChanges(file, candidate->target);
        list.push_back(std::move(item));
    }
    return cut;
}

std::string ImportHints::hint(const frontend::Diagnostic &diagnostic,
                              const frontend::SourceFile &file) {
    std::optional<driver::MissingName> missing = driver::missingName(diagnostic);
    if (!missing)
        return {};
    if (file_ != &file) {
        file_ = &file;
        frontend::DiagnosticSink sink;
        tree_ = frontend::parseSourceUnit(file, sink);
        files_.clear();
        if (hasDirectory(file.name()))
            for (const ProjectFile *other : index_.files(file.name(), documents_))
                files_.push_back({other->path, &other->names});
    }
    if (driver::declaresOrImports(*tree_->root, missing->name))
        return {};
    return driver::importHint(missing->name,
                              driver::importSources(*missing, canonicalPath(file.name()), files_));
}

} // namespace saqut::language
