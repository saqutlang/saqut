// An engine that aggressively optimizes LightIR modules for the host CPU and JITs them.
// Philosophy: compilation may be slow, the generated code must be the fastest.
#pragma once

#include "backend/Remarks.h"
#include "lightir/IR.h"

#include <functional>
#include <map>

#include <memory>
#include <string>
#include <vector>

namespace saqut::lab {
struct Plan;
}

namespace saqut::backend {

class PassTimes;
struct CpuTarget;

struct JitOptions {
    unsigned optLevel = 3;  // 0..3 (LLVM pass pipeline)
    bool dumpLLVM = false;  // write the optimized LLVM IR to stderr
    bool dumpCycles = false; // write the cycle analysis (one `may_cycle <type>: yes|no` line per heap type) to stderr
    bool dumpHirOptimized = false; // print the HeavyIR after rc-opt (--dump-hir-opt)
    bool debugger = false;  // register the JIT code with gdb/lldb (together with DWARF)
    bool rcOpt = true;      // HeavyIR rc-opt pass (only -O1 and above; --no-rc-opt turns it off)
    bool asan = false;      // instrument the JIT code with AddressSanitizer (needs an ASan build of saqut)
    bool tsan = false;      // the same with ThreadSanitizer (needs a TSan build of saqut)
    // AOT only, `bench --profile` (K-146): line information and frame pointers, and the program
    // samples itself into this file. Empty: not profiled.
    std::string profileOutput;
    // AOT only, `saqut lab` (K-179): what to count and time. Null: not measured.
    std::shared_ptr<const lab::Plan> lab;
    // `run --perf`: write /tmp/perf-<pid>.map, with these names for the symbols (backend/PerfMap.h).
    bool perfMap = false;
    std::map<std::string, std::string> perfNames;
    // AOT and listings only, `--cpu` (backend/CpuTarget.h). Null: this computer's processor.
    const CpuTarget *cpu = nullptr;
    // `run`, JIT only: LLVM's remarks about the module, given once it is optimized and before it
    // runs (driver/LoopNotes.h). Empty: none are collected.
    std::function<void(const std::vector<Remark> &)> onRemarks;
    // `build --trace`: time the optimization passes into this (backend/PassTimes.h).
    PassTimes *passTimes = nullptr;
};

class Jit {
public:
    // Returns nullptr on failure; the message is written to `error`.
    static std::unique_ptr<Jit> create(const JitOptions &opts, std::string &error);
    ~Jit();

    // Expose a host (C++) function/data to the JIT code by name: the foundation of FFI/call_host.
    // On the LightIR side it is called through a `Linkage::Extern` declare.
    bool defineHost(const std::string &name, void *addr, std::string &error);

    // Translate the module, optimize it and add it to the JIT. false + error on failure.
    bool add(const lir::Module &m, std::string &error);

    // Address of a compiled function (machine code is generated at the first lookup).
    void *lookup(const std::string &name, std::string &error);

    template <typename Fn> Fn get(const std::string &name, std::string &error) {
        return reinterpret_cast<Fn>(lookup(name, error));
    }

    const std::string &hostCPU() const;
    const std::string &hostTriple() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    Jit();
};

// AOT: optimize the LightIR module for the host and write it as an ELF object file
// (DWARF included, if the module has debug information). Linking is the driver's job.
bool emitObject(const lir::Module &m, const JitOptions &opts, const std::string &path, std::string &error);

// The same module as text for a reader: the optimized LLVM IR of the functions `names`, or their
// assembly. The names must be functions the module defines.
bool emitListing(const lir::Module &m, const JitOptions &opts, bool assembly,
                 const std::vector<std::string> &names, std::string &out, std::string &error);

// `ir --why`: optimize as for emitListing and collect what LLVM says about it (backend/Remarks.h).
bool collectRemarks(const lir::Module &m, const JitOptions &opts, std::vector<Remark> &remarks,
                    std::string &error);

} // namespace saqut::backend
