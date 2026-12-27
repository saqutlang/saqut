// The two LLVM passes of `saqut lab` (DECISIONS.md K-179). Counters go in before optimization, so
// that a function inlined into its caller is still counted; time stamps go in after it, so that the
// optimizer works as usual.
#pragma once

namespace llvm {
class Module;
}

namespace saqut::lab {

struct Plan;

// Before optimization: every saQut function counts its entries in the thread's own array.
void addCounters(llvm::Module &module, const Plan &plan);

// After optimization: enter and leave calls around the functions that are left and around the
// runtime operations.
void addTimers(llvm::Module &module, const Plan &plan);

} // namespace saqut::lab
