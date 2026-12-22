#include "backend/LoweringTypes.h"
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::Type *TypeMapper::ty(const Type *t) {
    auto it = types_.find(t);
    if (it != types_.end())
        return it->second;
    llvm::Type *r = nullptr;
    switch (t->kind) {
    case TypeKind::Void:
        r = llvm::Type::getVoidTy(ctx_);
        break;
    case TypeKind::Int:
        r = llvm::IntegerType::get(ctx_, t->bits);
        break;
    case TypeKind::Float:
        r = t->bits == 32 ? llvm::Type::getFloatTy(ctx_) : llvm::Type::getDoubleTy(ctx_);
        break;
    case TypeKind::Ptr:
        r = ptrTy();
        break;
    case TypeKind::Dec:
        r = llvm::Type::getInt128Ty(ctx_);
        break;
    case TypeKind::Array:
        r = llvm::ArrayType::get(ty(t->elem), t->count);
        break;
    case TypeKind::Struct: {
        std::vector<llvm::Type *> fs;
        for (auto *f : t->fields)
            fs.push_back(ty(f));
        r = t->name.empty() ? (llvm::Type *)llvm::StructType::get(ctx_, fs)
                            : (llvm::Type *)llvm::StructType::create(ctx_, fs, t->name);
        break;
    }
    case TypeKind::Func:
        r = fnTy(t);
        break;
    }
    types_[t] = r;
    return r;
}

llvm::FunctionType *TypeMapper::fnTy(const Type *t) {
    std::vector<llvm::Type *> ps;
    for (auto *p : t->fields)
        ps.push_back(ty(p));
    return llvm::FunctionType::get(ty(t->elem), ps, false);
}

llvm::PointerType *TypeMapper::ptrTy() { return llvm::PointerType::get(ctx_, 0); }
llvm::Type *TypeMapper::i256() { return llvm::IntegerType::get(ctx_, 256); }
llvm::Type *TypeMapper::i64() { return llvm::Type::getInt64Ty(ctx_); }

} // namespace saqut::backend::lowering
