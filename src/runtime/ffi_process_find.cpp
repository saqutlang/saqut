// What std/process.sqt asks about processes it did not start: signals by number, the parent, where
// a program is.
#include "ForeignPrototypes.h"
#include "runtime/blocking.h"
#include "runtime/environment.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/process.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

// A file system that does not answer must not keep a worker.
struct FindJob final : BlockingJob {
    std::vector<std::string> candidates, found;
    void run() override {
        for (const std::string &candidate : candidates) {
            struct stat status{};
            // mutation 957: a file that cannot be run is a program too
            if (stat(candidate.c_str(), &status) == 0 && S_ISREG(status.st_mode) &&
                (compilerMutation() == 957 ||
                 faccessat(AT_FDCWD, candidate.c_str(), X_OK, AT_EACCESS) == 0)) {
                found.push_back(candidate);
                return;
            }
        }
    }
};

} // namespace

extern "C" {

// The wrapper has refused numbers that are not positive: they would reach whole groups.
bool rt_process_send_signal(int32_t pid, int32_t number) {
    stackHeadroom();
    int error = pid <= 0 ? EINVAL : kill(pid, number) == 0 ? 0 : errno;
    setForeignError(error);
    return error == 0;
}

int32_t rt_process_parent_pid() { return getppid(); }

// `into` (an empty `string[]`) gets the path; false when there is none.
bool rt_process_find(void *name, void *into) {
    stackHeadroom();
    std::string wanted(stringBytes(name));
    if (wanted.empty() || wanted.find('\0') != std::string::npos)
        return false;
    auto job = std::make_shared<FindJob>();
    if (wanted.find('/') != std::string::npos)
        job->candidates = {wanted};
    else
        job->candidates = programCandidates(wanted, searchPath(environmentSnapshot()));
    runBlocking(job);
    fillStrings(into, job->found);
    return !job->found.empty();
}

} // extern "C"

} // namespace saqut::rt
