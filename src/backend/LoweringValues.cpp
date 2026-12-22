#include "backend/LoweringValues.h"
#include <llvm/IR/Constants.h>

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Value *ValueLowering::val(const Value *v) {
    switch (v->vkind) {
    case ValueKind::ConstInt: {
        auto *c = static_cast<const ConstInt *>(v);
        uint64_t words[2] = {(uint64_t)c->value, (uint64_t)(c->value >> 64)};
        return llvm::ConstantInt::get(
            ctx_, llvm::APInt(c->type->bits, llvm::ArrayRef<uint64_t>(words, 2)));
    }
    case ValueKind::ConstFloat:
        return llvm::ConstantFP::get(types_.ty(v->type), static_cast<const ConstFloat *>(v)->value);
    case ValueKind::ConstDec: {
        auto raw = (u128) static_cast<const ConstDec *>(v)->raw;
        uint64_t words[2] = {(uint64_t)raw, (uint64_t)(raw >> 64)};
        return llvm::ConstantInt::get(ctx_, llvm::APInt(128, llvm::ArrayRef<uint64_t>(words, 2)));
    }
    case ValueKind::ConstZero:
        return llvm::Constant::getNullValue(types_.ty(v->type));
    case ValueKind::ConstBytes: {
        auto &b = static_cast<const ConstBytes *>(v)->bytes;
        return llvm::ConstantDataArray::get(
            ctx_, llvm::ArrayRef<uint8_t>((const uint8_t *)b.data(), b.size()));
    }
    case ValueKind::ConstSizeOf:
        return llvm::ConstantInt::get(types_.i64(), out_.getDataLayout().getTypeAllocSize(types_.ty(
                                                        static_cast<const ConstSizeOf *>(v)->of)));
    case ValueKind::ConstOffsetOf: {
        auto *c = static_cast<const ConstOffsetOf *>(v);
        auto *st = llvm::cast<llvm::StructType>(types_.ty(c->of));
        return llvm::ConstantInt::get(
            types_.i64(), out_.getDataLayout().getStructLayout(st)->getElementOffset(c->field));
    }
    case ValueKind::ConstFunc:
        return maps_.functions.at(static_cast<const ConstFunc *>(v)->func);
    case ValueKind::Global:
        return maps_.globals.at(static_cast<const Global *>(v));
    case ValueKind::Variable: { // reading $x = load
        auto *var = static_cast<const Variable *>(v);
        return b_.CreateLoad(types_.ty(var->type), maps_.variables.at(var), var->name);
    }
    default:
        return maps_.values.at(v);
    }
}

} // namespace saqut::backend::lowering
