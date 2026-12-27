// A program that is stopped from outside still gets its report (runtime/lab/Hooks.h). The handler
// only tells a thread of the lab; that thread writes, then ends the process the way it was asked.
#include "runtime/lab/Hooks.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

namespace saqut::rt::lab {

namespace {

int gAsked[2] = {-1, -1};   // a pipe: the handler writes, the thread reads
pid_t gMeasured = 0;        // a forked child ends as it would
constexpr int kExit = 0x80; // the byte is an exit code, not a signal

[[noreturn]] void endBy(int number) {
    restoreTerminal();
    signal(number, SIG_DFL);
    sigset_t one;
    sigemptyset(&one);
    sigaddset(&one, number);
    pthread_sigmask(SIG_UNBLOCK, &one, nullptr);
    raise(number);
    _exit(128 + number);
}

void waitToEnd() {
    unsigned char asked = 0;
    while (read(gAsked[0], &asked, 1) != 1) {
        if (errno != EINTR)
            return;
    }
    programEnding();
    if (asked & kExit) {
        restoreTerminal();
        _exit(asked & ~kExit);
    }
    endBy(asked);
}

bool tell(unsigned char what) {
    return gAsked[1] >= 0 && getpid() == gMeasured && write(gAsked[1], &what, 1) == 1;
}

} // namespace

void endingSignal(int number) {
    int saved = errno;
    signal(number, SIG_DFL); // a second one does not wait for the report
    if (!tell(static_cast<unsigned char>(number)))
        raise(number);
    errno = saved;
}

// `code` is below 128 or the status of a signal (128 + its number): 130 fits in seven bits less.
bool endFromThread(int code) { return code == 130 && tell(static_cast<unsigned char>(SIGINT)); }

void guardEndingSignals() {
    // mutation 1185: a stopped program leaves no report
    if (compilerMutation() == 1185 || pipe2(gAsked, O_CLOEXEC) != 0)
        return;
    gMeasured = getpid();
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &before);
    std::thread(waitToEnd).detach();
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    for (int number : {SIGTERM, SIGINT, SIGHUP, SIGQUIT}) {
        // mutation 1197: a closed terminal or a quit leaves no report
        if (compilerMutation() == 1197 && (number == SIGHUP || number == SIGQUIT))
            continue;
        struct sigaction old{};
        if (sigaction(number, nullptr, &old) != 0 || old.sa_handler != SIG_DFL)
            continue; // ignored ones stay so
        struct sigaction action{};
        action.sa_handler = endingSignal;
        action.sa_flags = SA_RESTART | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        sigaction(number, &action, nullptr);
    }
}

} // namespace saqut::rt::lab
