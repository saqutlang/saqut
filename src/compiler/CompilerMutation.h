// TEST ONLY mutation switch: SAQUT_COMPILER_MUTATE=N deliberately breaks one RC or type rule of the
// compiler (scripts/compiler_mutation.sh). The sqt tests must catch every mutation. Exists only in
// -DSAQUT_MUTATION_TESTS=ON builds; the normal binary has no code and no getenv (always 0).
// The numbers are described in scripts/compiler_mutation.sh (same pattern as FrontendMutation.h).
#pragma once

#ifdef SAQUT_MUTATION_TESTS
#include <cstdlib>
#endif

namespace saqut::compiler {

#ifdef SAQUT_MUTATION_TESTS
inline int compilerMutation() {
    static int mutation = [] {
        const char *value = std::getenv("SAQUT_COMPILER_MUTATE");
        return value ? std::atoi(value) : 0;
    }();
    return mutation;
}
#else
constexpr int compilerMutation() { return 0; }
#endif

} // namespace saqut::compiler
