// See ProjectReferences.h.
#include "language/ProjectReferences.h"

#include "driver/ModuleLoader.h"
#include "language/Uri.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <tuple>

namespace saqut::language {

namespace {

// The embedded std files are no paths: they keep their names.
std::string keyOf(const frontend::SourceFile &file, bool isStandard) {
    return isStandard ? file.name() : canonicalPath(file.name());
}

// Unsaved text first, then the disk.
std::optional<std::string> readText(DocumentStore &documents, const std::string &path,
                                    std::string &error) {
    // mutation 770: the editor's text is not looked at
    if (compilerMutation() != 770)
        if (Document *open = documents.findByKey(canonicalPath(path)))
            return open->text;
    return driver::readSourceFromDisk(path, error);
}

// Where `analysis` knows the file with this key.
const frontend::SourceFile *fileWith(const Analysis &analysis, const std::string &key) {
    for (const auto &file : analysis.checked().sources().files)
        if (file->name() == key || canonicalPath(file->name()) == key)
            return file.get();
    return nullptr;
}

void cover(const Analysis &analysis, std::set<std::string> &covered) {
    for (const auto &file : analysis.checked().sources().files)
        covered.insert(canonicalPath(file->name()));
}

using Place = std::tuple<std::string, size_t>;

Place placeOf(const Location &location) {
    return {keyOf(*location.file, location.isStandard), location.span.begin};
}

} // namespace

References projectReferences(const Analysis &analysis, const frontend::SourceFile &file,
                             size_t offset, ProjectIndex &project, DocumentStore &documents) {
    References result;
    result.uses = analysis.referencesAt(file, offset);
    std::optional<Location> declaration = analysis.sharedDeclarationAt(file, offset);
    // mutation 769: only the files of this check are looked at
    if (!declaration || compilerMutation() == 769)
        return result;
    std::string declaring = keyOf(*declaration->file, declaration->isStandard);
    std::string name(
        declaration->file->text().substr(declaration->span.begin, declaration->span.length()));
    std::set<std::string> covered;
    cover(analysis, covered);
    std::set<Place> known;
    for (const Location &use : result.uses)
        known.insert(placeOf(use));
    std::vector<std::string> candidates;
    for (const ProjectFile *found : project.files(file.name(), documents))
        candidates.push_back(found->path);

    std::vector<std::pair<Place, Location>> more;
    for (const std::string &candidate : candidates) {
        std::string error;
        if (covered.count(candidate) != 0)
            continue;
        // a file that never writes the name cannot use it
        std::optional<std::string> text = readText(documents, candidate, error);
        if (!text || text->find(name) == std::string::npos)
            continue;
        std::unique_ptr<Analysis> other;
        try {
            other = Analysis::analyze(candidate, [&](const std::string &path, std::string &reason) {
                return readText(documents, path, reason);
            });
        } catch (const std::exception &failure) {
            std::fprintf(stderr, "saqut lsp: check of %s failed: %s\n", candidate.c_str(),
                         failure.what());
            continue;
        }
        cover(*other, covered);
        const frontend::SourceFile *there = fileWith(*other, declaring);
        if (there == nullptr)
            continue;
        for (const Location &use : other->referencesAt(*there, declaration->span.begin))
            if (known.insert(placeOf(use)).second)
                more.push_back({placeOf(use), use});
        result.checks.push_back(std::move(other));
    }
    std::sort(more.begin(), more.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &[place, use] : more)
        result.uses.push_back(use);
    return result;
}

} // namespace saqut::language
