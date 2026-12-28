// The libraries of the `extern` blocks, loaded before `main` (DECISIONS.md K-164, K-170). The
// program hands over one block after the other; a candidate is taken only when it has every
// function of its block. All that is missing is reported at once and the program does not start.
// The current directory is never searched.
#include "runtime/foreign_library.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/foreign_stack.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <dlfcn.h>
#include <link.h>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace saqut::rt {

namespace {

struct SearchFolders {
    bool given = false;
    std::string program, compiler;
};

struct Block {
    std::vector<std::string> names, symbols;
    std::string location;
};

// Filled and read only before `main`, on one thread.
struct Outcome {
    std::vector<void *> addresses;
    std::string failure; // empty: loaded
    std::vector<std::string> symbols;
};

struct Loader {
    std::map<std::string, Outcome> optional; // of the `load()`ed blocks, by their place
    SearchFolders folders;
    Block block;
    std::vector<void *> addresses; // of the block opened last, in the order of its symbols
    std::string failures;
    bool libraryAbsent = false; // of a failed block: no place had the library at all
};

// what the last `load()` of this OS thread found wrong; read right after it
thread_local std::string tFailure;

// Where the functions of a loaded `optional` block are, by the number of the block. A call of one
// may come from any thread while another loads it, so a block is published at once, when every
// address is written: a reader sees all of it or nothing. The array is made before `main`.
using Published = std::atomic<const std::vector<void *> *>;
Published *published = nullptr;

std::mutex &optionalLock() {
    static std::mutex *lock = new std::mutex();
    return *lock;
}

Loader &loader() {
    static Loader *instance = new Loader();
    return *instance;
}

std::string executableFolder() {
    char path[4096];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path);
    if (length <= 0 || static_cast<size_t>(length) == sizeof path)
        return "";
    std::string binary(path, static_cast<size_t>(length));
    return binary.substr(0, binary.rfind('/'));
}

// One place to try; `file` empty: the system's own search for `name`.
struct Candidate {
    std::string name, file;
};

std::vector<Candidate> candidatesOf(const std::string &name) {
    if (name.find('/') != std::string::npos)
        return {{name, name}};
    std::vector<Candidate> list{{name, ""}};
    const SearchFolders &folders = loader().folders;
    std::string program = folders.given ? folders.program : executableFolder();
    // mutation 1074: the program's `lib` folder is not searched
    if (!program.empty()) {
        list.push_back({name, program + "/" + name});
        if (compilerMutation() != 1074)
            list.push_back({name, program + "/lib/" + name});
    }
    if (!folders.compiler.empty())
        list.push_back({name, folders.compiler + "/" + name});
    return list;
}

struct Opening {
    const Candidate *candidate;
    void *handle = nullptr;
    std::string reason;
    std::vector<void *> addresses;
};

// Runs on the big stack: a library's constructors are C code like any other.
void openThere(void *raw) {
    auto &opening = *static_cast<Opening *>(raw);
    const Candidate &candidate = *opening.candidate;
    const std::string &path = candidate.file.empty() ? candidate.name : candidate.file;
    struct stat found{};
    if (!candidate.file.empty() && stat(path.c_str(), &found) != 0) {
        opening.reason = "no such file";
        return;
    }
    opening.handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (opening.handle == nullptr) {
        const char *error = dlerror();
        opening.reason = error ? error : "cannot be loaded";
        return;
    }
    // a relative LD_LIBRARY_PATH entry would let the current directory in
    link_map *map = nullptr;
    if (candidate.file.empty() && dlinfo(opening.handle, RTLD_DI_LINKMAP, &map) == 0 &&
        map->l_name[0] != '/' && map->l_name[0] != '\0') {
        opening.reason = "found only in a relative folder of LD_LIBRARY_PATH (" +
                         std::string(map->l_name) + "), which is never searched";
        dlclose(opening.handle);
        opening.handle = nullptr;
        return;
    }
    std::string missing;
    for (const std::string &symbol : loader().block.symbols) {
        void *address = dlsym(opening.handle, symbol.c_str());
        if (address == nullptr)
            missing += (missing.empty() ? "" : ", ") + symbol;
        opening.addresses.push_back(address);
    }
    // mutation 1073: a candidate that lacks functions is taken all the same
    if (!missing.empty() && compilerMutation() != 1073) {
        opening.reason = "lacks: " + missing;
        dlclose(opening.handle);
        opening.handle = nullptr;
    }
}

std::string describe(const Candidate &candidate) {
    return candidate.file.empty() ? candidate.name + " (system)" : candidate.file;
}

