// See LibraryFolders.h.
#include "driver/LibraryFolders.h"

#include "driver/Installation.h"
#include "runtime/foreign_library.h"

#include <filesystem>

namespace saqut::driver {

void searchLibrariesFor(const std::string &programPath) {
    std::error_code failed;
    std::string program;
    if (!programPath.empty()) {
        std::filesystem::path absolute = std::filesystem::absolute(programPath, failed);
        if (!failed)
            program = absolute.parent_path().string();
    }
    // an installation keeps its files in <prefix>/lib/saqut, a build tree beside the binary
    std::string compiler = findInstallation().libraryPath;
    if (compiler.empty()) {
        std::filesystem::path binary = std::filesystem::read_symlink("/proc/self/exe", failed);
        if (!failed)
            compiler = (binary.parent_path() / "lib").string();
    }
    rt::setForeignSearchFolders(program, compiler);
}

} // namespace saqut::driver
