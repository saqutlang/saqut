// TEST ONLY mutation switch: SAQUT_FRONTEND_MUTATE=N deliberately breaks the frontend
// (scripts/frontend_mutation.sh). frontendtest must catch every mutation. It exists only in
// -DSAQUT_MUTATION_TESTS=ON builds; the normal binary has no code and no getenv (always 0).
// The numbers are described in scripts/frontend_mutation.sh (same pattern as BuilderMutation.h).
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
