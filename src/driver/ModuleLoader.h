// Reads the entry .sqt file and every file it imports, directly or not, each exactly once
// (DECISIONS.md K-46: one parse per file, circular imports allowed). An import path is relative to
// the directory of the importing file; a bare name (`"math"`) is an embedded standard module
// (K-78), and `string` and `array` are loaded into every program. Errors (unreadable file, parse
// errors) go to the shared sink. File contents come from a SourceReader (the disk by default; an
// editor hands in unsaved text).
#pragma once

#include "compiler/Compiler.h"
#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::driver {

// The text of the file at `path` (as written by the user or built from an import); nullopt with the
// reason in `error`.
using SourceReader =
    std::function<std::optional<std::string>(const std::string &path, std::string &error)>;
std::optional<std::string> readSourceFromDisk(const std::string &path, std::string &error);

class ModuleLoader {
  public:
    explicit ModuleLoader(frontend::DiagnosticSink &sink, SourceReader reader = readSourceFromDisk)
        : sink_(sink), reader_(std::move(reader)) {}

    // The bodies of the standard modules are skipped and parsed when the checker needs them
    // (compiler/CheckOptions::lazyStandard).
    void deferStandardBodies() { deferStandardBodies_ = true; }
    // False when the entry file itself cannot be read (nothing was loaded).
    // `standardEntry`: an entry named std/<module>.sqt is that standard module (an editor opens
    // the library itself).
    bool load(const std::string &entryPath, bool standardEntry = false);
    // Like load, with an entry the caller has parsed itself (`saqut exec`). `name` is what
    // diagnostics call it; its imports are relative to the working directory.
    void loadParsed(const std::string &name, std::unique_ptr<frontend::SourceFile> file,
                    std::unique_ptr<frontend::SyntaxTree> tree);
    const compiler::SourceSet &sources() const { return sources_; }
    // Hands the loaded files over (to checkProgram); the loader is done after this.
    compiler::SourceSet takeSources() { return std::move(sources_); }
    const std::string &entryError() const { return entryError_; }

  private:
    // Index of the file in the module list, loading it on first use; -1 when it cannot be read.
    long fileIndex(const std::string &path, std::string &error);
    // Index of an embedded standard module (std/<name>.sqt), loading it on first use.
    long standardIndex(const std::string &name);
    // Parses `text` as the next module under the lookup key `key`.
    size_t addModule(const std::string &key, const std::string &path, const std::string &text,
                     bool isStandard);
    void resolveImports(size_t index);
    // What follows the entry: the implicit modules, the imports, the modules loaded last.
    void loadRest();
    bool loadStandardEntry(const std::string &path);

    frontend::DiagnosticSink &sink_;
    bool deferStandardBodies_ = false;
    SourceReader reader_;
    compiler::SourceSet sources_;
    std::unordered_map<std::string, size_t> byCanonicalPath_;
    std::unordered_map<std::string, std::string> unreadable_; // key -> why
    std::string entryError_;
};

} // namespace saqut::driver
