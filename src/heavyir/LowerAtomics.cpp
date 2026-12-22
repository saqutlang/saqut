#include "heavyir/LowerAtomics.h"
#include "runtime/rt.h"
#include <string_view>

namespace saqut::hir::lowering {

bool AtomicLowering::atomicOperation(const Instruction &I) {
    std::string_view name = I.str;
    if (name.substr(0, 10) != "rt_atomic_" || name == "rt_atomic_new")
        return false;
    name.remove_prefix(10);
    bool narrow = name.substr(name.size() - 2) == "32";
    L::Type *width = narrow ? lt_.i32() : lt_.i64();
    auto operand = [&](size_t k) {
        auto *slot = values_.val(I.ops[k]);
        return narrow ? flow_.carry(b_.trunc(slot, width)) : flow_.carry(slot);
    };
    auto *handle = b_.intToPtr(values_.val(I.ops[0]));
    auto *word = flow_.carry(b_.gep(lt_.i8(), handle, {b_.i64(rt::kAtomicValueOffset)}));
    L::Value *result = nullptr;
    if (name.substr(0, 4) == "load") {
        result = b_.load(width, word, "", L::Ordering::SeqCst);
        if (narrow)
            result = b_.zext(result, lt_.i64());
    } else if (name.substr(0, 5) == "store") {
        b_.store(operand(1), word, L::Ordering::SeqCst);
    } else if (name.substr(0, 3) == "cas") {
        auto *expected = operand(1), *desired = operand(2);
        result = b_.extractValue(b_.cmpXchg(word, expected, desired), {1});
    } else {
        bool adds = name.substr(0, 3) == "add";
        bool isSigned = name[4] == 'i';
        auto *amount = operand(1);
        if (opts_.debug)
            checkedUpdate(word, amount, adds, isSigned);
        else
            b_.atomicRMW(adds ? L::RMWOp::Add : L::RMWOp::Sub, word, amount);
    }
    if (result && values_.isUsed(I))
        values_.define(I, result);
    return true;
}

// `add` / `sub` under `--debug`: an overflow panics and leaves the value as it was.
void AtomicLowering::checkedUpdate(L::Value *word, L::Value *amount, bool adds, bool isSigned) {
    auto *current = b_.var(amount->type, "a" + std::to_string(++flow_.current().carryN));
    current->dbgArtificial = true;
    b_.copyTo(current, b_.load(amount->type, word, "", L::Ordering::SeqCst));
    auto *loop = flow_.newSeg("atomic");
    b_.br(loop);
    flow_.enter(loop);
    L::Intrin operation = isSigned ? (adds ? L::Intrin::SAddOv : L::Intrin::SSubOv)
                                   : (adds ? L::Intrin::UAddOv : L::Intrin::USubOv);
    auto *sum = flow_.carry(b_.intrinsic(operation, {current, amount}));
    flow_.check(b_.extractValue(sum, {1}), rt::PANIC_OVERFLOW);
    auto *swap = flow_.carry(b_.cmpXchg(word, current, b_.extractValue(sum, {0})));
    b_.copyTo(current, b_.extractValue(swap, {0}));
    auto *done = flow_.newSeg("");
    b_.condBr(b_.extractValue(swap, {1}), done, loop);
    flow_.enter(done);
}

} // namespace saqut::hir::lowering
