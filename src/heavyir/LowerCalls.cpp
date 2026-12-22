// functions
#include "heavyir/LowerFamilies.h"
#include <vector>

namespace saqut::hir::lowering {

void CallLowering::functionReference(const Instruction &I) {
    values_.define(I, out_.funcAddr(funcs_.at(I.callee)));
}

void CallLowering::runtimeCall(const Instruction &I) {
    if (atomics_.atomicOperation(I))
        return;
    std::vector<L::Value *> args;
    std::vector<L::Type *> parameters;
    for (size_t k = 0; k < I.ops.size(); ++k) {
        args.push_back(op(I, k));
        parameters.push_back(layout_.ty(I.ops[k]->type));
    }
    L::Function *callee = out_.getFunction(I.str);
    if (!callee) {
        callee = out_.addFunction(I.str, layout_.ty(I.type), parameters, L::Linkage::Extern);
    }
    L::Value *r = b_.call(callee, args);
    if (!I.type->isVoid() && values_.isUsed(I))
        values_.define(I, r);
}

void CallLowering::call(const Instruction &I) {
    std::vector<L::Value *> args;
    size_t from = I.op == Op::Call ? 0 : 1;
    for (size_t k = from; k < I.ops.size(); ++k)
        args.push_back(op(I, k));
    L::Value *r;
    if (I.op == Op::Call)
        r = b_.call(funcs_.at(I.callee), args);
    else {
        std::vector<L::Type *> ps;
        for (auto *p : I.ops[0]->type->params)
            ps.push_back(layout_.ty(p));
        r = b_.callIndirect(lt_.funcTy(layout_.ty(I.type), ps), op(I, 0), args);
    }
    if (!I.type->isVoid() && values_.isUsed(I))
        values_.define(I, r);
}

void CallLowering::boundCall(const Instruction &I) {
    auto *bound = op(I, 0);
    const Type *B = I.ops[0]->type;
    std::vector<L::Type *> ps{lt_.ptr()};
    for (auto *p : B->params)
        ps.push_back(layout_.ty(p));
    std::vector<L::Value *> args{b_.extractValue(bound, {1})};
    for (size_t k = 1; k < I.ops.size(); ++k)
        args.push_back(op(I, k));
    L::Value *r =
        b_.callIndirect(lt_.funcTy(layout_.ty(I.type), ps), b_.extractValue(bound, {0}), args);
    if (!I.type->isVoid() && values_.isUsed(I))
        values_.define(I, r);
}

void CallLowering::tableCall(const Instruction &I) {
    auto *self = op(I, 0);
    L::Value *functions = tableFunctions(I, self);
    auto *fn = b_.load(lt_.ptr(), b_.gep(lt_.ptr(), functions, {i64c(I.field)}), "fn");
    const Type *slot = I.table->slots[I.field].type;
    std::vector<L::Type *> ps{lt_.ptr()};
    for (auto *p : slot->params)
        ps.push_back(layout_.ty(p));
    std::vector<L::Value *> args{self};
    for (size_t k = 1; k < I.ops.size(); ++k)
        args.push_back(op(I, k));
    L::Value *r = b_.callIndirect(lt_.funcTy(layout_.ty(I.type), ps), fn, args);
    if (!I.type->isVoid() && values_.isUsed(I))
        values_.define(I, r);
}

L::Value *CallLowering::tableFunctions(const Instruction &I, L::Value *self) {
    const Type *S = I.ops[0]->type;
    if (S->isObj()) { // a fixed position: a prefix's tables come first in every extension
        auto *desc =
            b_.load(lt_.ptr(), b_.gep(layout_.objLayout(S->def), self, {i32c(0), i32c(1)}), "desc");
        auto *tables =
            b_.load(lt_.ptr(), b_.gep(layout_.descTy(), desc, {i32c(0), i32c(12)}), "tables");
        auto *entry = b_.gep(lt_.structTy({lt_.ptr(), lt_.ptr()}), tables,
                             {i64c(S->def->tableIndex(I.table)), i32c(1)});
        return b_.load(lt_.ptr(), entry, "functions");
    }
    return b_.call(runtime_.rtTableFunctions_, {self, descriptors_.tableShape(I.table)});
}

} // namespace saqut::hir::lowering