void openBlock() {
    Loader &state = loader();
    std::string tried;
    bool found = false; // a library that only lacks functions
    for (const std::string &name : state.block.names)
        for (const Candidate &candidate : candidatesOf(name)) {
            Opening opening{&candidate, nullptr, "", {}};
            runOnForeignStack(openThere, &opening);
            if (opening.handle != nullptr) {
                state.addresses = std::move(opening.addresses);
                return;
            }
            found = found || opening.reason.rfind("lacks: ", 0) == 0;
            tried += "\n    " + describe(candidate) + ": " + opening.reason;
        }
    state.libraryAbsent = state.libraryAbsent || !found;
    state.addresses.assign(state.block.symbols.size(), nullptr);
    std::string names;
    for (const std::string &name : state.block.names)
        names += (names.empty() ? "\"" : ", \"") + name + "\"";
    state.failures += "\n  extern " + names + " at " + state.block.location + ", tried:" + tried;
}

} // namespace

void setForeignSearchFolders(std::string programFolder, std::string compilerFolder) {
    loader().folders = {true, std::move(programFolder), std::move(compilerFolder)};
}

bool foreignOptionalSymbols(const char *const *names, void **addresses, size_t count) {
    std::lock_guard<std::mutex> lock(optionalLock());
    for (const auto &[location, outcome] : loader().optional) {
        size_t found = 0;
        for (; outcome.failure.empty() && found < count; ++found) {
            auto at = std::find(outcome.symbols.begin(), outcome.symbols.end(), names[found]);
            if (at == outcome.symbols.end())
                break;
            addresses[found] = outcome.addresses[static_cast<size_t>(at - outcome.symbols.begin())];
        }
        if (found == count)
            return true;
    }
    return false;
}

extern "C" {

using namespace saqut::rt;

void rt_foreign_library(void *names, void *location) {
    Block &block = loader().block;
    block = {};
    block.location = stringText(location);
    std::string_view rest = stringBytes(names);
    while (!rest.empty()) {
        size_t end = rest.find('\n');
        block.names.emplace_back(rest.substr(0, end));
        rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    }
}

void rt_foreign_symbol(void *name) { loader().block.symbols.emplace_back(stringText(name)); }

void rt_foreign_open() { openBlock(); }

// `load()` of an `extern optional` block. The lock is held from here to `rt_foreign_opened`: the
// block is described and opened through shared state, and the calls between them neither yield nor
// run saQut code.
void rt_foreign_begin_optional() { optionalLock().lock(); }

// The first answer is kept, loaded or not, so a second `load()` gives the same one.
void rt_foreign_open_optional(int32_t block) {
    Loader &state = loader();
    auto found = state.optional.find(state.block.location);
    if (found == state.optional.end()) {
        state.failures.clear();
        openBlock();
        found =
            state.optional
                .emplace(state.block.location,
                         Outcome{state.addresses, state.failures, state.block.symbols})
                .first;
    }
    state.failures = found->second.failure;
    if (state.failures.empty())
        published[block].store(&found->second.addresses, std::memory_order_release);
}

void rt_foreign_optional_blocks(int32_t count) { published = new Published[count](); }

// 0 while the block is not loaded.
int64_t rt_foreign_optional_address(int32_t block, int32_t symbol) {
    const std::vector<void *> *addresses = published[block].load(std::memory_order_acquire);
    return addresses == nullptr
               ? 0
               : reinterpret_cast<int64_t>((*addresses)[static_cast<size_t>(symbol)]);
}

int64_t rt_foreign_opened() {
    bool loaded = loader().failures.empty();
    tFailure = loader().failures;
    loader().failures.clear();
    optionalLock().unlock();
    return loaded;
}

void *rt_foreign_failure() { return makeString(("cannot load the C library:" + tFailure).c_str()); }

int64_t rt_foreign_address(int32_t index) {
    return reinterpret_cast<int64_t>(loader().addresses[static_cast<size_t>(index)]);
}

// Before `main` of a program with `extern` blocks runs anything (K-172).
void rt_foreign_reserve_main() {
    Scheduler &scheduler = *currentIsolate()->scheduler;
    std::lock_guard<std::mutex> lock(scheduler.lock);
    scheduler.reserveMain = true;
}

void rt_foreign_loaded() {
    std::string &failures = loader().failures;
    if (failures.empty())
        return;
    std::fflush(stdout);
    std::fprintf(stderr, "saqut: the program cannot start, a C %s it needs is missing:%s\n",
                 loader().libraryAbsent ? "library" : "function", failures.c_str());
    std::fflush(stderr);
    endProcess(1);
}

} // extern "C"
} // namespace saqut::rt
