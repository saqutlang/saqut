// casts
#include "backend/LoweringFamilies.h"

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Value *ConversionLowering::trunc(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateTrunc(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::zExt(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateZExt(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::sExt(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSExt(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::fPTrunc(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFPTrunc(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::fPExt(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFPExt(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::fPToSI(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFPToSI(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::fPToUI(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateFPToUI(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::sIToFP(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateSIToFP(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::uIToFP(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateUIToFP(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::ptrToInt(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreatePtrToInt(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::intToPtr(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateIntToPtr(op(I, 0), types_.ty(I.type), n);
}

llvm::Value *ConversionLowering::bitcast(const Instruction &I) {
    const std::string &n = I.name;
    return b_.CreateBitCast(op(I, 0), types_.ty(I.type), n);
}

} // namespace saqut::backend::lowering
