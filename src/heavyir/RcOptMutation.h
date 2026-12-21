// TEST ONLY mutation switch of the rc-opt pass: SAQUT_RCOPT_MUTATE=N deliberately injects a bug
// (scripts/rcopt_mutation.sh; the test suite must catch it). The numbers are described in that
// script. Exists only in a -DSAQUT_MUTATION_TESTS=ON build; the normal binary has no such code or
// getenv (always 0).
#pragma once

#ifdef SAQUT_MUTATION_TESTS
#include <cstdlib>
#endif

namespace saqut::hir {

#ifdef SAQUT_MUTATION_TESTS
inline int rcOptMutation() {
    static int mutation = [] {
        const char *value = std::getenv("SAQUT_RCOPT_MUTATE");
        return value ? std::atoi(value) : 0;
    }();
    return mutation;
}
#else
constexpr int rcOptMutation() { return 0; }
#endif

} // namespace saqut::hir
