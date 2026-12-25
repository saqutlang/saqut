// LightIR -> LLVM IR translation.
#pragma once

#include "lightir/IR.h"

#include <memory>
#include <string>

namespace llvm {
class LLVMContext;
class Module;
} // namespace llvm

namespace saqut::backend {

struct TargetAttrs {
    std::string triple;     // e.g. "x86_64-unknown-linux-gnu"
    std::string dataLayout; // the module's DataLayout (required for atomic alignment and DWARF struct offsets)
    std::string cpu;        // e.g. "znver4", "neoverse-n1"
    std::string features;   // e.g. "+avx2,+fma,..."
    std::string tune;       // the processor to schedule for, if not `cpu` (`--cpu`)
    bool optimized = true;  // the "optimized" flag in DWARF
};

// Translates a LightIR module into an LLVM module inside the given context.
// It does not optimize; that is Jit's job.
std::unique_ptr<llvm::Module> lowerToLLVM(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target);

} // namespace saqut::backend
