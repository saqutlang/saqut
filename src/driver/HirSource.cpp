// Loading and lowering for every driver (driver/HirSource.h).
#include "driver/HirSource.h"

#include "heavyir/Lower.h"
#include "heavyir/Parser.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace saqut::driver {

bool readFile(const std::string &path, std::string &out) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return false;
    std::stringstream buffer;
    buffer << input.rdbuf();
    out = buffer.str();
    return true;
}

std::unique_ptr<hir::Module> loadHir(const std::string &path, std::string &error,
                                     std::vector<std::string> *allErrors) {
    std::string text;
    if (!readFile(path, text)) {
        error = path + ": could not be read";
        return nullptr;
    }
    hir::ParseOptions options;
    options.moduleName = std::filesystem::path(path).filename().string();
    std::string parseError;
    auto module = hir::parse(text, options, parseError);
    if (!module) {
        error = path + ":" + parseError;
        return nullptr;
    }
    auto errors = hir::verify(*module);
    if (!errors.empty()) {
        error = path + ":" + errors[0];
        if (allErrors)
            for (auto &one : errors)
                allErrors->push_back(path + ":" + one);
        return nullptr;
    }
    return module;
}

std::unique_ptr<lir::Module> lowerChecked(const hir::Module &module, std::string &error, bool debug,
                                          bool profile, bool linesForRemarks,
                                          bool markCounters) {
    hir::LowerOptions options;
    options.debug = debug;
    options.profile = profile;
    options.linesForRemarks = linesForRemarks;
    options.markCounters = markCounters;
    auto lowered = hir::lower(module, options);
    auto errors = lir::verify(*lowered);
    if (!errors.empty()) {
        error = "lowering error (LightIR failed verification): " + errors[0];
        return nullptr;
    }
    return lowered;
}

bool checkEntryPoint(const hir::Module &module) {
    auto *entry = module.getFunction("main");
    if (entry && !entry->isExtern && entry->params.empty() &&
        (entry->retType->isVoid() || (entry->retType->isInt() && entry->retType->bits == 64)))
        return true;
    std::fprintf(stderr, "saqut: no @main definition (expected: func i64 @main() or func void "
                         "@main())\n");
    return false;
}

} // namespace saqut::driver
