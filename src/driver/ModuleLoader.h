// Reads the entry .sqt file and every file it imports, directly or not, each exactly once (DECISIONS.md
// K-46: one parse per file, circular imports allowed). An import path is relative to the directory
// of the importing file; a bare name (`"math"`) is an embedded standard module (K-78), and `string`
// and `array` are loaded into every program. Errors (unreadable file, parse errors) go to the shared sink.
#pragma once

#include "compiler/Compiler.h"
#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::driver {

class ModuleLoader {
  public:
    explicit ModuleLoader(frontend::DiagnosticSink &sink) : sink_(sink) {}

    // False when the entry file itself cannot be read (nothing was loaded).
    bool load(const std::string &entryPath);
    // [0] is the entry file.
    const std::vector<compiler::SourceModule> &modules() const { return modules_; }
    // The file a diagnostic points into (SourceSpan::file); null for an unknown id.
    const frontend::SourceFile *fileById(uint32_t id) const;
    const std::string &entryError() const { return entryError_; }

  private:
    struct LoadedFile {
        std::unique_ptr<frontend::SourceFile> file;
        std::unique_ptr<frontend::SyntaxTree> tree;
    };
    // Index of the file in modules_, loading it on first use; -1 when it cannot be read.
    long fileIndex(const std::string &path, std::string &error);
    // Index of an embedded standard module (std/<name>.sqt), loading it on first use.
    long standardIndex(const std::string &name);
    // Parses `text` as module number modules_.size() under the lookup key `key`.
    size_t addModule(const std::string &key, const std::string &path, const std::string &text,
                     bool isStandard);
    void resolveImports(size_t index);

    frontend::DiagnosticSink &sink_;
    std::vector<LoadedFile> files_;
    std::vector<compiler::SourceModule> modules_;
    std::unordered_map<std::string, size_t> byCanonicalPath_;
    std::string entryError_;
};

} // namespace saqut::driver
