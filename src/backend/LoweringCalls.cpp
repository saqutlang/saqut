// calls, inline assembly and system calls
#include "backend/LoweringFamilies.h"
#include <llvm/IR/Constants.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/TargetParser/Triple.h>
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

namespace {

// the instruction text and constraints of a system call; false: the architecture has none here
bool syscallAssembly(const llvm::Triple &tt, size_t count, std::string &text, std::string &cons) {
    if (tt.getArch() == llvm::Triple::x86_64) {
        static const char *regs[] = {"{rax}", "{rdi}", "{rsi}", "{rdx}", "{r10}", "{r8}", "{r9}"};
        text = "syscall";
        cons = "={rax}";
        for (size_t i = 0; i < count; ++i)
            cons += std::string(",") + regs[i];
        cons += ",~{rcx},~{r11},~{memory}";
    } else if (tt.getArch() == llvm::Triple::aarch64) {
        static const char *regs[] = {"{x8}", "{x0}", "{x1}", "{x2}", "{x3}", "{x4}", "{x5}"};
        text = "svc #0";
        cons = "={x0}";
        for (size_t i = 0; i < count; ++i)
            cons += std::string(",") + regs[i];
        cons += ",~{memory}";
    } else
        return false;
    return true;
}

} // namespace

llvm::Value *CallLowering::call(const Instruction &I) {
    const std::string &n = I.name;
    std::vector<llvm::Value *> args;
    for (size_t i = 0; i < I.ops.size(); ++i)
        args.push_back(op(I, i));
    auto *F = maps_.functions.at(I.callee);
    auto *C = b_.CreateCall(F, args, I.type->isVoid() ? "" : n);
    keepNote(C, I);
    C->setCallingConv(F->getCallingConv()); // a mismatch = UB
    if (I.tail && !shadowStack_.active())
        C->setTailCall();
    return C;
}

llvm::Value *CallLowering::indirectCall(const Instruction &I) {
    const std::string &n = I.name;
    std::vector<llvm::Value *> args;
    for (size_t i = 1; i < I.ops.size(); ++i)
        args.push_back(op(I, i));
    auto *C = b_.CreateCall(types_.fnTy(I.auxType), op(I, 0), args, I.type->isVoid() ? "" : n);
    if (I.tail && !shadowStack_.active())
        C->setTailCall();
    return C;
}

llvm::Value *CallLowering::inlineAssembly(const Instruction &I) {
    const std::string &n = I.name;
    std::vector<llvm::Value *> args;
    std::vector<llvm::Type *> tys;
    for (size_t i = 0; i < I.ops.size(); ++i) {
        args.push_back(op(I, i));
        tys.push_back(args.back()->getType());
    }
    auto *ia = llvm::InlineAsm::get(llvm::FunctionType::get(types_.ty(I.type), tys, false),
                                    I.asmText, I.asmConstraints, I.asmSideEffect);
    return b_.CreateCall(ia, args, I.type->isVoid() ? "" : n);
}

// A low-level escape hatch: the runtime's OS layer normally uses libc; this op is only for places
// libc does not wrap or wraps slowly (io_uring_enter, futex...).
llvm::Value *CallLowering::syscall(const Instruction &I) {
    llvm::Triple tt(out_.getTargetTriple());
    std::vector<llvm::Value *> args;
    std::vector<llvm::Type *> argTys;
    for (auto *op : I.ops) {
        llvm::Value *v = values_.val(op);
        if (v->getType()->isPointerTy())
            v = b_.CreatePtrToInt(v, types_.i64());
        else if (v->getType() != types_.i64())
            v = b_.CreateSExtOrTrunc(v, types_.i64());
        args.push_back(v);
        argTys.push_back(types_.i64());
    }
    std::string text, cons;
    if (!syscallAssembly(tt, args.size(), text, cons)) {
        // TODO: arm (32-bit): svc #0, r7 = number, r0-r5 arguments
        b_.CreateIntrinsic(llvm::Intrinsic::trap, {});
        return llvm::ConstantInt::get(types_.i64(), -38); // -ENOSYS
    }
    auto *ia = llvm::InlineAsm::get(llvm::FunctionType::get(types_.i64(), argTys, false), text,
                                    cons, true);
    return b_.CreateCall(ia, args, I.name);
}

} // namespace saqut::backend::lowering
