// See InterruptCleanup.h. Everything the handler calls is async-signal-safe.
#include "driver/InterruptCleanup.h"

#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace saqut::driver {

namespace {

constexpr int kMostDirectories = 4; // `bench` holds one and its build another
constexpr int kSignals[] = {SIGINT, SIGTERM, SIGHUP};

char gDirectories[kMostDirectories][PATH_MAX];
std::atomic<int> gCount{0};
pid_t gOwner = 0; // a forked child must not remove what its parent uses

// `struct linux_dirent64`, read with the system call: `readdir` allocates.
struct Entry {
    uint64_t inode;
    int64_t offset;
    unsigned short length;
    unsigned char type;
    char name[1];
};

void removeDirectory(const char *path) {
    // a child that was not signalled may still be writing: a few attempts
    for (int attempt = 0; attempt < 8; ++attempt) {
        int directory = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (directory < 0)
            return;
        alignas(Entry) char buffer[4096];
        long size = 0;
        while ((size = syscall(SYS_getdents64, directory, buffer, sizeof buffer)) > 0) {
            for (long at = 0; at < size;) {
                auto *entry = reinterpret_cast<Entry *>(buffer + at);
                at += entry->length;
                if (std::strcmp(entry->name, ".") != 0 && std::strcmp(entry->name, "..") != 0)
                    unlinkat(directory, entry->name, 0);
            }
        }
        close(directory);
        if (rmdir(path) == 0)
            return;
    }
}

void interrupted(int number) {
    if (getpid() == gOwner)
        for (int i = gCount.load(); i-- > 0;)
            removeDirectory(gDirectories[i]);
    rt::restoreTerminal(); // a program that `bench` runs may have made it raw
    std::signal(number, SIG_DFL);
    raise(number); // delivered when the handler returns
}

void installHandlers() {
    gOwner = getpid();
    for (int number : kSignals) {
        struct sigaction before{};
        sigaction(number, nullptr, &before);
        // mutation 773: a signal the caller ignores (`nohup`) ends the command again
        if (before.sa_handler == SIG_IGN && compilerMutation() != 773)
            continue;
        struct sigaction action{};
        action.sa_handler = interrupted;
        action.sa_flags = SA_RESTART;
        sigaction(number, &action, nullptr);
    }
}

void removeOnInterrupt(const std::string &directory) {
    int count = gCount.load();
    if (count >= kMostDirectories || directory.size() >= PATH_MAX)
        return;
    std::memcpy(gDirectories[count], directory.c_str(), directory.size() + 1);
    gCount.store(count + 1);
    static bool installed = false;
    if (!installed && compilerMutation() != 772) { // mutation 772: nothing handles the signal
        installHandlers();
        installed = true;
    }
}

} // namespace

bool makeInterruptSafeDirectory(std::string &pattern) {
    // a signal between making the directory and noting it would leave it behind: held back
    sigset_t held, before;
    sigemptyset(&held);
    for (int number : kSignals)
        sigaddset(&held, number);
    bool unguarded = compilerMutation() == 774; // mutation 774: not held back, the gap made wide
    if (!unguarded)
        pthread_sigmask(SIG_BLOCK, &held, &before);
    bool made = mkdtemp(pattern.data()) != nullptr;
    int error = errno;
    if (unguarded)
        usleep(200000);
    if (made)
        removeOnInterrupt(pattern);
    if (!unguarded)
        pthread_sigmask(SIG_SETMASK, &before, nullptr);
    errno = error;
    return made;
}

void keepOnInterrupt() {
    if (int count = gCount.load(); count > 0)
        gCount.store(count - 1);
}

} // namespace saqut::driver
