// TEST AMAÇLI mutasyon anahtarı: SAQUT_BUILDER_MUTATE=N Builder'a bilerek hata ekler
// (scripts/builder_mutation.sh). Builder testleri her mutasyonu yakalamalı. Yalnızca
// -DSAQUT_MUTATION_TESTS=ON derlemesinde vardır; normal ikilide kod ve getenv yoktur (her zaman 0).
// Numaralar scripts/builder_mutation.sh'ta açıklanır.
#pragma once

#ifdef SAQUT_MUTATION_TESTS
#include <cstdlib>
#endif

namespace saqut::hir {

#ifdef SAQUT_MUTATION_TESTS
inline int builderMutation() {
    static int mutation = [] {
        const char *value = std::getenv("SAQUT_BUILDER_MUTATE");
        return value ? std::atoi(value) : 0;
    }();
    return mutation;
}
#else
constexpr int builderMutation() { return 0; }
#endif

} // namespace saqut::hir
