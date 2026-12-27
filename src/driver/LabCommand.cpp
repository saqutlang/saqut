// See LabCommand.h.
#include "driver/LabCommand.h"

#include "driver/InterruptCleanup.h"
#include "driver/SqtDriver.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <unistd.h>

namespace saqut::driver {

namespace {

int failure(const char *what) {
    std::fprintf(stderr, "saqut: %s: %s\n", what, std::strerror(errno));
    return 2;
}

// Builds in a directory of its own and returns the executable opened, the directory already gone:
// nothing is left behind however the program ends. -1: `code` says why.
int buildOpened(const char *path, const backend::JitOptions &options, const std::string &report,
                int &code) {
    std::error_code ignored;
    std::string directory =
        (std::filesystem::temp_directory_path(ignored) / "saqut-lab-XXXXXX").string();
    if (!makeInterruptSafeDirectory(directory)) {
        code = failure("cannot make a temporary directory");
        return -1;
    }
    std::string program = directory + "/program";
    int descriptor = -1;
    code = sqtBuildMeasured(path, options, program.c_str(), report);
    if (code == 0) {
        descriptor = open(program.c_str(), O_RDONLY | O_CLOEXEC);
        if (descriptor < 0)
            code = failure("cannot open the built program");
    }
    std::filesystem::remove_all(directory, ignored);
    keepOnInterrupt();
    return descriptor;
}

} // namespace

int labCommand(const char *path, const backend::JitOptions &options, const LabFiles &files,
               const std::vector<std::string> &arguments) {
    std::error_code failed;
    // absolute: the program may change its folder
    std::string report =
        files.report ? std::filesystem::absolute(files.report, failed).string() : std::string();
    // the measured program is told through its environment, which it forgets at once
    if (files.live)
        setenv("SAQUT_LAB_LIVE", std::filesystem::absolute(files.live, failed).c_str(), 1);
    else
        unsetenv("SAQUT_LAB_LIVE");
    int code = 0;
    int descriptor = buildOpened(path, options, report, code);
    if (descriptor < 0)
        return code;
    std::vector<char *> argv{const_cast<char *>(path)};
    for (const std::string &argument : arguments)
        argv.push_back(const_cast<char *>(argument.c_str()));
    argv.push_back(nullptr);
    std::fflush(stdout);
    fexecve(descriptor, argv.data(), environ);
    return failure("cannot start the built program");
}

} // namespace saqut::driver
