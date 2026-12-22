// AOT: HeavyIR module -> object file -> executable linked with the runtime.
#include "driver/HirDriver.h"

#include "driver/HirSource.h"
#include "lightir/Builder.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sys/wait.h>
#include <unistd.h>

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
    auto *init = module.addFunction("rt_aot_init", types.voidTy(), {types.i32(), types.ptr()},
                                    lir::Linkage::Extern);
    auto *finish =
        module.addFunction("rt_aot_finish", types.i32(), {types.i64()}, lir::Linkage::Extern);
    auto *run = module.addFunction("rt_aot_run", types.i64(), {}, lir::Linkage::Extern);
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

// link: c++ -fuse-ld=lld -B<llvm/bin> <obj> libsaqutrt.a -o <out>
// The lld of the LLVM we build is mandatory: the system ld (e.g. Ubuntu 2.42) merges .debug_str
// from the end and makes .debug_str_offsets entries point into the middle of other strings
// (llvm-dwarfdump --verify rejects it).
int linkExecutable(const std::string &object, const std::string &out) {
    auto removeObject = [&] {
        if (!std::getenv("SAQUT_KEEP_OBJ"))
            std::remove(object.c_str());
    };
    std::string lldPath = std::string(SAQUT_LLD_DIR) + "/ld.lld";
    if (!std::filesystem::exists(lldPath)) {
        std::fprintf(stderr,
                     "saqut: lld not found: %s (docs/BUILD.md: must be built with LLVM lld); no "
                     "fallback to the system ld\n",
                     lldPath.c_str());
        removeObject();
        return 1;
    }
    std::string lldDir = std::string("-B") + SAQUT_LLD_DIR;
    pid_t child = fork();
    if (child == 0) {
        const char *argv[] = {"c++",        "-fuse-ld=lld", lldDir.c_str(), object.c_str(),
                              SAQUT_RT_LIB, "-o",           out.c_str(),    nullptr};
        execvp("c++", const_cast<char *const *>(argv));
        _exit(127);
    }
    int status = 0;
    waitpid(child, &status, 0);
    removeObject();
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::fprintf(stderr, "saqut: linking failed (c++ + lld)\n");
        return 1;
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
    std::string object = out + ".o";
    if (!backend::emitObject(*lowered, options, object, error)) {
        std::fprintf(stderr, "saqut: %s\n", error.c_str());
        return 1;
    }
    return linkExecutable(object, out);
}

} // namespace saqut::driver
