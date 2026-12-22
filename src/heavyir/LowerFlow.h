// The blocks of the function being lowered: splitting, panic branches, source locations and the
// values that have to survive a split.
#pragma once

#include "heavyir/LowerLiterals.h"
#include "runtime/rt.h"
#include <memory>
#include <vector>

namespace saqut::hir::lowering {

class BlockFlow {
  public:
    struct FunctionState {
        L::Function *lf = nullptr;
        std::vector<L::BasicBlock *> order; // hot blocks (text order)
        std::vector<L::BasicBlock *> cold;  // panic blocks (at the end)
        size_t pos = 0;                     // the current segment within order
        std::string base;                   // name of the current HeavyIR block
        unsigned segN = 0, carryN = 0, coldN = 0;
    };

    BlockFlow(const LowerContext &context, LiteralPool &literals,
              const RuntimeDeclarations &runtime)
        : opts_(context.options), b_(context.builder), lt_(context.types), literals_(literals),
          runtime_(runtime) {}

    void beginFunction(L::Function *lf);
    void endFunction();
    FunctionState &current() { return c_; }
    L::BasicBlock *newSeg(const std::string &suffix);
    void enter(L::BasicBlock *bb);
    // the source location of the instructions built from now on (and of their panics)
    void setLocation(SrcLoc location) {
        loc_ = location;
        applyLoc();
    }
    // Move a LightIR value that must survive a split into a $variable (mem2reg removes it).
    L::Value *carry(L::Value *v);
    // If `fail` is true, panic: br fail ? panic : continue (!unlikely). Moves on to the
    // continuation block.
    void check(L::Value *fail, rt::PanicCode code);
    // If `cond` is true run the `then` body, then continue (e.g. a drop call, growth)
    template <typename F>
    void when(L::Value *cond, const char *tag, F then, L::BranchHint h = L::BranchHint::None) {
        auto *tb = newSeg(tag);
        c_.pos++; // tb is current now; the continuation block comes after it
        auto *cont = newSeg("");
        c_.pos--;
        b_.condBr(cond, tb, cont, h);
        enter(tb);
        then();
        b_.br(cont);
        enter(cont);
    }

  private:
    void applyLoc();

    const LowerOptions &opts_;
    L::Builder &b_;
    L::TypeContext &lt_;
    LiteralPool &literals_;
    const RuntimeDeclarations &runtime_;
    FunctionState c_;
    SrcLoc loc_;
};

} // namespace saqut::hir::lowering
