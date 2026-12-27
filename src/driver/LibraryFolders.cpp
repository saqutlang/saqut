// See LibraryFolders.h.
#include "driver/LibraryFolders.h"

#include "driver/Installation.h"
#include "runtime/foreign_library.h"

#include <filesystem>

namespace saqut::driver {

LibrarySearch librarySearchFor(const std::string &programPath) {
    std::error_code failed;
    std::string program;
    if (!programPath.empty()) {
        std::filesystem::path absolute = std::filesystem::absolute(programPath, failed);
        if (!failed)
            program = absolute.parent_path().string();
    }
    // an installation keeps its files in <prefix>/lib/saqut, a build tree beside the binary
    // a package keeps the libraries of the std modules in a folder of its own: lib/saqut is on the
    // search path of the binary (DT_RPATH), which would put them before the system's
    std::string compiler = findInstallation().libraryPath;
    if (!compiler.empty()) {
        compiler += "/ffi";
    } else {
        std::filesystem::path binary = std::filesystem::read_symlink("/proc/self/exe", failed);
        if (!failed)
            compiler = (binary.parent_path() / "lib").string();
    }
    return {program, compiler};
}

void searchLibrariesFor(const std::string &programPath) {
    LibrarySearch search = librarySearchFor(programPath);
    rt::setForeignSearchFolders(search.program, search.compiler);
}

} // namespace saqut::driver
