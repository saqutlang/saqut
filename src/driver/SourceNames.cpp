// Symbol name -> source name (driver/SourceNames.h).
#include "driver/SourceNames.h"

namespace saqut::driver {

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

} // namespace saqut::driver
