// Output paths of `build` (driver/OutputFile.h).
#include "driver/OutputFile.h"

#include "driver/InterruptCleanup.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace saqut::driver {

namespace fs = std::filesystem;

namespace {

fs::path directoryOf(const std::string &path) {
    fs::path parent = fs::path(path).parent_path();
    return parent.empty() ? fs::path(".") : parent;
}

bool refuse(const std::string &path, const char *why) {
    std::fprintf(stderr, "saqut: cannot write '%s': %s\n", path.c_str(), why);
    return false;
}

} // namespace

bool checkOutputPath(const std::string &path, const std::vector<std::string> &sources,
                     bool refuseSourceName) {
    std::error_code error;
    if (path.empty())
        return refuse(path, "the output name is empty");
    if (fs::is_directory(path, error))
        return refuse(path, "it is a directory");
    if (!fs::is_directory(directoryOf(path), error))
        return refuse(path, "its directory does not exist");
    bool sourceName = refuseSourceName && path.ends_with(".sqt");
    if (!fs::exists(path, error))
        return sourceName ? refuse(path, "it looks like a source file") : true;
    // renaming over a device or a pipe would replace it with a plain file
    if (!fs::is_regular_file(path, error))
        return refuse(path, "it is not a regular file");
    for (const std::string &source : sources) // mutation 462: a source file is overwritten
        if (compilerMutation() != 462 && fs::equivalent(path, source, error))
            return refuse(path, "it is a source file of the program");
    if (sourceName)
        return refuse(path, "it looks like a source file");
    return true;
}

BuildDirectory::~BuildDirectory() {
    std::error_code ignored;
    if (path_.empty())
        return;
    fs::remove_all(path_, ignored);
    keepOnInterrupt();
}

bool BuildDirectory::create(const std::string &output) {
    std::string pattern = (directoryOf(output) / ".saqut-build-XXXXXX").string();
    if (!makeInterruptSafeDirectory(pattern))
        return refuse(output, std::strerror(errno));
    path_ = pattern;
    return true;
}

} // namespace saqut::driver
