#include "heavyir/LowerFlow.h"

namespace saqut::hir::lowering {

void BlockFlow::beginFunction(L::Function *lf) {
    c_ = FunctionState{};
    c_.lf = lf;
}
void BlockFlow::endFunction() {
    // order the blocks: the hot path in text order, panic blocks at the end
    std::vector<L::BasicBlock *> want = c_.order;
    want.insert(want.end(), c_.cold.begin(), c_.cold.end());
    std::vector<std::unique_ptr<L::BasicBlock>> sorted;
    for (auto *bb : want)
        for (auto &own : c_.lf->blocks)
            if (own.get() == bb)
                sorted.push_back(std::move(own));
    c_.lf->blocks = std::move(sorted);
}
L::BasicBlock *BlockFlow::newSeg(const std::string &suffix) {
    auto *bb = c_.lf->addBlock(c_.base + "." + suffix + std::to_string(++c_.segN));
    c_.order.insert(c_.order.begin() + (long)c_.pos + 1, bb);
    return bb;
}
void BlockFlow::enter(L::BasicBlock *bb) {
    b_.setInsertPoint(bb);
    for (size_t i = 0; i < c_.order.size(); ++i)
        if (c_.order[i] == bb)
            c_.pos = i;
}
void BlockFlow::applyLoc() {
    if ((opts_.debug || opts_.linesForRemarks) && loc_.valid())
        b_.setLoc(loc_.file, loc_.line, loc_.col);
    else
        b_.clearLoc();
}

L::Value *BlockFlow::carry(L::Value *v) {
    if (v->isConstant() || v->vkind == L::ValueKind::Argument || v->vkind == L::ValueKind::Variable)
        return v;
    auto *var = b_.var(v->type, "c" + std::to_string(++c_.carryN));
    if (opts_.debug)
        var->dbgArtificial = true; // compiler temporary: invisible in the debugger
    b_.copyTo(var, v);             // v may be used elsewhere too: always an explicit copy
    return var;
}

void BlockFlow::check(L::Value *fail, rt::PanicCode code) {
    auto *pb = c_.lf->addBlock("panic." + std::to_string(++c_.coldN));
    c_.cold.push_back(pb);
    auto *cont = newSeg("");
    b_.condBr(fail, pb, cont, L::BranchHint::Unlikely);
    b_.setInsertPoint(pb);
    b_.call(runtime_.rtPanic_, {b_.intConst(lt_.i32(), code), literals_.fileName(loc_.file),
                                b_.intConst(lt_.i32(), (int32_t)loc_.line),
                                b_.intConst(lt_.i32(), (int32_t)loc_.col)});
    b_.unreachable();
    enter(cont);
}

} // namespace saqut::hir::lowering
