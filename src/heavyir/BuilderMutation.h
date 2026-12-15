// FOR TESTING: the SAQUT_BUILDER_MUTATE=N switch deliberately injects a bug into the Builder
// (scripts/builder_mutation.sh). The Builder tests must catch every mutation. It exists only in a
// -DSAQUT_MUTATION_TESTS=ON build; the normal binary has no such code or getenv (always 0).
// The numbers are explained in scripts/builder_mutation.sh.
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
