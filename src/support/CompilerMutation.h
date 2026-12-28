// TEST ONLY mutation switch: SAQUT_COMPILER_MUTATE=N deliberately breaks one RC or type rule of the
// compiler (scripts/compiler_mutation.sh). The sqt tests must catch every mutation. Exists only in
// -DSAQUT_MUTATION_TESTS=ON builds; the normal binary has no code and no getenv (always 0).
// The numbers are described in scripts/compiler_mutation.sh (same pattern as FrontendMutation.h).
//
// Reading the code: compilerMutation() is the constant 0 in a normal build. So `!= N` is always
// true, and a branch behind `== N` does not exist. Only the rule around it is the program.
//
// What number N is and which test catches it:  scripts/compiler_mutation.sh explain N
// Running one mutation (0 is the control, which must be clean):
//   cmake -S . -B build-mutation -G Ninja -DCMAKE_BUILD_TYPE=Release -DSAQUT_MUTATION_TESTS=ON
//   cmake --build build-mutation --target saqut saqut-tests
//   ONLY="0 N" scripts/compiler_mutation.sh build-mutation/saqut
#pragma once

#ifdef SAQUT_MUTATION_TESTS
#include <cstdlib>
#endif

namespace saqut {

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

} // namespace saqut
