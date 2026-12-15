// TEST AMAÇLI mutasyon anahtarı: SAQUT_FRONTEND_MUTATE=N frontend'e bilerek hata ekler
// (scripts/frontend_mutation.sh). frontendtest her mutasyonu yakalamalı. Yalnızca
// -DSAQUT_MUTATION_TESTS=ON derlemesinde vardır; normal ikilide kod ve getenv yoktur (her zaman 0).
// Numaralar scripts/frontend_mutation.sh'ta açıklanır (BuilderMutation.h kalıbı).
#pragma once

#ifdef SAQUT_MUTATION_TESTS
#include <cstdlib>
#endif

namespace saqut::frontend {

#ifdef SAQUT_MUTATION_TESTS
inline int frontendMutation() {
    static int mutation = [] {
        const char *value = std::getenv("SAQUT_FRONTEND_MUTATE");
        return value ? std::atoi(value) : 0;
    }();
    return mutation;
}
#else
constexpr int frontendMutation() { return 0; }
#endif

} // namespace saqut::frontend
