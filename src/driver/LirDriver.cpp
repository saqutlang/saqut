// .lir files: the host functions they may declare, loading, running and formatting.
#include "driver/LirDriver.h"

#include "lightir/Builder.h"
#include "lightir/Parser.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace saqut::driver {

namespace {

// Host functions that .lir code may use (declared with declare)
void hostPrintInteger(int64_t v) { std::printf("%lld\n", (long long)v); }
void hostPrintDouble(double v) { std::printf("%.17g\n", v); }
void hostPrintDecimal(lir::i128 v) { std::printf("%s\n", lir::formatDecimal(v).c_str()); }
void hostPrintString(const char *p, int64_t n) { std::fwrite(p, 1, (size_t)n, stdout); }

bool readFile(const char *path, std::string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::stringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// A verified module, or null after reporting why.
std::unique_ptr<lir::Module> loadLir(const char *path, bool debugLines) {
    std::string text, error;
    if (!readFile(path, text)) {
        std::fprintf(stderr, "saqut: %s could not be read\n", path);
        return nullptr;
    }
    lir::ParseOptions options;
    std::string base = path;
    if (auto slash = base.find_last_of('/'); slash != std::string::npos)
        base = base.substr(slash + 1);
    options.moduleName = base;
    options.lirLinesAsDebug = debugLines;
    options.filePath = path;
    auto module = lir::parse(text, options, error);
    if (!module) {
        std::fprintf(stderr, "%s:%s\n", path, error.c_str());
        return nullptr;
    }
    if (auto errors = lir::verify(*module); !errors.empty()) {
        for (auto &one : errors)
            std::fprintf(stderr, "%s:%s\n", path, one.c_str());
        return nullptr;
    }
    return module;
}

// The JIT with the host functions and the module; null after reporting why.
void *compileMain(const lir::Module &module, const backend::JitOptions &options,
                  std::unique_ptr<backend::Jit> &jit) {
    std::string error;
    jit = backend::Jit::create(options, error);
    bool ok = jit && jit->defineHost("host_print_i64", (void *)&hostPrintInteger, error) &&
              jit->defineHost("host_print_f64", (void *)&hostPrintDouble, error) &&
              jit->defineHost("host_print_dec", (void *)&hostPrintDecimal, error) &&
              jit->defineHost("host_print_str", (void *)&hostPrintString, error) &&
              jit->add(module, error);
    void *entry = ok ? jit->lookup("main", error) : nullptr;
    if (!entry)
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
    return entry;
}

// Calls @main by its return type. False for a type that cannot be shown.
bool callMain(void *entry, const lir::Type &type, int &code, std::string &shown) {
    if (type.isVoid()) {
        reinterpret_cast<void (*)()>(entry)();
    } else if (type.isInt() && type.bits <= 64) {
        int64_t result = type.bits <= 32 ? reinterpret_cast<int32_t (*)()>(entry)()
                                         : reinterpret_cast<int64_t (*)()>(entry)();
        code = (int)result;
        shown = std::to_string(result);
    } else if (type.isDec()) {
        shown = lir::formatDecimal(reinterpret_cast<lir::i128 (*)()>(entry)());
    } else if (type.isFloat() && type.bits == 64) {
        shown = std::to_string(reinterpret_cast<double (*)()>(entry)());
    } else {
        std::fprintf(stderr, "saqut: @main return type is not supported: %s\n", type.str().c_str());
        return false;
    }
    return true;
}

} // namespace

int lirRun(const char *path, const backend::JitOptions &options, bool dumpLIR, bool timing) {
    auto begin = std::chrono::steady_clock::now();
    auto module = loadLir(path, options.debugger);
    if (!module)
        return 1;
    if (dumpLIR)
        std::fputs(lir::print(*module).c_str(), stdout);
    lir::Function *main = module->getFunction("main");
    if (!main || main->isDeclaration() || !main->args.empty()) {
        std::fprintf(stderr, "saqut: %s has no parameterless @main definition\n", path);
        return 1;
    }
    std::unique_ptr<backend::Jit> jit;
    void *entry = compileMain(*module, options, jit);
    if (!entry)
        return 1;
    auto compiled = std::chrono::steady_clock::now();
    int code = 0;
    std::string shown;
    if (!callMain(entry, *main->retType, code, shown))
        return 1;
    auto finished = std::chrono::steady_clock::now();
    std::fflush(stdout);
    if (timing) {
        auto milliseconds = [](auto from, auto to) {
            return std::chrono::duration<double, std::milli>(to - from).count();
        };
        std::fprintf(stderr, "[saqut] parse+compile: %.1f ms, run: %.1f ms%s%s\n",
                     milliseconds(begin, compiled), milliseconds(compiled, finished),
                     shown.empty() ? "" : ", @main = ", shown.c_str());
    }
    return code;
}

int lirFmt(const char *path) {
    auto module = loadLir(path, false);
    if (!module)
        return 1;
    std::fputs(lir::print(*module).c_str(), stdout);
    return 0;
}

} // namespace saqut::driver
