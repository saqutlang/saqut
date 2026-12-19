#include "heavyir/RcOpt.h"

#include <cstdlib>

namespace saqut::hir {

namespace {

// FOR TESTING: SAQUT_RCOPT_MUTATE=N deliberately injects a bug into the pass
// (scripts/rcopt_mutation.sh; the test suite must catch it).
//  1 = delete even if the interval has call/call_indirect      2 = delete even if the interval has
//  field_set/array_set/array_push 3 = delete even if the interval has another value's release 4 =
//  treat an instruction that writes to x (dest) as safe    5 = do not check that retain and release
//  are on the same value
// Exists only in a -DSAQUT_MUTATION_TESTS=ON build; the normal binary has no such code or getenv
// (always 0).
#ifdef SAQUT_MUTATION_TESTS
int mutation() {
    static int m = [] {
        const char *e = std::getenv("SAQUT_RCOPT_MUTATE");
        return e ? std::atoi(e) : 0;
    }();
    return m;
}
#else
constexpr int mutation() { return 0; }
#endif

// Instructions allowed inside an interval. Any instruction not listed here blocks the pair.
bool safeBetween(const Instruction &I, const Value *x) {
    switch (I.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Rem:
    case Op::Neg:
    case Op::AddWrap:
    case Op::SubWrap:
    case Op::MulWrap:
    case Op::Eq:
    case Op::Ne:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
    case Op::FieldGet:
    case Op::ArrayGet:
    case Op::ArrayGetUnchecked:
    case Op::ArrayLen:
    case Op::StringLen:
    case Op::StringLetters:
    case Op::BytesFind:
    case Op::StringGet:
    case Op::StringGetUnchecked:
    case Op::Copy:
    case Op::OptIs:
        break;
    case Op::Call:
    case Op::CallIndirect:
        return mutation() == 1;
    case Op::FieldSet:
    case Op::ArraySet:
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
    case Op::ArrayFill:
    case Op::ArraySetLen:
    case Op::ArrayPop:
    case Op::ArrayReserve:
        return mutation() == 2;
    case Op::Release:
        return mutation() == 3;
    default:
        return false;
    }
    // if x is a $variable and it is written inside the interval, release drops another value: do
    // not delete
    if (I.dest && I.dest == x && mutation() != 4)
        return false;
    return true;
}

// Find and delete a single pair in one block. Returns true if it deleted one.
bool pairOnce(Block &bb, RcOptStats &st) {
    auto &v = bb.insts;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i]->op != Op::Retain)
            continue;
        const Value *x = v[i]->ops[0];
        const Type *T = v[i]->aux;
        for (size_t j = i + 1; j < v.size(); ++j) {
            const Instruction &J = *v[j];
            if (J.op == Op::Release && J.aux == T && (J.ops[0] == x || mutation() == 5)) {
                (j == i + 1 ? st.adjacent : st.interval)++;
                v.erase(v.begin() + (long)j);
                v.erase(v.begin() + (long)i);
                return true;
            }
            if (!safeBetween(J, x))
                break;
        }
    }
    return false;
}

} // namespace

RcOptStats rcOpt(Module &m) {
    RcOptStats st;
    for (auto &f : m.functions()) {
        if (f->isExtern)
            continue;
        for (auto &bb : f->blocks)
            while (pairOnce(*bb, st)) {
            }
    }
    return st;
}

} // namespace saqut::hir
