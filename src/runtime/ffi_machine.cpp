// What std/os.sqt and std/sys.sqt ask about the machine and the program, apart from what is in
// ffi_system.cpp. The environment is the runtime's copy (environment.h).
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/environment.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

struct HomeJob final : BlockingJob {
    std::vector<std::string> directory; // empty: the user database has none
    void run() override {
        std::vector<char> buffer(1 << 14);
        passwd entry{}, *found = nullptr;
        while (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) == ERANGE &&
               buffer.size() < (1 << 22))
            buffer.resize(buffer.size() * 2);
        if (found != nullptr && found->pw_dir != nullptr && found->pw_dir[0] != '\0')
            directory.emplace_back(found->pw_dir);
    }
};

// 0, or why `name` cannot name a variable.
int nameError(std::string_view name) {
    if (name.empty() || name.find('=') != std::string_view::npos)
        return kErrorVariableName;
    return name.find('\0') != std::string_view::npos ? kErrorZeroVariable : 0;
}

} // namespace

extern "C" {

// `into` (an empty `string[]`) gets the home directory of the user database.
bool rt_os_home(void *into) {
    stackHeadroom();
    auto job = std::make_shared<HomeJob>();
    runBlocking(job);
    fillStrings(into, job->directory);
    return !job->directory.empty();
}

// Since the machine started, the time asleep included.
int64_t rt_os_uptime_millis() {
    stackHeadroom();
    timespec time{};
    clock_gettime(CLOCK_BOOTTIME, &time);
    return static_cast<int64_t>(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
}

void *rt_os_kernel_version() {
    stackHeadroom();
    utsname names{};
    return makeString(uname(&names) == 0 ? names.release : "unknown");
}

// `into` is an empty `double[]`; it stays empty when the system does not say.
void rt_os_load_average(void *into) {
    stackHeadroom();
    double loads[3];
    if (getloadavg(loads, 3) != 3)
        return;
    rt_array_reserve(into, 3);
    auto *array = static_cast<ArrayHeader *>(into);
    for (double load : loads)
        static_cast<double *>(array->data)[array->len++] = load;
}

int32_t rt_os_user_id() { return static_cast<int32_t>(getuid()); }

int32_t rt_os_group_id() { return static_cast<int32_t>(getgid()); }

// `names` and `values` are empty `string[]`.
void rt_sys_all_env(void *names, void *values) {
    stackHeadroom();
    std::vector<std::string> first, second;
    for (const std::string &entry : environmentSnapshot()) {
        size_t equals = entry.find('=');
        if (equals == std::string::npos || equals == 0)
            continue; // no variable: nothing could ask for it
        first.push_back(entry.substr(0, equals));
        second.push_back(entry.substr(equals + 1));
    }
    fillStrings(names, first);
    fillStrings(values, second);
}

bool rt_sys_set_env(void *name, void *value) {
    stackHeadroom();
    std::string_view wanted = stringBytes(name), text = stringBytes(value);
    int error = nameError(wanted);
    if (error == 0 && text.find('\0') != std::string_view::npos)
        error = kErrorZeroVariable;
    if (error == 0)
        setEnvironmentValue(wanted, text);
    setForeignError(error);
    return error == 0;
}

bool rt_sys_remove_env(void *name) {
    stackHeadroom();
    std::string_view wanted = stringBytes(name);
    int error = nameError(wanted);
    if (error == 0 && compilerMutation() != 959) // mutation 959: the variable stays
        removeEnvironmentValue(wanted);
    setForeignError(error);
    return error == 0;
}

// `into` (an empty `string[]`) gets the path of the program that runs.
bool rt_sys_executable_path(void *into) {
    stackHeadroom();
    char path[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", path, sizeof path);
    int error = length < 0 ? errno : length == sizeof path ? ENAMETOOLONG : 0;
    setForeignError(error);
    if (error == 0)
        fillStrings(into, {std::string(path, static_cast<size_t>(length))});
    return error == 0;
}

} // extern "C"

} // namespace saqut::rt
