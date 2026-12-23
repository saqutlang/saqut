// The hint of an undefined name or unknown type that another module declares: how to import it.
// Both ask importSources(). The command line passes the files the program has loaded (it never
// scans directories), the language server every file of the project (language/AutoImport.h).
#pragma once

#include "driver/ModuleExports.h"
#include "frontend/Diagnostic.h"
#include "frontend/SyntaxTree.h"

#include <optional>
#include <string>
#include <vector>

namespace saqut::driver {

// What the place of an undefined name accepts.
enum class Wanted { Any, Function, Type };

struct MissingName {
    std::string name;
    Wanted wanted = Wanted::Any;
};

// The name an "unknown name / function / type" diagnostic is about; nullopt for any other.
std::optional<MissingName> missingName(const frontend::Diagnostic &diagnostic);

bool accepts(Wanted wanted, NameKind kind);

// The file whose tree is `unit` declares or imports `name` itself: an import would not help.
bool declaresOrImports(const frontend::SyntaxNode &unit, std::string_view name);

struct ImportSource {
    std::string path; // as written in the import: "fs", "lib/json.sqt"
    bool exported = true;
};

// `import it: ...` for the first three exporting sources, else "is in X but is not exported";
// empty when there is no source.
std::string importHint(const std::string &name, const std::vector<ImportSource> &sources);

// `name` as written between the quotes of an import path; nullopt when it cannot be written there.
std::optional<std::string> writtenImportPath(const std::string &name);
// What the file at `importer` writes to import the file at `target`; both paths are canonical.
std::optional<std::string> importPathFrom(const std::string &importer, const std::string &target);

// A file of the program or the project that could be imported.
struct ModuleFile {
    std::string path; // canonical
    const std::vector<ModuleName> *names = nullptr;
};

// The standard modules and then `files` (in the given order) that declare the name, as the file
// at `importer` would import them.
std::vector<ImportSource> importSources(const MissingName &missing, const std::string &importer,
                                        const std::vector<ModuleFile> &files);

} // namespace saqut::driver
