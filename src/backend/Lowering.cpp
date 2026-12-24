// The translation of a module: owns the parts and runs them in order.
#include "backend/Lowering.h"

#include "backend/LoweringDebug.h"
#include "backend/LoweringDeclarations.h"
#include "backend/LoweringFunction.h"
#include "backend/LoweringGlobals.h"
#include "support/CompilerMutation.h"

#include <llvm/TargetParser/Triple.h>

namespace saqut::backend {

namespace lowering {

namespace {

class ModuleLowering {
  public:
    ModuleLowering(const lir::Module &m, llvm::LLVMContext &ctx, const TargetAttrs &target)
        : src_(m), target_(target), out_(std::make_unique<llvm::Module>(m.name, ctx)), b_(ctx),
          types_(ctx), context_{ctx, *out_, b_, types_, maps_}, values_(context_) {
        if (!target.triple.empty())
            out_->setTargetTriple(llvm::Triple(target.triple));
        if (!target.dataLayout.empty())
            out_->setDataLayout(target.dataLayout);
    }

    std::unique_ptr<llvm::Module> run() {
        std::unique_ptr<DebugInfo> debug;
        if (!src_.files.empty())
            debug = std::make_unique<DebugInfo>(context_, src_, target_);
        // mutation 920: the line information brings frame pointers and unwind tables with it
        bool quiet = src_.linesForRemarks && compilerMutation() != 920;
        FunctionDeclarer declarer(context_, target_, debug != nullptr && !quiet);
        for (auto &f : src_.functions())
            declarer.declare(*f);
        GlobalLowering globals(context_, values_);
        for (auto &g : src_.globals())
            globals.declareGlobal(*g);
        for (auto &g : src_.globals())
            globals.initGlobal(*g);
        FunctionBodyLowering bodies(context_, values_, debug.get());
        for (auto &f : src_.functions())
            if (!f->isDeclaration())
                bodies.define(*f);
        if (debug)
            debug->finalize();
        return std::move(out_);
    }

  private:
    const lir::Module &src_;
    const TargetAttrs &target_;
    std::unique_ptr<llvm::Module> out_;
    llvm::IRBuilder<> b_;
    TypeMapper types_;
    ValueMaps maps_;
    LoweringContext context_;
    ValueLowering values_;
};

} // namespace

} // namespace lowering

std::unique_ptr<llvm::Module> lowerToLLVM(const lir::Module &m, llvm::LLVMContext &ctx,
                                          const TargetAttrs &target) {
    return lowering::ModuleLowering(m, ctx, target).run();
}

} // namespace saqut::backend
