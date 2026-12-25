// The pure part of the start-up check of `build --cpu` (runtime/cpu_features.h) and the table of
// backend/CpuTarget.h, over made-up processors: what this computer cannot show. ctest: cpu-features.
#include "backend/CpuTarget.h"
#include "runtime/cpu_features.h"

#include <cstdio>
#include <string>

using namespace saqut;

static int failures = 0;

static void expect(const char *name, const std::string &got, const std::string &wanted) {
    if (got == wanted)
        return;
    std::printf("  [FAIL] cpu-features: %s: '%s', wanted '%s'\n", name, got.c_str(),
                wanted.c_str());
    ++failures;
}

static std::string missing(const char *target, const rt::CpuidValues &processor) {
    return rt::missingCpuFeatures(backend::findCpuTarget(target)->required,
                                  rt::usableCpuFeatures(processor));
}

int main() {
    // every bit of every register set, and a system that saves all of them
    rt::CpuidValues everything{~0u, ~0u, ~0u, ~0u, ~0u, ~0u, 0xe7};
    for (const char *name : {"v1", "v2", "v3", "v4", "native", "skylake", "znver3"})
        expect(name, missing(name, everything), "");

    rt::CpuidValues nothing;
    expect("v1 on nothing", missing("v1", nothing), "");
    expect("v2 on nothing", missing("v2", nothing),
           "sse3, ssse3, sse4.1, sse4.2, popcnt, cx16, sahf");

    rt::CpuidValues noAvx2 = everything;
    noAvx2.leaf7Ebx &= ~((1u << 5) | (1u << 8)); // avx2, bmi2
    expect("v3 without avx2 and bmi2", missing("v3", noAvx2), "avx2, bmi2");
    expect("v2 without avx2", missing("v2", noAvx2), "");

    // the processor has AVX-512, the system does not save its registers
    rt::CpuidValues noZmm = everything;
    noZmm.xcr0 = 0x7;
    expect("v3 without zmm state", missing("v3", noZmm), "");
    expect("v4 without zmm state", missing("v4", noZmm),
           "avx512f, avx512bw, avx512cd, avx512dq, avx512vl");
    rt::CpuidValues noYmm = everything;
    noYmm.xcr0 = 0x3;
    expect("v3 without ymm state", missing("v3", noYmm), "avx, avx2, f16c, fma");
    rt::CpuidValues noXsave = everything;
    noXsave.xcr0 = 0;
    expect("v2 without xsave", missing("v2", noXsave), "");

    rt::CpuidValues intel = everything;
    intel.extendedEcx &= ~(1u << 6); // sse4a
    expect("znver3 on an Intel", missing("znver3", intel), "sse4a");
    expect("skylake without sse4a", missing("skylake", intel), "");

    expect("unknown name", backend::findCpuTarget("V3") ? "found" : "none", "none");
    expect("names", backend::cpuTargetNames(), "v1, v2, v3, v4, native, skylake, znver3");
    expect("default", backend::defaultCpuTarget().name, "v1");

    std::printf("cpu-features: %d failures\n", failures);
    return failures ? 1 : 0;
}
