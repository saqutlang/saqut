// routing by opcode
#include "backend/LoweringInstruction.h"

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Value *InstructionLowering::inst(const Instruction &I) {
    switch (I.op) {
    case Opcode::Add:
        return arithmetic_.add(I);
    case Opcode::Sub:
        return arithmetic_.sub(I);
    case Opcode::Mul:
        return arithmetic_.mul(I);
    case Opcode::SDiv:
        return arithmetic_.sDiv(I);
    case Opcode::UDiv:
        return arithmetic_.uDiv(I);
    case Opcode::SRem:
        return arithmetic_.sRem(I);
    case Opcode::URem:
        return arithmetic_.uRem(I);
    case Opcode::And:
        return arithmetic_.bitAnd(I);
    case Opcode::Or:
        return arithmetic_.bitOr(I);
    case Opcode::Xor:
        return arithmetic_.bitXor(I);
    case Opcode::Shl:
        return arithmetic_.shl(I);
    case Opcode::LShr:
        return arithmetic_.lShr(I);
    case Opcode::AShr:
        return arithmetic_.aShr(I);
    case Opcode::FAdd:
        return arithmetic_.fAdd(I);
    case Opcode::FSub:
        return arithmetic_.fSub(I);
    case Opcode::FMul:
        return arithmetic_.fMul(I);
    case Opcode::FDiv:
        return arithmetic_.fDiv(I);
    case Opcode::FRem:
        return arithmetic_.fRem(I);
    case Opcode::FNeg:
        return arithmetic_.fNeg(I);
    case Opcode::ICmp:
        return arithmetic_.iCmp(I);
    case Opcode::FCmp:
        return arithmetic_.fCmp(I);
    case Opcode::Select:
        return arithmetic_.select(I);
    case Opcode::Copy:
        return arithmetic_.copy(I);
    case Opcode::ExtractValue:
        return arithmetic_.extractValue(I);
    case Opcode::InsertValue:
        return arithmetic_.insertValue(I);
    case Opcode::Trunc:
        return conversion_.trunc(I);
    case Opcode::ZExt:
        return conversion_.zExt(I);
    case Opcode::SExt:
        return conversion_.sExt(I);
    case Opcode::FPTrunc:
        return conversion_.fPTrunc(I);
    case Opcode::FPExt:
        return conversion_.fPExt(I);
    case Opcode::FPToSI:
        return conversion_.fPToSI(I);
    case Opcode::FPToUI:
        return conversion_.fPToUI(I);
    case Opcode::SIToFP:
        return conversion_.sIToFP(I);
    case Opcode::UIToFP:
        return conversion_.uIToFP(I);
    case Opcode::PtrToInt:
        return conversion_.ptrToInt(I);
    case Opcode::IntToPtr:
        return conversion_.intToPtr(I);
    case Opcode::Bitcast:
        return conversion_.bitcast(I);
    case Opcode::DAdd:
        return decimal_.add(I);
    case Opcode::DSub:
        return decimal_.subtract(I);
    case Opcode::DNeg:
        return decimal_.negate(I);
    case Opcode::DMul:
        return decimal_.multiply(I);
    case Opcode::DDiv:
        return decimal_.divide(I);
    case Opcode::IntToDec:
        return decimal_.fromInteger(I);
    case Opcode::DecToInt:
        return decimal_.toInteger(I);
    case Opcode::Alloca:
        return memory_.stackSlot(I);
    case Opcode::Load:
        return memory_.load(I);
    case Opcode::Store:
        return memory_.store(I);
    case Opcode::GEP:
        return memory_.elementAddress(I);
    case Opcode::AtomicRMW:
        return memory_.atomicReadModifyWrite(I);
    case Opcode::CmpXchg:
        return memory_.compareExchange(I);
    case Opcode::Fence:
        return memory_.fence(I);
    case Opcode::Call:
        return calls_.call(I);
    case Opcode::CallIndirect:
        return calls_.indirectCall(I);
    case Opcode::InlineAsm:
        return calls_.inlineAssembly(I);
    case Opcode::Ret:
        return control_.ret(I);
    case Opcode::Br:
        return control_.branch(I);
    case Opcode::CondBr:
        return control_.conditionalBranch(I);
    case Opcode::Switch:
        return control_.switchBranch(I);
    case Opcode::Unreachable:
        return control_.unreachable(I);
    case Opcode::GcRootStore:
        return control_.rootStore(I);
    case Opcode::GcRootLoad:
        return control_.rootLoad(I);
    case Opcode::DbgDeclare:
        return control_.debugDeclare(I);
    case Opcode::Intrinsic:
        if (I.intrin == Intrin::DMulOv)
            return decimal_.multiplyChecked(I);
        if (I.intrin == Intrin::DDivOv)
            return decimal_.divideChecked(I);
        return intrinsics_.intrinsic(I);
    case Opcode::Syscall:
        return calls_.syscall(I);
    }
    return nullptr;
}

} // namespace saqut::backend::lowering
