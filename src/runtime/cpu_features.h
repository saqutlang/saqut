// What the processor of this computer offers, and the check of `saqut build --cpu` executables
// (DECISIONS.md K-167). The part that reads the bits is pure, so a test can give it any processor.
#pragma once

#include <cstdint>
#include <string>

namespace saqut::rt {

enum class CpuFeature : unsigned {
#define SAQUT_CPU_FEATURE(identifier, llvmName, word, bit, state) identifier,
#include "runtime/CpuFeatures.def"
#undef SAQUT_CPU_FEATURE
    Count
};
static_assert(static_cast<unsigned>(CpuFeature::Count) <= 63, "a feature set is one int64");

constexpr uint64_t cpuFeatureBit(CpuFeature feature) {
    return uint64_t{1} << static_cast<unsigned>(feature);
}

// The registers of cpuid the list reads, and XCR0 (zero if the system does not use xsave).
struct CpuidValues {
    uint32_t leaf1Ecx = 0;
    uint32_t leaf7Ebx = 0;
    uint32_t leaf7Ecx = 0;
    uint32_t leaf7Edx = 0;
    uint32_t leaf7Sub1Eax = 0;
    uint32_t extendedEcx = 0; // leaf 0x80000001
    uint64_t xcr0 = 0;
};

// The features a program may use: the processor has them and the system saves their registers.
uint64_t usableCpuFeatures(const CpuidValues &values);

// "avx2, bmi2": what `required` has and `usable` lacks; empty if nothing.
std::string missingCpuFeatures(uint64_t required, uint64_t usable);

} // namespace saqut::rt
