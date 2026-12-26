// Where the files `saqut build` links with are: in `lib/saqut` beside an installed binary, else
// (a build tree) at the paths the build recorded.
#pragma once

#include <string>

namespace saqut::driver {

struct Installation {
    std::string linker;         // ld.lld
    std::string runtimeLibrary; // libsaqutrt.a
    std::string profileLibrary; // libsaqutrt-profile.a (bench --profile)
    std::string labLibrary;     // libsaqutrt-lab.a (lab)
    std::string kit;            // the start files and static libraries of the C/C++ toolchain
    std::string libraryPath;    // the shared libraries of the linker; empty in a build tree
};

Installation findInstallation();

} // namespace saqut::driver
