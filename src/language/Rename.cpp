// See Rename.h.
#include "language/Rename.h"

#include "driver/ModuleLoader.h"
#include "frontend/Lexer.h"
#include "frontend/ReservedNames.h"
#include "language/RenameProgram.h"
#include "language/Uri.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <tuple>

namespace saqut::language {

using frontend::SyntaxNode;

namespace {

// One check of the workspace with what the rename reads from it.
struct Check {
    std::string entry;
    const Analysis *analysis = nullptr;
    std::unique_ptr<Analysis> owned;
    std::unique_ptr<RenameProgram> program;
};

// The occurrence under the cursor and what it names.
struct Cursor {
    const Occurrence *found = nullptr;
    const SyntaxNode *entity = nullptr;
    std::string written;
    bool alias = false; // the file's own name for an import (`as`)
};

std::string writtenAt(const Analysis &analysis, const frontend::SourceSpan &span) {
    const frontend::SourceFile *file = analysis.checked().sources().fileById(span.file);
    return std::string(file->text().substr(span.begin, span.length()));
}

// The first error of a check, as `file:line: message`; empty without one.
std::string firstError(const Analysis &analysis) {
    for (const frontend::Diagnostic &problem : analysis.problems()) {
        if (problem.severity != frontend::Severity::Error)
            continue;
        const frontend::SourceFile *file = analysis.checked().sources().fileById(problem.span.file);
        std::string place;
        if (file != nullptr)
            place = std::filesystem::path(file->name()).filename().string() + ":" +
                    std::to_string(file->lineColumn(problem.span.begin).line) + ": ";
        return place + problem.message;
    }
    return {};
}

std::string refusalFor(const RenameProgram &program, const Cursor &cursor,
                       const Analysis &analysis) {
    if (cursor.found == nullptr)
        return "there is no name here that can be renamed";
    if (cursor.entity == nullptr)
        return "`" + cursor.written + "` is built in and cannot be renamed";
    if (cursor.written == "this" || cursor.written == "super")
        return "`" + cursor.written + "` is a keyword and cannot be renamed";
    frontend::SourceSpan declared;
    if (!nameSpanOf(analysis.checked(), *cursor.entity, declared) ||
        program.isStandard(declared.file))
        return "`" + cursor.written + "` belongs to the standard library and cannot be renamed";
    if (program.isExtern(*cursor.entity))
        return "`" + cursor.written + "` is the name of a C function: the library decides it";
    if (cursor.written == "main" && program.kindOf(*cursor.entity) == RenameKind::Top)
        return "`main` is where the program starts and cannot be renamed";
    if (std::string error = firstError(analysis); !error.empty())
        return "fix the errors first, the names are not reliable until then (" + error + ")";
    return {};
}

Cursor cursorAt(const RenameProgram &program, const Analysis &analysis,
                const frontend::SourceFile &file, size_t offset) {
    Cursor cursor;
    cursor.found = occurrenceAt(program.occurrences(), file.id(), offset);
    if (cursor.found == nullptr)
        return cursor;
    cursor.written = writtenAt(analysis, cursor.found->name);
    cursor.entity = program.entity(cursor.found->declaration);
    if (cursor.entity != nullptr)
        cursor.alias = cursor.written != cursor.entity->text && cursor.written != "this" &&
                       cursor.written != "super";
    return cursor;
}

// Why `name` cannot be written; empty when it can.
std::string invalidName(const std::string &name, RenameKind kind) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file = frontend::SourceFile::load("name", name, sink, 0);
    std::vector<frontend::Token> tokens = frontend::lexSignificant(file, sink);
    bool oneWord = sink.errorCount() == 0 && tokens.size() == 2 && tokens[0].text == name;
    if (oneWord && tokens[0].kind != frontend::TokenKind::Identifier) {
        if (!(kind == RenameKind::Member && frontend::isLaterWord(tokens[0].kind)))
            return "`" + name + "` is a reserved word";
    } else if (!oneWord) {
        return "`" + name + "` is not a name";
    }
    if (name.starts_with("__"))
        return "names starting with `__` are reserved";
    static const std::set<std::string> builtIn{"print",  "Error",  "ErrorType", "opt",
                                               "Result", "weak",   "channel",   "mutex",
                                               "atomic", "shared", "self",      "main"};
    if (kind != RenameKind::Member && builtIn.count(name) != 0)
        return "`" + name + "` is a built-in name";
    return {};
}

std::optional<std::string> readText(DocumentStore &documents, const std::string &path,
                                    std::string &error) {
    if (Document *open = documents.findByKey(canonicalPath(path)))
        return open->text;
    return driver::readSourceFromDisk(path, error);
}

std::unique_ptr<Analysis> analyzeFile(const std::string &entry, driver::SourceReader reader) {
    try {
        return Analysis::analyze(entry, std::move(reader));
    } catch (const std::exception &failure) {
        std::fprintf(stderr, "saqut lsp: check of %s failed: %s\n", entry.c_str(), failure.what());
        return nullptr;
    }
}

// The checks of the project files the first one did not load. A file that cannot use the name is
// left out, except for a member: a subclass links two members without writing their name.
bool addProjectChecks(std::vector<Check> &checks, const std::string &current,
                      const std::string &name, RenameKind kind, ProjectIndex &project,
                      DocumentStore &documents) {
    std::set<std::string> candidates;
    for (const ProjectFile *found : project.files(current, documents))
        candidates.insert(found->path);
    for (const auto &[uri, document] : documents.all())
        if (document.key != canonicalPath(current))
            candidates.insert(document.key);
    for (const std::string &candidate : candidates) {
        bool covered = false;
        for (const Check &check : checks)
            covered = covered || check.program->covers(candidate);
        std::string error;
        std::optional<std::string> text = readText(documents, candidate, error);
        if (covered || !text ||
            (kind != RenameKind::Member && text->find(name) == std::string::npos))
            continue;
        Check check;
        check.entry = candidate;
        check.owned = analyzeFile(candidate, [&](const std::string &path, std::string &reason) {
            return readText(documents, path, reason);
        });
        if (!check.owned)
            return false;
        check.analysis = check.owned.get();
        check.program = std::make_unique<RenameProgram>(*check.analysis);
        checks.push_back(std::move(check));
    }
    return true;
}

bool coversAny(const RenameProgram &program, const std::set<DeclarationKey> &seeds) {
    return std::any_of(seeds.begin(), seeds.end(),
                       [&](const DeclarationKey &seed) { return program.covers(seed.first); });
}

// The declarations that are renamed together, over every check.
std::set<DeclarationKey> familyOf(const std::vector<Check> &checks, DeclarationKey first,
                                  const std::string &name) {
    std::set<DeclarationKey> seeds{std::move(first)};
    size_t before = 0;
    while (before != seeds.size()) {
        before = seeds.size();
        for (const Check &check : checks)
            if (coversAny(*check.program, seeds))
                check.program->growFamily(seeds, name);
    }
    return seeds;
}

// A check that has errors and may use what is renamed makes the answer incomplete.
std::string brokenUser(const std::vector<Check> &checks, const std::set<DeclarationKey> &seeds,
                       const std::string &name, DocumentStore &documents) {
    for (const Check &check : checks) {
        std::string error = firstError(*check.analysis);
        if (error.empty())
            continue;
        bool uses = coversAny(*check.program, seeds);
        std::string unreadable;
        std::optional<std::string> text = readText(documents, check.entry, unreadable);
        for (const DeclarationKey &seed : seeds) {
            std::string file = std::filesystem::path(seed.first).filename().string();
            uses = uses || (text && text->find(name) != std::string::npos &&
                            text->find(file) != std::string::npos);
        }
        if (uses)
            return "fix the errors first, the names are not reliable until then (" + error + ")";
    }
    return {};
}

void addRange(RenameAnswer &answer, const Analysis &analysis, const RenameProgram &program,
              const frontend::SourceSpan &span) {
    RenamedFile &file = answer.files[program.keyOf(span.file)];
    if (file.text.empty())
        file.text = analysis.checked().sources().fileById(span.file)->text();
    for (const RenameRange &range : file.ranges)
        if (range.begin == span.begin)
            return;
    file.ranges.push_back({span.begin, span.end});
}

// Where `offset` of `key` is once the files are rewritten.
size_t movedOffset(const RenameAnswer &answer, const std::string &key, size_t offset,
                   const std::string &newName) {
    auto file = answer.files.find(key);
    if (file == answer.files.end())
        return offset;
    long long moved = static_cast<long long>(offset);
    for (const RenameRange &range : file->second.ranges)
        if (range.begin < offset)
            moved += static_cast<long long>(newName.size()) -
                     static_cast<long long>(range.end - range.begin);
    return static_cast<size_t>(moved);
}

// (file, offset of a use, file of its declaration, offset of it)
using Binding = std::tuple<std::string, size_t, std::string, size_t>;

std::set<Binding> bindingsOf(const RenameProgram &program, const RenameAnswer *moved,
                             const std::string &newName) {
    std::set<Binding> result;
    auto place = [&](const std::string &key, size_t offset) {
        return moved ? movedOffset(*moved, key, offset, newName) : offset;
    };
    for (const Occurrence &occurrence : program.occurrences()) {
        if (program.isStandard(occurrence.name.file))
            continue;
        std::string file = program.keyOf(occurrence.name.file);
        DeclarationKey declared;
        if (const SyntaxNode *node = program.entity(occurrence.declaration))
            declared = program.declarationKey(*node);
        result.insert({file, place(file, occurrence.name.begin), declared.first,
                       place(declared.first, declared.second)});
    }
    return result;
}

// Analyzes every affected check again with the new text; says why the rename cannot be done.
std::string verify(const std::vector<const Check *> &affected, const RenameAnswer &answer,
                   const std::string &newName, DocumentStore &documents) {
    std::map<std::string, std::string> rewritten;
    for (const auto &[key, file] : answer.files) {
        std::string text = file.text;
        std::vector<RenameRange> ranges = file.ranges;
        std::sort(ranges.begin(), ranges.end(),
                  [](const RenameRange &a, const RenameRange &b) { return a.begin > b.begin; });
        for (const RenameRange &range : ranges)
            text.replace(range.begin, range.end - range.begin, newName);
        rewritten[key] = std::move(text);
    }
    for (const Check *check : affected) {
        std::unique_ptr<Analysis> after =
            analyzeFile(check->entry, [&](const std::string &path, std::string &reason) {
                auto found = rewritten.find(canonicalPath(path));
                return found != rewritten.end() ? std::optional<std::string>(found->second)
                                                : readText(documents, path, reason);
            });
        if (!after)
            return "the renamed program could not be checked";
        if (std::string error = firstError(*after); !error.empty())
            return "the new name would break the program (" + error + ")";
        RenameProgram program(*after);
        if (bindingsOf(*check->program, &answer, newName) != bindingsOf(program, nullptr, newName))
            return "the new name would change what another name means: it is already in use here";
    }
    return {};
}

} // namespace

