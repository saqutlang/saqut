// AOT: HeavyIR module -> object file -> executable linked with the runtime.
#include "driver/HirDriver.h"

#include "driver/HirSource.h"
#include "driver/OutputFile.h"
#include "heavyir/RuntimeDeclarations.h"
#include "lightir/Builder.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifndef SAQUT_RT_LIB
#define SAQUT_RT_LIB "libsaqutrt.a"
#endif

namespace saqut::driver {

namespace {

// C entry point: int main() { rt_aot_init(); r = saqut_main(); return rt_aot_finish(r); }
void addEntryBridge(lir::Module &module, const backend::JitOptions &options) {
    auto &types = module.types;
    auto *userMain = module.getFunction("main");
    userMain->name = "saqut_main"; // linkage name; the visible name stays "main"
    if (options.debugger && userMain->dbgName.empty())
        userMain->dbgName = "main";
    auto *init = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_init);
    auto *finish = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_finish);
    auto *run = hir::declareRuntimeFunction(module, hir::RuntimeId::rt_aot_run);
    lir::Builder builder(module);
    // saqut_entry(): the program on the runtime's own stack (rt_aot_run switches to it)
    auto *entry = module.addFunction("saqut_entry", types.i64(), {});
    builder.setInsertPoint(entry->addBlock("entry"));
    lir::Value *result = builder.i64(0);
    if (userMain->retType->isVoid())
        builder.call(userMain, {});
    else
        result = builder.call(userMain, {});
    builder.ret(result);
    auto *main = module.addFunction("main", types.i32(), {types.i32(), types.ptr()});
    builder.setInsertPoint(main->addBlock("entry"));
    builder.call(init, {main->arg(0), main->arg(1)});
    builder.ret(builder.call(finish, {builder.call(run, {})}));
}

bool checkTools(const std::string &linker) {
    std::error_code ignored;
    if (!std::filesystem::exists(linker, ignored)) {
        std::fprintf(stderr,
                     "saqut: linker not found: %s (the lld of the LLVM saqut was built with; the "
                     "system ld is not used)\n",
                     linker.c_str());
        return false;
    }
    if (!std::filesystem::exists(SAQUT_RT_LIB, ignored)) {
        std::fprintf(stderr, "saqut: runtime library not found: %s\n", SAQUT_RT_LIB);
        return false;
    }
    return true;
}

// link: c++ -fuse-ld=lld -B<llvm/bin> <obj> libsaqutrt.a -o <out>
// The lld of the LLVM we build is mandatory: the system ld (e.g. Ubuntu 2.42) merges .debug_str
// from the end and makes .debug_str_offsets entries point into the middle of other strings
// (llvm-dwarfdump --verify rejects it).
bool linkExecutable(const std::string &object, const std::string &out) {
    std::string lldDir = std::string("-B") + SAQUT_LLD_DIR;
    std::vector<const char *> arguments = {
        "c++", "-fuse-ld=lld", lldDir.c_str(), object.c_str(), SAQUT_RT_LIB, "-o", out.c_str()};
    // the runtime library of a sanitizer build needs its sanitizer
#ifdef SAQUT_ASAN_BUILD
    arguments.push_back("-fsanitize=address");
#endif
#ifdef SAQUT_TSAN_BUILD
    arguments.push_back("-fsanitize=thread");
#endif
    arguments.push_back(nullptr);
    pid_t child = fork();
    if (child == 0) {
        execvp("c++", const_cast<char *const *>(arguments.data()));
        std::fprintf(stderr,
                     "saqut: cannot run the C++ compiler `c++`, which links the program: %s\n",
                     std::strerror(errno));
        _exit(127);
    }
    int status = 0;
    if (child < 0 || waitpid(child, &status, 0) != child || !WIFEXITED(status) ||
        WEXITSTATUS(status) != 0) {
        std::fprintf(stderr, "saqut: linking failed (c++ with lld)\n");
        return false;
    }
    return true;
}

// Object and executable are made in a private directory; only a finished executable is renamed to
// `out`, so a failure leaves whatever was there.
int writeExecutable(const lir::Module &module, const backend::JitOptions &options,
                    const std::string &out) {
    if (!checkTools(std::string(SAQUT_LLD_DIR) + "/ld.lld"))
        return 1;
    BuildDirectory directory;
    if (!directory.create(out))
        return 2;
    std::string object = directory.file("program.o"), error;
    // mutation 461: the output is written in place
    std::string linked = compilerMutation() == 461 ? out : directory.file("program");
    if (!backend::emitObject(module, options, object, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    std::error_code failed;
    if (std::getenv("SAQUT_KEEP_OBJ"))
        std::filesystem::copy_file(object, out + ".o",
                                   std::filesystem::copy_options::overwrite_existing, failed);
    if (!linkExecutable(object, linked))
        return 1;
    if (std::rename(linked.c_str(), out.c_str()) != 0) {
        std::fprintf(stderr, "saqut: cannot write '%s': %s\n", out.c_str(), std::strerror(errno));
        return 2;
    }
    return 0;
}

} // namespace

int buildModule(const hir::Module &module, const backend::JitOptions &options,
                const std::string &out) {
    if (!checkEntryPoint(module))
        return 1;
    std::string error;
    auto lowered = lowerChecked(module, error, options.debugger);
    if (!lowered) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    addEntryBridge(*lowered, options);
    if (auto errors = lir::verify(*lowered); !errors.empty()) {
        std::fprintf(stderr, "saqut: entry bridge: %s\n", errors[0].c_str());
        return 1;
    }
    return writeExecutable(*lowered, options, out);
}

} // namespace saqut::driver
