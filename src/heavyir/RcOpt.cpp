#include "heavyir/RcOpt.h"

#include <cstdlib>

namespace saqut::hir {

namespace {

// TEST AMAÇLI mutasyon: SAQUT_RCOPT_MUTATE=N geçişe bilerek hata ekler (scripts/rcopt_mutation.sh; test paketi yakalamalı).
//  1 = aralıkta call/call_indirect olsa da sil      2 = aralıkta field_set/array_set/array_push olsa da sil
//  3 = aralıkta başka bir değerin release'i olsa da sil
//  4 = x'e yazan (dest) komutu güvenli say           5 = retain ve release'in aynı değer olduğunu denetleme
// Yalnızca -DSAQUT_MUTATION_TESTS=ON derlemesinde vardır; normal ikilide kod ve getenv yoktur (her zaman 0).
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

// Aralıkta bulunabilen komutlar. Burada olmayan her komut çifti engeller.
bool safeBetween(const Instruction &I, const Value *x) {
    switch (I.op) {
    case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem: case Op::Neg:
    case Op::AddWrap: case Op::SubWrap: case Op::MulWrap:
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
    case Op::FieldGet: case Op::ArrayGet: case Op::ArrayLen: case Op::StringLen: case Op::StringGet:
    case Op::Copy: case Op::OptIs:
        break;
    case Op::Call: case Op::CallIndirect:
        return mutation() == 1;
    case Op::FieldSet: case Op::ArraySet: case Op::ArrayPush:
        return mutation() == 2;
    case Op::Release:
        return mutation() == 3;
    default: return false;
    }
    // x bir $değişkense ve aralıkta ona yazılırsa release başka bir değeri bırakır: silme
    if (I.dest && I.dest == x && mutation() != 4) return false;
    return true;
}

// Bir blokta tek bir çift bul-sil. Sildiyse true.
bool pairOnce(Block &bb, RcOptStats &st) {
    auto &v = bb.insts;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i]->op != Op::Retain) continue;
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
            if (!safeBetween(J, x)) break;
        }
    }
    return false;
}

} // namespace

RcOptStats rcOpt(Module &m) {
    RcOptStats st;
    for (auto &f : m.functions()) {
        if (f->isExtern) continue;
        for (auto &bb : f->blocks)
            while (pairOnce(*bb, st)) {}
    }
    return st;
}

} // namespace saqut::hir