RenameTarget renameTargetAt(const Analysis &analysis, const frontend::SourceFile &file,
                            size_t offset) {
    RenameProgram program(analysis);
    Cursor cursor = cursorAt(program, analysis, file, offset);
    RenameTarget target;
    target.refusal = refusalFor(program, cursor, analysis);
    if (target.refusal.empty()) {
        target.span = cursor.found->name;
        target.name = cursor.written;
    }
    return target;
}

RenameAnswer renameAt(const Analysis &analysis, const frontend::SourceFile &file, size_t offset,
                      const std::string &newName, ProjectIndex &project, DocumentStore &documents) {
    RenameAnswer answer;
    std::vector<Check> checks;
    checks.push_back({file.name(), &analysis, nullptr, std::make_unique<RenameProgram>(analysis)});
    Cursor cursor = cursorAt(*checks.front().program, analysis, file, offset);
    answer.refusal = refusalFor(*checks.front().program, cursor, analysis);
    if (!answer.refusal.empty() || newName == cursor.written)
        return answer;
    RenameKind kind = checks.front().program->kindOf(*cursor.entity);
    answer.refusal = invalidName(newName, cursor.alias ? RenameKind::Local : kind);
    if (!answer.refusal.empty())
        return answer;
    DeclarationKey declared = checks.front().program->declarationKey(*cursor.entity);
    // an alias is the file's own word: no other file is looked at
    if (!cursor.alias && kind != RenameKind::Local &&
        !addProjectChecks(checks, file.name(), cursor.written, kind, project, documents)) {
        answer.refusal = "a file of the workspace could not be checked";
        return answer;
    }
    std::set<DeclarationKey> seeds = familyOf(checks, declared, std::string(cursor.entity->text));
    if (!cursor.alias) {
        answer.refusal = brokenUser(checks, seeds, cursor.written, documents);
        if (!answer.refusal.empty())
            return answer;
    }

    std::vector<const Check *> affected;
    for (const Check &check : checks) {
        const RenameProgram &program = *check.program;
        bool used = false;
        for (const Occurrence &occurrence : program.occurrences()) {
            const SyntaxNode *entity = program.entity(occurrence.declaration);
            if (entity == nullptr || program.isStandard(occurrence.name.file) ||
                seeds.count(program.declarationKey(*entity)) == 0 ||
                (cursor.alias && occurrence.name.file != file.id()) ||
                writtenAt(*check.analysis, occurrence.name) != cursor.written)
                continue;
            addRange(answer, *check.analysis, program, occurrence.name);
            used = true;
        }
        if (used)
            affected.push_back(&check);
    }
    std::set<std::string> edited;
    for (const auto &[key, renamed] : answer.files)
        edited.insert(key);
    for (const Check *check : affected)
        if (check->program->isTaken(seeds, edited, newName)) {
            answer.refusal = "`" + newName + "` is already declared here";
            break;
        }
    if (answer.refusal.empty())
        answer.refusal = verify(affected, answer, newName, documents);
    if (!answer.refusal.empty())
        answer.files.clear();
    return answer;
}

} // namespace saqut::language
