// The top level names of the project's .sqt files: the workspace folders, or the folder of the
// file asked about. Every request lists the folders again and reads only what changed, so created,
// edited and deleted files are never stale; an open document counts with its editor text.
#pragma once

#include "driver/ModuleExports.h"
#include "language/DocumentStore.h"

#include <map>
#include <string>
#include <vector>

namespace saqut::language {

struct ProjectFile {
    std::string path; // canonical
    std::vector<driver::ModuleName> names;
};

class ProjectIndex {
  public:
    // Limits: the server answers one request at a time, so a huge folder is only read in part.
    static constexpr size_t kMaxFiles = 2000;
    static constexpr size_t kMaxEntries = 20000;
    static constexpr size_t kMaxFileBytes = 512 * 1024;

    void setRoots(std::vector<std::string> roots) { roots_ = std::move(roots); }

    // The files, sorted by path. `current`: the path of the file asked about (not listed). The
    // pointers stay valid until the next call.
    std::vector<const ProjectFile *> files(const std::string &current, DocumentStore &documents);

  private:
    struct Entry {
        ProjectFile file;
        uint64_t stamp = 0; // of the disk file or of the editor text
        uintmax_t size = 0;
        bool fromEditor = false;
    };

    std::vector<std::string> roots_;
    std::map<std::string, Entry> entries_;
};

} // namespace saqut::language
