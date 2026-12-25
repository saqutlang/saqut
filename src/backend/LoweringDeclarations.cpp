#include "backend/LoweringDeclarations.h"

namespace saqut::backend::lowering {

using namespace saqut::lir;

void FunctionDeclarer::declare(const Function &f) {
    auto *ft = types_.fnTy(f.funcType());
    auto link = f.linkage == Linkage::Internal ? llvm::Function::InternalLinkage
                                               : llvm::Function::ExternalLinkage;
    auto *F = llvm::Function::Create(ft, link, f.name, out_);
    if (f.cc == CallConv::Fast)
        F->setCallingConv(llvm::CallingConv::Fast);

    addFunctionAttributes(f, F);
    addParameterAttributes(f, F);
    if (!f.isDeclaration())
        addDefinitionAttributes(f, F);
    for (size_t i = 0; i < f.args.size(); ++i) {
        if (!f.args[i]->name.empty())
            F->getArg(i)->setName(f.args[i]->name);
        maps_.values[f.args[i].get()] = F->getArg(i);
    }
    maps_.functions[&f] = F;
}

void FunctionDeclarer::addFunctionAttributes(const Function &f, llvm::Function *F) {
    // The language has no exceptions: do not generate unwind tables/landing pads
    F->addFnAttr(llvm::Attribute::NoUnwind);
    if (f.attrs & FnAttr::NoInline)
        F->addFnAttr(llvm::Attribute::NoInline);
    if (f.attrs & FnAttr::AlwaysInline)
        F->addFnAttr(llvm::Attribute::AlwaysInline);
    if (f.attrs & FnAttr::Cold)
        F->addFnAttr(llvm::Attribute::Cold);
    if (f.attrs & FnAttr::InlineHint)
        F->addFnAttr(llvm::Attribute::InlineHint);
    if (f.attrs & FnAttr::Hot)
        F->addFnAttr(llvm::Attribute::Hot);
    if (f.attrs & FnAttr::NoReturn)
        F->addFnAttr(llvm::Attribute::NoReturn);
    if (f.attrs & FnAttr::MinSize)
        F->addFnAttr(llvm::Attribute::MinSize);
    if (f.attrs & FnAttr::ReadNone)
        F->setDoesNotAccessMemory();
    else if (f.attrs & FnAttr::ReadOnly)
        F->setOnlyReadsMemory();
    if (f.attrs & FnAttr::Returns) {
        F->addFnAttr(llvm::Attribute::WillReturn);
        F->addFnAttr(llvm::Attribute::NoUnwind);
    }
}

void FunctionDeclarer::addParameterAttributes(const Function &f, llvm::Function *F) {
    for (size_t i = 0; i < f.paramAttrs.size(); ++i) {
        auto &p = f.paramAttrs[i];
        if (p.noAlias)
            F->addParamAttr(i, llvm::Attribute::NoAlias);
        if (p.nonNull)
            F->addParamAttr(i, llvm::Attribute::NonNull);
        if (p.readOnly)
            F->addParamAttr(i, llvm::Attribute::ReadOnly);
        if (p.noCapture)
            F->addParamAttr(i,
                            llvm::Attribute::getWithCaptureInfo(ctx_, llvm::CaptureInfo::none()));
        if (p.dereferenceable)
            F->addDereferenceableParamAttr(i, p.dereferenceable);
        if (p.align)
            F->addParamAttr(i, llvm::Attribute::getWithAlignment(ctx_, llvm::Align(p.align)));
    }
}

void FunctionDeclarer::addDefinitionAttributes(const Function &f, llvm::Function *F) {
    if (!target_.cpu.empty())
        F->addFnAttr("target-cpu", target_.cpu);
    if (!target_.features.empty())
        F->addFnAttr("target-features", target_.features);
    if (!target_.tune.empty())
        F->addFnAttr("tune-cpu", target_.tune);
    // keep the frame pointer if there is debug or a GC frame (for stack walk/backtrace)
    if (f.gcSlots || debug_)
        F->addFnAttr("frame-pointer", "all");
    // debug: an asynchronous unwind table (.eh_frame). LLVM does not produce it for nounwind
    // functions; the debugger uses it to recognize the return frame when stepping over a call
    // (next).
    if (debug_)
        F->setUWTableKind(llvm::UWTableKind::Async);
}

} // namespace saqut::backend::lowering
