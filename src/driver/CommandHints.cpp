// What to say to a command line that names no usable file or command (driver/CommandHints.h).
#include "driver/CommandHints.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>

namespace saqut::driver {

int reportUnusableFile(const char *path) {
    if (::access(path, R_OK) != 0) {
        std::fprintf(stderr, "saqut: cannot open file '%s': %s\n", path, std::strerror(errno));
        return 2;
    }
    std::string renamed = std::filesystem::path(path).replace_extension(".sqt").string();
    std::fprintf(stderr, "saqut: '%s' is not a .sqt file (rename it to %s)\n", path,
                 renamed.c_str());
    return 2;
}

} // namespace saqut::driver
