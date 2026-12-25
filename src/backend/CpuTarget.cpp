// The table of backend/CpuTarget.h. The code generator enables a level and the `extra` features and
// nothing else, so `required` covers every instruction it may choose.
#include "backend/CpuTarget.h"

#include "runtime/cpu_features.h"

#include <llvm/ADT/StringMap.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/TargetParser/Host.h>

namespace saqut::backend {

namespace {

constexpr uint64_t bit(rt::CpuFeature feature) { return rt::cpuFeatureBit(feature); }

using F = rt::CpuFeature;
constexpr uint64_t kLevel2 = bit(F::Sse3) | bit(F::Ssse3) | bit(F::Sse41) | bit(F::Sse42) |
                             bit(F::Popcnt) | bit(F::Cx16) | bit(F::Sahf);
constexpr uint64_t kLevel3 = kLevel2 | bit(F::Avx) | bit(F::Avx2) | bit(F::Bmi) | bit(F::Bmi2) |
                             bit(F::F16c) | bit(F::Fma) | bit(F::Lzcnt) | bit(F::Movbe) |
                             bit(F::Xsave);
constexpr uint64_t kLevel4 = kLevel3 | bit(F::Avx512f) | bit(F::Avx512bw) | bit(F::Avx512cd) |
                             bit(F::Avx512dq) | bit(F::Avx512vl);

// Named processors add only what the code generator chooses by itself: AES, SHA and the like need
// an intrinsic saQut never emits, so a processor or emulator without them runs the program.
constexpr CpuTarget kTargets[] = {
    {"v1", "x86-64", 0, "generic", nullptr, 0},
    {"v2", "x86-64-v2", 0, "generic", "an x86-64-v2 processor", kLevel2},
    {"v3", "x86-64-v3", 0, "generic", "an x86-64-v3 processor", kLevel3},
    {"v4", "x86-64-v4", 0, "generic", "an x86-64-v4 processor", kLevel4},
    {"native", "x86-64", 0, "", "a processor like the one it was built on", 0, true},
    {"skylake", "x86-64-v3", 0, "skylake", "a Skylake processor or newer", kLevel3},
    {"znver3", "x86-64-v3", bit(F::Sse4a), "znver3", "an AMD Zen 3 processor or newer",
     kLevel3 | bit(F::Sse4a)},
};

// What this computer has of the list, as LLVM sees it (the system's register support included).
uint64_t hostFeatureSet() {
    auto host = llvm::sys::getHostCPUFeatures();
    uint64_t set = 0;
#define SAQUT_CPU_FEATURE(identifier, llvmName, word, bitNumber, state)                            \
    if (host.lookup(llvmName))                                                                     \
        set |= bit(rt::CpuFeature::identifier);
#include "runtime/CpuFeatures.def"
#undef SAQUT_CPU_FEATURE
    return set;
}

// `native` is filled in when it is asked for.
const CpuTarget &nativeTarget(const CpuTarget &entry) {
    static const std::string tune = llvm::sys::getHostCPUName().str();
    static const CpuTarget native = [&] {
        CpuTarget target = entry;
        target.extra = target.required = hostFeatureSet();
        target.tune = tune.c_str();
        return target;
    }();
    return native;
}

} // namespace

const CpuTarget *findCpuTarget(const std::string &name) {
    for (const CpuTarget &target : kTargets)
        if (name == target.name)
            return target.isNative ? &nativeTarget(target) : &target;
    return nullptr;
}

std::string cpuTargetNames() {
    std::string names;
    for (const CpuTarget &target : kTargets)
        names += (names.empty() ? "" : ", ") + std::string(target.name);
    return names;
}

const CpuTarget &defaultCpuTarget() { return kTargets[0]; }

} // namespace saqut::backend
