// The hint of an undefined name or unknown type that another module declares: how to import it.
// The command line knows the standard modules only (it never scans directories); the language
// server adds the project's files (language/AutoImport.h).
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

// The standard modules that export the name.
std::vector<ImportSource> standardImportSources(const MissingName &missing);

} // namespace saqut::driver
