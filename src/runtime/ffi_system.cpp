// The foreign functions of std/os.sqt, sys.sqt, terminal.sqt and time.sqt. What they ask the
// system for is answered from memory (/proc included), so they run on the green thread; only the
// user database, which may have to go over a network, is asked on the blocking pool.
#include "ForeignPrototypes.h"
#include "runtime/environment.h"
#include "runtime/ffi.h"
#include "runtime/ffi_file.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

// The whole of a short file of /proc; empty when it cannot be read.
std::string procText(const char *path) {
    File file(path, O_RDONLY);
    std::string text;
    char buffer[4096];
    for (ssize_t got; file.open() && (got = readSome(file.descriptor, buffer, sizeof buffer)) > 0;)
        text.append(buffer, static_cast<size_t>(got));
    return text;
}

// The bytes of a line `name:   n kB` of /proc/meminfo; 0 when there is none.
int64_t memoryLine(const char *name) {
    std::string text = "\n" + procText("/proc/meminfo");
    size_t at = text.find("\n" + std::string(name) + ":");
    if (at == std::string::npos)
        return 0;
    return std::strtoll(text.c_str() + at + std::strlen(name) + 2, nullptr, 10) * 1024;
}

struct UserJob final : BlockingJob {
    std::vector<std::string> name; // empty: the database has no entry for this user
    void run() override {
        std::vector<char> buffer(1 << 14);
        passwd entry{}, *found = nullptr;
        while (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) == ERANGE &&
               buffer.size() < (1 << 22))
            buffer.resize(buffer.size() * 2);
        if (found != nullptr)
            name.emplace_back(found->pw_name);
    }
};

int64_t clockNanos(clockid_t clock) {
    timespec time{};
    clock_gettime(clock, &time);
    return static_cast<int64_t>(time.tv_sec) * 1000000000 + time.tv_nsec;
}

} // namespace

extern "C" {

void *rt_os_name() {
    stackHeadroom();
    return makeString("linux");
}

void *rt_os_arch() {
    stackHeadroom();
    utsname names{};
    return makeString(uname(&names) == 0 ? names.machine : "unknown");
}

void *rt_os_hostname() {
    stackHeadroom();
    utsname names{};
    return makeString(uname(&names) == 0 ? names.nodename : "");
}

// `into` (an empty `string[]`) gets the name; false when there is none.
bool rt_os_user(void *into) {
    stackHeadroom();
    auto job = std::make_shared<UserJob>();
    runBlocking(job);
    fillStrings(into, job->name);
    return !job->name.empty();
}

int64_t rt_os_memory_total() {
    stackHeadroom();
    return memoryLine("MemTotal");
}

int64_t rt_os_memory_available() {
    stackHeadroom();
    return memoryLine("MemAvailable");
}

// The resident set, the second number of /proc/self/statm, in pages.
int64_t rt_os_process_memory() {
    stackHeadroom();
    std::string text = procText("/proc/self/statm");
    size_t space = text.find(' ');
    if (space == std::string::npos)
        return 0;
    return std::strtoll(text.c_str() + space, nullptr, 10) * sysconf(_SC_PAGESIZE);
}

bool rt_sys_env(void *name, void *into) {
    stackHeadroom();
    std::string_view wanted = stringBytes(name);
    // a name with `=` or a zero byte is no variable: the lookup would answer for another one
    if (compilerMutation() != 380 && // mutation 380: the name is looked up as it is
        (wanted.find('=') != std::string_view::npos || wanted.find('\0') != std::string_view::npos))
        return false;
    auto value = environmentValue(wanted);
    if (!value)
        return false;
    fillStrings(into, {*value});
    return true;
}

void rt_sys_args(void *into) {
    stackHeadroom();
    fillStrings(into, programArgs());
}

bool rt_terminal_is_tty() {
    stackHeadroom();
    return compilerMutation() == 381 || isatty(STDOUT_FILENO) == 1; // mutation 381: always a tty
}

bool rt_terminal_error_is_tty() {
    stackHeadroom();
    return isatty(STDERR_FILENO) == 1;
}

int64_t rt_time_now_millis() {
    stackHeadroom();
    return clockNanos(CLOCK_REALTIME) / 1000000;
}

int64_t rt_time_monotonic_nanos() {
    stackHeadroom();
    // mutation 382: the wall clock, which starts at 1970 and can be set back
    return clockNanos(compilerMutation() == 382 ? CLOCK_REALTIME : CLOCK_MONOTONIC);
}

} // extern "C"

// thread.threadCount(): generated code has `rt_thread_count` under that name already.
int64_t rt_thread_live() {
    stackHeadroom();
    return currentIsolate()->scheduler->liveThreads.load();
}

} // namespace saqut::rt
