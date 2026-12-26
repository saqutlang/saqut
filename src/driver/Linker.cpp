// `ld.lld` is run directly (no C++ compiler on the machine): start files and static libraries come
// from the kit of the installation, only libc, libm and the dynamic loader from the system. The lld
// of the LLVM saqut was built with is mandatory: the system ld (e.g. Ubuntu 2.42) merges .debug_str
// from the end and makes .debug_str_offsets entries point into the middle of other strings.
// A sanitizer build links with `c++`, which knows where its sanitizer is.
#include "driver/Linker.h"

#include "driver/Installation.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <link.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#if defined(SAQUT_ASAN_BUILD) || defined(SAQUT_TSAN_BUILD)
#define SAQUT_LINK_WITH_COMPILER
#endif

namespace saqut::driver {

namespace {

const std::string &libraryOf(const Installation &installation, RuntimeKind kind) {
    if (kind == RuntimeKind::Profile)
        return installation.profileLibrary;
    return kind == RuntimeKind::Lab ? installation.labLibrary : installation.runtimeLibrary;
}

bool present(const std::string &path, const char *what) {
    std::error_code ignored;
    // mutation 501: a missing file of the installation is left to the linker
    if (std::filesystem::exists(path, ignored) || compilerMutation() == 501)
        return true;
    std::fprintf(stderr, "saqut: %s not found: %s (the installation of saqut is incomplete)\n",
                 what, path.c_str());
    return false;
}

// Our libraries first; what the user's LD_LIBRARY_PATH held stays, the system's libc may be there.
std::string beforeInherited(const std::string &libraryPath) {
    const char *inherited = std::getenv("LD_LIBRARY_PATH");
    return inherited && *inherited ? libraryPath + ":" + inherited : libraryPath;
}

// Runs `arguments` and waits; true if it ends with 0. `libraryPath` is for the child only.
bool runTool(const std::vector<std::string> &arguments, const std::string &libraryPath) {
    std::vector<char *> argv;
    for (const std::string &argument : arguments)
        argv.push_back(const_cast<char *>(argument.c_str()));
    argv.push_back(nullptr);
    pid_t child = fork();
    if (child == 0) {
        // mutation 502: the linker looks for its libraries in the system
        if (!libraryPath.empty() && compilerMutation() != 502)
            setenv("LD_LIBRARY_PATH", beforeInherited(libraryPath).c_str(), 1);
        execvp(argv[0], argv.data());
        std::fprintf(stderr, "saqut: cannot run `%s`, which links the program: %s\n", argv[0],
                     std::strerror(errno));
        _exit(127);
    }
    int status = 0;
    return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) &&
           WEXITSTATUS(status) == 0;
}

#ifndef SAQUT_LINK_WITH_COMPILER

constexpr const char *kDynamicLoader = "/lib64/ld-linux-x86-64.so.2"; // fixed by the x86-64 ABI
constexpr const char *kKitFiles[] = {"Scrt1.o",     "crti.o",   "crtbeginS.o",
                                     "libstdc++.a", "libgcc.a", "libgcc_eh.a",
                                     "crtendS.o",   "crtn.o",   "libc_nonshared.a"};

// The file of a shared library this process has loaded: distributions keep libc and libm in
// different directories, and the one the loader chose is certainly there.
std::string loadedLibrary(const char *name) {
    struct Search {
        const char *name;
        std::string path;
    } search{name, {}};
    dl_iterate_phdr(
        [](struct dl_phdr_info *info, size_t, void *data) {
            auto *wanted = static_cast<Search *>(data);
            std::filesystem::path path = info->dlpi_name;
            if (path.filename() != wanted->name)
                return 0;
            wanted->path = path.string();
            return 1;
        },
        &search);
    if (search.path.empty())
        std::fprintf(stderr, "saqut: cannot find the system's %s: saqut did not load it\n", name);
    return search.path;
}

bool linkWithLinker(const Installation &installation, const std::string &object,
                    const std::string &out, RuntimeKind kind) {
    bool profile = kind == RuntimeKind::Profile;
    // mutation 503: the path of libm is the one of this distribution
    std::string math =
        compilerMutation() == 503 ? "/nonexistent/libm.so.6" : loadedLibrary("libm.so.6");
    std::string library = loadedLibrary("libc.so.6");
    if (math.empty() || library.empty() || !present(kDynamicLoader, "the dynamic loader"))
        return false;
    // no --gc-sections: nothing refers to `.saqut_debug`, which a --debug build must keep
    auto kit = [&](const char *file) { return installation.kit + "/" + file; };
    std::vector<std::string> arguments = {installation.linker,
                                          "-pie",
                                          "--eh-frame-hdr",
                                          "--hash-style=gnu",
                                          "-z",
                                          "relro",
                                          "-z",
                                          "now",
                                          "-dynamic-linker",
                                          kDynamicLoader,
                                          "-o",
                                          out,
                                          kit("Scrt1.o"),
                                          kit("crti.o"),
                                          kit("crtbeginS.o"),
                                          object,
                                          libraryOf(installation, kind),
                                          kit("libstdc++.a"),
                                          math,
                                          kit("libgcc.a"),
                                          kit("libgcc_eh.a"),
                                          library,
                                          kit("libc_nonshared.a"),
                                          kDynamicLoader,
                                          kit("crtendS.o"),
                                          kit("crtn.o")};
    if (profile) // the sampler sees the threads and signal actions of the whole program (K-146)
        arguments.insert(arguments.end(), {"--wrap=pthread_create", "--wrap=sigaction"});
    return runTool(arguments, installation.libraryPath);
}

#else

bool linkWithCompiler(const Installation &installation, const std::string &object,
                      const std::string &out, RuntimeKind kind) {
    bool profile = kind == RuntimeKind::Profile;
    std::string lld = "-B" + std::filesystem::path(installation.linker).parent_path().string();
    std::vector<std::string> arguments = {"c++",
                                          "-fuse-ld=lld",
                                          lld,
                                          object,
                                          libraryOf(installation, kind),
                                          "-o",
                                          out};
    // --wrap reaches only what is linked in: with a shared libstdc++ the pthread_create of
    // std::thread (the workers) would pass the profiler by
    if (profile)
        arguments.insert(arguments.end(), {"-static-libstdc++", "-Wl,--wrap=pthread_create",
                                           "-Wl,--wrap=sigaction"});
    // the runtime library of a sanitizer build needs its sanitizer
#ifdef SAQUT_ASAN_BUILD
    arguments.push_back("-fsanitize=address");
#else
    arguments.push_back("-fsanitize=thread");
#endif
    return runTool(arguments, "");
}

#endif

} // namespace

bool checkLinkerFiles(RuntimeKind kind) {
    Installation installation = findInstallation();
    if (!present(installation.linker, "linker") ||
        !present(installation.runtimeLibrary, "runtime library") ||
        (kind != RuntimeKind::Plain &&
         !present(libraryOf(installation, kind),
                  kind == RuntimeKind::Lab ? "lab runtime library" : "profiling runtime library")))
        return false;
#ifndef SAQUT_LINK_WITH_COMPILER
    for (const char *file : kKitFiles)
        if (!present(installation.kit + "/" + file, "file of the linking kit"))
            return false;
#endif
    return true;
}

bool linkExecutable(const std::string &object, const std::string &out, RuntimeKind kind) {
    Installation installation = findInstallation();
#ifdef SAQUT_LINK_WITH_COMPILER
    bool linked = linkWithCompiler(installation, object, out, kind);
#else
    bool linked = linkWithLinker(installation, object, out, kind);
#endif
    if (!linked)
        std::fprintf(stderr, "saqut: linking failed (lld)\n");
    return linked;
}

} // namespace saqut::driver
