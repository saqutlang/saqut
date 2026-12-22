// Module loading for the .sqt driver (DECISIONS.md L-11, DECISIONS.md K-46).
#include "driver/ModuleLoader.h"

#include "compiler/CompilerMutation.h"
#include "driver/StandardLibrary.h"
#include "frontend/Lexer.h"
#include "frontend/Parser.h"

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace saqut::driver {

namespace fs = std::filesystem;
using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

bool ModuleLoader::load(const std::string &entryPath) {
    if (fileIndex(entryPath, entryError_) < 0)
        return false;
    for (std::string_view name : implicitStandardModules())
        standardIndex(std::string(name));
    // fileIndex appends; the loop also visits the files that resolving the imports added
    for (size_t index = 0; index < modules_.size(); ++index)
        resolveImports(index);
    // `channel<T>` (std/channel.sqt) comes after the user's files: their module numbers (the HIR symbol prefixes)
    // stay what they were
    standardIndex("channel");
    standardIndex("sync"); // `mutex<T>`, `atomic<T>`
    return true;
}

const frontend::SourceFile *ModuleLoader::fileById(uint32_t id) const {
    return id < files_.size() ? files_[id].file.get() : nullptr;
}

long ModuleLoader::fileIndex(const std::string &path, std::string &error) {
    std::error_code ignored;
    std::string key = fs::weakly_canonical(fs::path(path), ignored).string();
    if (compiler::compilerMutation() == 71) // mutation 71: no normalization, a file reached two
        key = path;                         // ways loads twice
    auto known = byCanonicalPath_.find(key);
    if (known != byCanonicalPath_.end())
        return static_cast<long>(known->second);
    if (fs::is_directory(path, ignored)) {
        error = "it is a directory";
        return -1;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = std::strerror(errno);
        return -1;
    }
    std::stringstream buffer;
    buffer << input.rdbuf();
    return static_cast<long>(addModule(key, path, buffer.str(), false));
}

size_t ModuleLoader::addModule(const std::string &key, const std::string &path,
                               const std::string &text, bool isStandard) {
    auto id = static_cast<uint32_t>(files_.size()); // a span's file id is the module index
    LoadedFile loaded;
    loaded.file =
        std::make_unique<frontend::SourceFile>(frontend::SourceFile::load(path, text, sink_, id));
    loaded.tree =
        std::make_unique<frontend::SyntaxTree>(frontend::parseSourceUnit(*loaded.file, sink_));
    compiler::SourceModule module;
    module.file = loaded.file.get();
    module.unit = loaded.tree->root;
    module.isStandard = isStandard;
    files_.push_back(std::move(loaded));
    modules_.push_back(std::move(module));
    byCanonicalPath_[key] = id;
    return id;
}

// The key starts with a character no canonical path has, so a user file can never be the std one.
long ModuleLoader::standardIndex(const std::string &name) {
    std::string key = "<std>/" + name;
    auto known = byCanonicalPath_.find(key);
    if (known != byCanonicalPath_.end())
        return static_cast<long>(known->second);
    const StandardSource *source = findStandardSource(name);
    if (source == nullptr)
        return -1;
    return static_cast<long>(addModule(key, standardFileName(name), source->text, true));
}

void ModuleLoader::resolveImports(size_t index) {
    fs::path directory = fs::path(modules_[index].file->name()).parent_path();
    for (const SyntaxNode *item : modules_[index].unit->children) {
        if (item->kind != NodeKind::Import || item->children.empty() ||
            item->children.back()->kind != NodeKind::String)
            continue; // the parser reported a broken import
        const SyntaxNode &pathNode = *item->children.back();
        std::string relative = frontend::decodeStringLiteral(pathNode.text);
        if (relative.empty() || fs::path(relative).is_absolute()) {
            sink_.error(DiagnosticCode::InvalidImport, pathNode.span,
                        "an import path names a file relative to this one",
                        "`import { name } from \"other.sqt\";`");
            continue;
        }
        if (findStandardSource(relative) != nullptr) { // `import { abs } from "math";` (K-78)
            modules_[index].imports[item] = static_cast<size_t>(standardIndex(relative));
            continue;
        }
        std::string error;
        std::string path = (directory / relative).lexically_normal().string();
        if (compiler::compilerMutation() == 71)
            path = (directory / relative).string();
        long target = fileIndex(path, error);
        if (target < 0) {
            sink_.error(DiagnosticCode::InvalidImport, pathNode.span,
                        "cannot read `" + relative + "` (" + path + "): " + error);
            continue;
        }
        modules_[index].imports[item] = static_cast<size_t>(target);
    }
}

} // namespace saqut::driver
