// Module loading for the .sqt driver (DECISIONS.md L-11, DECISIONS.md K-46).
#include "driver/ModuleLoader.h"

#include "driver/StandardLibrary.h"
#include "frontend/Lexer.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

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

std::optional<std::string> readSourceFromDisk(const std::string &path, std::string &error) {
    std::error_code ignored;
    if (fs::is_directory(path, ignored)) {
        error = "it is a directory";
        return std::nullopt;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = std::strerror(errno);
        return std::nullopt;
    }
    std::stringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

bool ModuleLoader::loadStandardEntry(const std::string &path) {
    fs::path given(path);
    std::string name = given.stem().string();
    if (given.parent_path().filename() != "std" || given.extension() != ".sqt" ||
        findStandardSource(name) == nullptr)
        return false;
    std::optional<std::string> text = reader_(path, entryError_);
    if (!text)
        return false;
    addModule("<std>/" + name, path, *text, true);
    return true;
}

bool ModuleLoader::load(const std::string &entryPath, bool standardEntry) {
    if (!(standardEntry && loadStandardEntry(entryPath)) && fileIndex(entryPath, entryError_) < 0)
        return false;
    loadRest();
    return true;
}

void ModuleLoader::loadParsed(const std::string &name, std::unique_ptr<frontend::SourceFile> file,
                              std::unique_ptr<frontend::SyntaxTree> tree) {
    compiler::SourceModule module;
    module.file = file.get();
    module.unit = tree->root;
    sources_.files.push_back(std::move(file));
    sources_.trees.push_back(std::move(tree));
    sources_.modules.push_back(std::move(module));
    byCanonicalPath_[name] = 0;
    loadRest();
}

void ModuleLoader::loadRest() {
    for (std::string_view name : implicitStandardModules())
        standardIndex(std::string(name));
    // fileIndex appends; the loop also visits the files that resolving the imports added
    for (size_t index = 0; index < sources_.modules.size(); ++index)
        resolveImports(index);
    // `channel<T>` (std/channel.sqt) comes after the user's files: their module numbers (the HIR
    // symbol prefixes) stay what they were
    standardIndex("channel");
    standardIndex("sync"); // `mutex<T>`, `atomic<T>`
}

long ModuleLoader::fileIndex(const std::string &path, std::string &error) {
    std::error_code ignored;
    std::string key = fs::weakly_canonical(fs::path(path), ignored).string();
    if (compilerMutation() == 71) // mutation 71: no normalization, a file reached two
        key = path;               // ways loads twice
    auto known = byCanonicalPath_.find(key);
    if (known != byCanonicalPath_.end())
        return static_cast<long>(known->second);
    auto failed = unreadable_.find(key);
    if (failed != unreadable_.end()) {
        error = failed->second;
        return -1;
    }
    std::optional<std::string> text = reader_(path, error);
    if (!text) {
        unreadable_[key] = error;
        return -1;
    }
    return static_cast<long>(addModule(key, path, *text, false));
}

size_t ModuleLoader::addModule(const std::string &key, const std::string &path,
                               const std::string &text, bool isStandard) {
    auto id = static_cast<uint32_t>(sources_.files.size()); // a span's file id is the module index
    auto file =
        std::make_unique<frontend::SourceFile>(frontend::SourceFile::load(path, text, sink_, id));
    auto tree = std::make_unique<frontend::SyntaxTree>(
        frontend::parseSourceUnit(*file, sink_, isStandard && deferStandardBodies_));
    compiler::SourceModule module;
    module.file = file.get();
    module.unit = tree->root;
    module.tree = tree->deferred ? tree.get() : nullptr;
    module.isStandard = isStandard;
    sources_.files.push_back(std::move(file));
    sources_.trees.push_back(std::move(tree));
    sources_.modules.push_back(std::move(module));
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
    fs::path directory = fs::path(sources_.modules[index].file->name()).parent_path();
    for (const SyntaxNode *item : sources_.modules[index].unit->children) {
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
            auto target = static_cast<size_t>(standardIndex(relative));
            sources_.modules[index].imports[item] = target;
            compiler::SourceModule &from = sources_.modules[index];
            compiler::SourceModule &library = sources_.modules[target];
            if (!from.isStandard && library.importedAt.empty())
                library.importedAt =
                    from.file->name() + ":" +
                    std::to_string(from.file->lineColumn(pathNode.span.begin).line);
            continue;
        }
        std::string error;
        std::string path = (directory / relative).lexically_normal().string();
        if (compilerMutation() == 71)
            path = (directory / relative).string();
        long target = fileIndex(path, error);
        if (target < 0) {
            sink_.error(DiagnosticCode::InvalidImport, pathNode.span,
                        "cannot read `" + relative + "` (" + path + "): " + error);
            continue;
        }
        sources_.modules[index].imports[item] = static_cast<size_t>(target);
    }
}

} // namespace saqut::driver
