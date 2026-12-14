// LightIR -> LLVM IR çevirisi.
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
    std::string triple;     // ör. "x86_64-unknown-linux-gnu"
    std::string dataLayout; // modülün DataLayout'u (atomic hizalama, DWARF struct ofsetleri için şart)
    std::string cpu;        // ör. "znver4", "neoverse-n1"
    std::string features;   // ör. "+avx2,+fma,..."
    bool optimized = true;  // DWARF'ta "optimized" bayrağı
};

// LightIR modülünü verilen context içinde bir LLVM modülüne çevirir.
// Optimizasyon yapmaz; o iş Jit'in.
std::unique_ptr<llvm::Module> lowerToLLVM(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target);

} // namespace saqut::backend
