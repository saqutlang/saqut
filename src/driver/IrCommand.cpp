// Which functions a listing shows (driver/IrCommand.h); the text comes from the backend.
#include "driver/IrCommand.h"

#include "driver/HirDriver.h"
#include "driver/HirSource.h"
#include "driver/SourceNames.h"
#include "driver/SqtDriver.h"
#include "driver/WhyReport.h"
#include "support/CompilerMutation.h"
#include "support/EditDistance.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace saqut::driver {

namespace {

// `Box<int>.get` -> `Box.get`
std::string withoutTypeArguments(const std::string &name) {
    std::string plain;
    int depth = 0;
    for (char c : name) {
        if (c == '<')
            ++depth;
        if (depth == 0)
            plain += c;
        if (c == '>')
            --depth;
    }
    return plain;
}

// The name in the source; compiler glue has none.
std::string sourceName(const hir::Function &function) { return function.dbgName; }

bool isShown(const hir::Function &function) {
    return !function.isExtern && !function.dbgName.empty() &&
           !function.name.starts_with("sqt.spawn.") &&
           !function.name.starts_with("sqt.callback.loop.");
}

// The functions of the given file, which is the one `main` is in.
std::vector<std::string> functionsOfEntryFile(const hir::Module &module) {
    const hir::Function *main = module.getFunction("sqt.main");
    std::vector<std::string> names;
    for (const auto &function : module.functions())
        // mutation 467: the imported and the standard files are listed too
        if (isShown(*function) &&
            (compilerMutation() == 467 || (main && function->loc.file == main->loc.file)))
            names.push_back(function->name);
    return names;
}

// Functions of the given file come first: a std member does not hide behind the user's name.
std::vector<std::string> functionsCalled(const hir::Module &module, const std::string &wanted) {
    const hir::Function *main = module.getFunction("sqt.main");
    std::vector<std::string> own, others;
    for (const auto &function : module.functions()) {
        std::string name = sourceName(*function);
        if (!isShown(*function) || (name != wanted && withoutTypeArguments(name) != wanted))
            continue;
        bool here = main && function->loc.file == main->loc.file;
        (here ? own : others).push_back(function->name);
    }
    std::vector<std::string> &found = own.empty() ? others : own;
    if (compilerMutation() == 466 && found.size() > 1) // mutation 466: only one overload
        found.resize(1);
    return found;
}

void reportUnknown(const hir::Module &module, const std::string &wanted) {
    std::set<std::string> close;
    for (const auto &function : module.functions()) {
        if (!isShown(*function))
            continue;
        std::string name = withoutTypeArguments(sourceName(*function));
        std::string member = name.substr(name.rfind('.') + 1); // `speak` of `Dog.speak`
        if (editDistance(name, wanted) <= 2 || editDistance(member, wanted) <= 2 ||
            name.find(wanted) != std::string::npos)
            close.insert(name);
    }
    std::fprintf(stderr, "saqut: the program has no function '%s'", wanted.c_str());
    const char *separator = "; similar names: ";
    int listed = 0;
    for (const std::string &name : close) {
        if (++listed > 5)
            break;
        std::fprintf(stderr, "%s%s", separator, name.c_str());
        separator = ", ";
    }
    std::fprintf(stderr, " (a generic function has code only for the types it is called with)\n");
}

// `--why`: the same optimization, and what LLVM said during it.
int explain(const hir::Module &module, const backend::JitOptions &options, const WhyScope &scope) {
    std::string error;
    auto lowered = lowerChecked(module, error, false, false, true);
    std::vector<backend::Remark> remarks;
    if (!lowered || !backend::collectRemarks(*lowered, options, remarks, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    printWhy(remarks, scope, publicSourceNames(module));
    return 0;
}

} // namespace

int irCommand(const char *path, const backend::JitOptions &options, const char *function,
              bool assembly, bool why) {
    std::unique_ptr<hir::Module> module;
    std::vector<std::string> files;
    if (int code = sqtCompile(path, module, &files, CheckerWarnings::Hidden, options.debugger))
        return code;
    applyRcOpt(*module, options);
    std::vector<std::string> names =
        function ? functionsCalled(*module, function) : functionsOfEntryFile(*module);
    if (function && names.empty()) {
        reportUnknown(*module, function);
        return 1;
    }
    std::string error, text;
    if (why) {
        std::set<std::string> wanted;
        if (function)
            wanted.insert(names.begin(), names.end());
        return explain(*module, options, {files, wanted});
    }
    auto lowered = lowerChecked(*module, error, options.debugger);
    // mutation 470: `--asm` is ignored
    if (!lowered || !backend::emitListing(*lowered, options, assembly && compilerMutation() != 470,
                                          names, text, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    std::fputs(text.c_str(), stdout);
    return 0;
}

} // namespace saqut::driver
