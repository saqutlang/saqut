// Symbol name -> source name (driver/SourceNames.h).
#include "driver/SourceNames.h"

#include "driver/StandardLibrary.h"
#include "support/CompilerMutation.h"

#include <string_view>

namespace saqut::driver {

namespace {

// A top-level function of a standard module without `export`; class members are indented.
bool isStandardHelper(const hir::Module &module, const hir::Function &function) {
    unsigned file = function.loc.file; // 1-based
    if (file == 0 || file > module.files.size() || function.definitionLine == 0)
        return false;
    for (const StandardSource &source : standardSources()) {
        if (standardFileName(source.name) != module.files[file - 1])
            continue;
        std::string_view text = source.text;
        for (unsigned line = 1; line < function.definitionLine; ++line)
            text.remove_prefix(std::min(text.find('\n'), text.size() - 1) + 1);
        return !text.starts_with("export ") && !text.starts_with(' ');
    }
    return false;
}

} // namespace

backend::SourceNames sourceNames(const hir::Module &module) {
    backend::SourceNames names;
    for (const auto &function : module.functions())
        if (!function->isExtern && !function->dbgName.empty())
            names[function->name] = function->dbgName;
    // the .sqt wrapper around the user's `main` has that symbol; two `main`s would mislead
    if (names.count("sqt.main"))
        names["main"] = "saqut.entry";
    return names;
}

backend::SourceNames publicSourceNames(const hir::Module &module) {
    backend::SourceNames names = sourceNames(module);
    for (const auto &function : module.functions())
        // mutation 936: the helpers of the standard library are told too
        if (compilerMutation() != 936 && isStandardHelper(module, *function))
            names.erase(function->name);
    return names;
}

} // namespace saqut::driver
