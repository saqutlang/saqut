// See ProjectIndex.h.
#include "language/ProjectIndex.h"

#include "driver/ModuleLoader.h"

#include "driver/StandardLibrary.h"
#include "language/Uri.h"
#include "support/CompilerMutation.h"

#include <filesystem>
#include <functional>
#include <set>

namespace saqut::language {

namespace fs = std::filesystem;

namespace {

bool isSkippedDirectory(const std::string &name) {
    if (compilerMutation() == 534) // mutation 534: hidden and build folders are read
        return false;
    return name.starts_with(".") || name == "node_modules" || name == "build" ||
           name.starts_with("build-") || name.starts_with("build_") ||
           name.starts_with("cmake-build");
}

// A copy of the standard library is not imported by a path: its names come from the embedded one.
bool isStandardCopy(const fs::path &path) {
    return path.parent_path().filename() == "std" &&
           driver::findStandardSource(path.stem().string()) != nullptr;
}

bool isSource(const fs::path &path) {
    return path.extension() == ".sqt" && !path.filename().string().starts_with(".") &&
           !isStandardCopy(path);
}

// Adds the sources below `root`. Links to directories are not followed, so no link loops.
void list(const fs::path &root, std::set<std::string> &found, size_t &seen) {
    std::error_code error;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error);
    for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
        if (++seen > ProjectIndex::kMaxEntries || found.size() >= ProjectIndex::kMaxFiles)
            return;
        std::error_code ignored;
        if (it->is_directory(ignored)) {
            if (isSkippedDirectory(it->path().filename().string()))
                it.disable_recursion_pending();
        } else if (isSource(it->path()) && it->is_regular_file(ignored)) {
            found.insert(canonicalPath(it->path().string()));
        }
    }
}

bool isBelow(const std::string &path, const std::string &root) {
    fs::path relative = fs::path(path).lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..")
        return false;
    for (const fs::path &part : relative.parent_path())
        if (isSkippedDirectory(part.string()))
            return false;
    return true;
}

} // namespace

std::vector<const ProjectFile *> ProjectIndex::files(const std::string &current,
                                                     DocumentStore &documents) {
    std::vector<std::string> roots;
    for (const std::string &root : roots_)
        roots.push_back(canonicalPath(root));
    std::string self = canonicalPath(current);
    std::error_code error;
    if (roots.empty() && fs::is_directory(fs::path(self).parent_path(), error))
        roots.push_back(fs::path(self).parent_path().string());

    std::set<std::string> found;
    size_t seen = 0;
    for (const std::string &root : roots)
        list(root, found, seen);
    std::map<std::string, const Document *> open;
    for (const auto &[uri, document] : documents.all()) {
        if (compilerMutation() == 535) // mutation 535: the editor's text is ignored
            break;
        open[document.key] = &document;
        for (const std::string &root : roots)
            if (isSource(document.key) && isBelow(document.key, root))
                found.insert(document.key); // not saved yet
    }
    found.erase(self);
    if (entries_.size() > 2 * kMaxFiles)
        entries_.clear();

    std::vector<const ProjectFile *> result;
    for (const std::string &path : found) {
        auto document = open.find(path);
        bool fromEditor = document != open.end();
        uint64_t stamp = 0;
        uintmax_t size = 0;
        if (fromEditor) {
            stamp = std::hash<std::string>()(document->second->text);
            size = document->second->text.size();
        } else {
            std::error_code missing;
            auto time = fs::last_write_time(path, missing);
            if (!missing)
                size = fs::file_size(path, missing);
            if (missing)
                continue;
            stamp = static_cast<uint64_t>(time.time_since_epoch().count());
        }
        if (size > kMaxFileBytes)
            continue;
        auto [entry, fresh] = entries_.try_emplace(path);
        Entry &cached = entry->second;
        bool same = !fresh && cached.stamp == stamp && cached.size == size &&
                    cached.fromEditor == fromEditor;
        if (compilerMutation() == 536) // mutation 536: a changed file is not read again
            same = !fresh;
        if (!same) {
            std::string reason;
            std::optional<std::string> text =
                fromEditor ? document->second->text : driver::readSourceFromDisk(path, reason);
            if (!text) {
                entries_.erase(entry);
                continue;
            }
            cached = {{path, driver::parseModuleNames(path, *text)}, stamp, size, fromEditor};
        }
        result.push_back(&cached.file);
    }
    return result;
}

} // namespace saqut::language
