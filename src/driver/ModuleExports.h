// The top level names of a module, read from its syntax tree alone (no type check): what another
// file can import. The language server (language/AutoImport.h) and the import hints
// (driver/ImportHint.h) use it.
#pragma once

#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <string>
#include <vector>

namespace saqut::driver {

enum class NameKind { Function, Struct, Class, Interface, Enum, Constant, Variable };

struct ModuleName {
    std::string name;
    NameKind kind = NameKind::Function;
    bool exported = false;
    std::string signature;     // as hover shows it
    std::string documentation; // the comment above it
};

// One entry per name (the first of overloaded functions); `__` names are left out.
std::vector<ModuleName> moduleNames(const frontend::SourceFile &file,
                                    const frontend::SyntaxNode &unit);
// Parses `text` and reads its names; a broken file gives those the parser could still read.
std::vector<ModuleName> parseModuleNames(const std::string &fileName, std::string_view text);

struct StandardModule {
    std::string name;              // as written in an import: "fs"
    std::vector<ModuleName> names; // what `import { }` can name
};

// The embedded standard modules with something to import, read once.
const std::vector<StandardModule> &standardModules();

} // namespace saqut::driver
