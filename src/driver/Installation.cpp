// The two layouts (driver/Installation.h). An installed binary never mixes them: when `lib/saqut`
// exists, a file missing from it is an error, not a reason to look into a build tree.
#include "driver/Installation.h"

#include "support/CompilerMutation.h"

#include <filesystem>

// A package is configured without them (SAQUT_PACKAGE): it has no build tree to fall back to.
#ifndef SAQUT_RT_LIB
#define SAQUT_RT_LIB ""
#endif
#ifndef SAQUT_RT_PROFILE_LIB
#define SAQUT_RT_PROFILE_LIB ""
#endif
#ifndef SAQUT_RT_LAB_LIB
#define SAQUT_RT_LAB_LIB ""
#endif
#ifndef SAQUT_LLD_DIR
#define SAQUT_LLD_DIR ""
#endif
#ifndef SAQUT_KIT_DIR
#define SAQUT_KIT_DIR ""
#endif

namespace saqut::driver {

Installation findInstallation() {
    std::error_code failed;
    // the kernel resolves symbolic links: a link to the binary finds the files of the binary
    std::filesystem::path binary = std::filesystem::read_symlink("/proc/self/exe", failed);
    std::filesystem::path installed = binary.parent_path().parent_path() / "lib" / "saqut";
    // mutation 500: an installed binary uses the paths of its build
    if (!failed && std::filesystem::is_directory(installed, failed) && compilerMutation() != 500)
        return {(installed / "ld.lld").string(), (installed / "libsaqutrt.a").string(),
                (installed / "libsaqutrt-profile.a").string(),
                (installed / "libsaqutrt-lab.a").string(), (installed / "kit").string(),
                installed.string()};
    std::string lld = SAQUT_LLD_DIR;
    return {lld.empty() ? (installed / "ld.lld").string() : lld + "/ld.lld",
            *SAQUT_RT_LIB ? std::string(SAQUT_RT_LIB) : (installed / "libsaqutrt.a").string(),
            *SAQUT_RT_PROFILE_LIB ? std::string(SAQUT_RT_PROFILE_LIB)
                                  : (installed / "libsaqutrt-profile.a").string(),
            *SAQUT_RT_LAB_LIB ? std::string(SAQUT_RT_LAB_LIB)
                              : (installed / "libsaqutrt-lab.a").string(),
            *SAQUT_KIT_DIR ? std::string(SAQUT_KIT_DIR) : (installed / "kit").string(), ""};
}

} // namespace saqut::driver
