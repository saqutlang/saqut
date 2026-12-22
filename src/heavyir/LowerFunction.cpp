#include "heavyir/LowerFunction.h"
#include "heavyir/LowerSpills.h"

namespace saqut::hir::lowering {

void FunctionLowering::define(const Function &f) {
    auto *lf = funcs_.at(&f);
    flow_.beginFunction(lf);
    values_.reset();
    blocks_.clear();
    createBlocks(f, lf);
    isolate_.enterFunction(f);
    declareVariables(f);
    for (auto &bb : f.blocks)
        lowerBlock(*bb);
    b_.clearLoc();
    flow_.endFunction();
}

void FunctionLowering::createBlocks(const Function &f, L::Function *lf) {
    for (size_t i = 0; i < f.params.size(); ++i)
        values_.bindParameter(f.params[i].get(), lf->args[i].get());
    for (auto &bb : f.blocks) {
        auto *lb = lf->addBlock(bb->name);
        blocks_[bb.get()] = lb;
        flow_.current().order.push_back(lb);
    }
    flow_.enter(blocks_[f.blocks[0].get()]);
}

void FunctionLowering::declareVariables(const Function &f) {
    std::unordered_set<const Value *> addressed;
    for (auto &bb : f.blocks)
        for (auto &I : bb->insts)
            if (I->op == Op::VarRef)
                addressed.insert(I->ops[0]);
    for (auto &v : f.vars) {
        flow_.setLocation(v->loc);
        if (addressed.count(v.get())) { // the verifier rejects var_ref on an uninit $variable
            declareSlot(*v);
            continue;
        }
        declareVariable(*v);
        if (opts_.debug)
            describeVariable(*v);
    }
}

void FunctionLowering::declareVariable(const Var &v) {
    if (v.initInst) {
        values_.bindVariable(&v, b_.var(layout_.ty(v.type), v.name));
        values_.bindInitializer(v.initInst, &v);
        instructions_.lower(*v.initInst);
    } else if (v.uninit) {
        // nothing is written to the alloca; it is zeroed only in debug mode so that lldb
        // shows no garbage
        values_.bindVariable(&v,
                             b_.var(layout_.ty(v.type), v.name,
                                    opts_.debug ? out_.constZero(layout_.ty(v.type)) : nullptr));
    } else
        values_.bindVariable(&v, b_.var(layout_.ty(v.type), v.name, values_.val(v.init)));
}

void FunctionLowering::describeVariable(const Var &v) {
    auto *lv = values_.variable(&v);
    lv->dbgType = debugTypes_.diOf(v.type);
    lv->dbgName = v.dbgName;
    lv->dbgArtificial = v.dbgArtificial;
}

void FunctionLowering::declareSlot(const Var &v) {
    auto *slot = b_.alloca_(layout_.ty(v.type), v.name + ".slot");
    auto *address = b_.var(lt_.ptr(), v.name + ".addr");
    if (opts_.debug)
        address->dbgArtificial = true;
    b_.copyTo(address, slot);
    values_.bindSlot(&v, address);
    if (opts_.debug && !v.dbgArtificial)
        b_.dbgDeclare(slot, v.dbgName.empty() ? v.name : v.dbgName, layout_.ty(v.type));
    if (v.initInst) {
        values_.bindInitializer(v.initInst, &v);
        instructions_.lower(*v.initInst);
    } else
        b_.store(values_.val(v.init), slot);
}

void FunctionLowering::lowerBlock(const Block &bb) {
    collectSpills(bb, checksOverflow(opts_), values_.spilled());
    flow_.current().base = bb.name;
    flow_.current().segN = 0;
    flow_.enter(blocks_[&bb]);
    for (auto &I : bb.insts) {
        flow_.setLocation(I->loc);
        instructions_.lower(*I);
    }
}

} // namespace saqut::hir::lowering
