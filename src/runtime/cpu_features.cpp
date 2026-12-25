// The start-up check of `saqut build --cpu` (runtime/cpu_features.h). This file, like the whole
// runtime, is compiled for the plain x86-64: it runs on processors the program does not.
#include "runtime/cpu_features.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <cstdio>

#ifdef __x86_64__
#include <cpuid.h>
#endif

namespace saqut::rt {

namespace {

enum class RegisterState { None, Ymm, Zmm };

// XCR0: the system saves xmm and ymm (bits 1, 2); for AVX-512 also the opmask and zmm (5, 6, 7).
bool isSaved(RegisterState state, uint64_t xcr0) {
    // mutation 1029: the system's register support is not looked at
    if (state == RegisterState::None || compilerMutation() == 1029)
        return true;
    uint64_t wanted = state == RegisterState::Ymm ? 0x6 : 0xe6;
    return (xcr0 & wanted) == wanted;
}

#ifdef __x86_64__
CpuidValues readCpuid() {
    CpuidValues values;
    unsigned eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (__get_cpuid(1, &eax, &ebx, &ecx, &edx))
        values.leaf1Ecx = ecx;
    if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
        values.leaf7Ebx = ebx;
        values.leaf7Ecx = ecx;
        values.leaf7Edx = edx;
        unsigned lastSubleaf = eax;
        if (lastSubleaf >= 1 && __get_cpuid_count(7, 1, &eax, &ebx, &ecx, &edx))
            values.leaf7Sub1Eax = eax;
    }
    if (__get_cpuid(0x80000001, &eax, &ebx, &ecx, &edx))
        values.extendedEcx = ecx;
    if (values.leaf1Ecx & (1u << 27)) { // OSXSAVE: xgetbv exists
        unsigned low = 0, high = 0;
        __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
        values.xcr0 = (uint64_t{high} << 32) | low;
    }
    return values;
}
#else
CpuidValues readCpuid() { return {}; }
#endif

} // namespace

uint64_t usableCpuFeatures(const CpuidValues &values) {
    uint64_t usable = 0;
#define SAQUT_CPU_FEATURE(identifier, llvmName, word, bit, state)                                  \
    if (((values.word >> bit) & 1) && isSaved(RegisterState::state, values.xcr0))                  \
        usable |= cpuFeatureBit(CpuFeature::identifier);
#include "runtime/CpuFeatures.def"
#undef SAQUT_CPU_FEATURE
    return usable;
}

std::string missingCpuFeatures(uint64_t required, uint64_t usable) {
    static constexpr const char *kNames[] = {
#define SAQUT_CPU_FEATURE(identifier, llvmName, word, bit, state) llvmName,
#include "runtime/CpuFeatures.def"
#undef SAQUT_CPU_FEATURE
    };
    std::string missing;
    for (unsigned i = 0; i < static_cast<unsigned>(CpuFeature::Count); ++i)
        if (((required & ~usable) >> i) & 1)
            missing += (missing.empty() ? "" : ", ") + std::string(kNames[i]);
    return missing;
}

// The first thing the `main` of an executable built for more than plain x86-64 calls.
void rt_cpu_require(int64_t required, const char *processor) {
    std::string missing =
        missingCpuFeatures(static_cast<uint64_t>(required), usableCpuFeatures(readCpuid()));
    if (missing.empty())
        return;
    std::fprintf(stderr, "this program needs %s (missing: %s); build it with --cpu v1\n", processor,
                 missing.c_str());
    endProcess(102);
}

} // namespace saqut::rt
