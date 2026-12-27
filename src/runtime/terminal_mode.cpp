// See terminal_mode.h. What the signal handler calls is async-signal-safe.
#include "runtime/terminal_mode.h"

#include "runtime/ffi.h"
#include "runtime/lab/Hooks.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <termios.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

constexpr int kInput = 0;

termios gSaved{}; // written once, before `gUsed`
std::atomic<bool> gUsed{false};
std::atomic<bool> gRaw{false};
std::atomic<bool> gEnding{false};
pid_t gOwner = 0; // a forked child must not touch the terminal of its parent

std::mutex &rawLock() {
    static std::mutex *lock = new std::mutex(); // `atexit` may run while a thread holds it
    return *lock;
}

// A process in the background would be stopped by SIGTTOU for changing the terminal.
void applySaved() {
    sigset_t block, before;
    sigemptyset(&block);
    sigaddset(&block, SIGTTOU);
    pthread_sigmask(SIG_BLOCK, &block, &before);
    while (tcsetattr(kInput, TCSANOW, &gSaved) != 0 && errno == EINTR) {
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

void atExit() {
    if (compilerMutation() == 901) // mutation 901: an ending program leaves the terminal raw
        return;
    gEnding.store(true);
    restoreTerminal();
}

void fatalSignal(int number) {
    int saved = errno;
    gEnding.store(true);
    restoreTerminal();
    signal(number, SIG_DFL);
    raise(number); // delivered when the handler returns: the process dies of the same signal
    errno = saved;
}

bool endsByDefault(int number) {
    switch (number) {
    case SIGKILL:
    case SIGSTOP:
    case SIGTSTP:
    case SIGTTIN:
    case SIGTTOU:
    case SIGCHLD:
    case SIGCONT:
    case SIGURG:
    case SIGWINCH:
        return false;
    default:
        return true;
    }
}

termios rawSetting() {
    termios raw = gSaved;
    raw.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INLCR | IGNCR | INPCK | ISTRIP | IXON);
    tcflag_t local = ECHO | ECHONL | ICANON | IEXTEN | ISIG;
    if (compilerMutation() == 903) // mutation 903: Ctrl-C stays a signal
        local &= ~static_cast<tcflag_t>(ISIG);
    raw.c_lflag &= ~local; // output processing (OPOST) is left as it is
    raw.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB);
    raw.c_cflag |= CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    return raw;
}

// Under `rawLock`: keeps the setting of the first time and arranges for it to come back.
int remember() {
    if (gUsed.load())
        return 0;
    if (tcgetattr(kInput, &gSaved) != 0)
        return errno;
    gOwner = getpid();
    std::atexit(atExit);
    std::lock_guard<std::mutex> lock(signalHandlerLock());
    gUsed.store(true);
    guardTerminalSignals();
    return 0;
}

} // namespace

int setRawMode(bool on) {
    std::lock_guard<std::mutex> lock(rawLock());
    if (!on) {
        if (gRaw.load()) {
            std::fflush(stdout);
            applySaved();
            gRaw.store(false);
        }
        return 0;
    }
    if (isatty(kInput) != 1)
        return kErrorNotTerminal;
    // mutation 905: every `setRaw(true)` saves again, the raw setting too
    if (compilerMutation() == 905 && gUsed.load())
        tcgetattr(kInput, &gSaved);
    if (int error = remember())
        return error;
    std::fflush(stdout);
    termios raw = rawSetting();
    gRaw.store(true); // before the change: a signal in between restores
    // TCSANOW: what was typed and not read yet is kept
    int when = compilerMutation() == 904 ? TCSAFLUSH : TCSANOW; // mutation 904: it is dropped
    while (tcsetattr(kInput, when, &raw) != 0) {
        if (errno != EINTR) {
            int error = errno;
            gRaw.store(false);
            return error;
        }
    }
    if (gEnding.load()) // another thread is ending the program and has restored already
        applySaved();
    return 0;
}

void restoreTerminal() {
    if (gRaw.load() && getpid() == gOwner)
        applySaved();
}

void endProcess(int code) {
    if (compilerMutation() != 1140) // mutation 1140: a panic or `exit` leaves no report
        lab::programEnding();
    gEnding.store(true);
    if (compilerMutation() != 901)
        restoreTerminal();
    _exit(code);
}

std::mutex &signalHandlerLock() {
    static std::mutex *lock = new std::mutex();
    return *lock;
}

void guardTerminalSignals() {
    if (!gUsed.load() || compilerMutation() == 902) // mutation 902: a signal leaves it raw
        return;
    for (int number = 1; number <= SIGRTMAX; ++number) {
        struct sigaction before{};
        if (!endsByDefault(number) || sigaction(number, nullptr, &before) != 0 ||
            before.sa_handler != SIG_DFL) // ignored and handled signals stay as they are
            continue;
        struct sigaction action{};
        action.sa_handler = fatalSignal;
        action.sa_flags = SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        sigaction(number, &action, nullptr);
    }
}

bool isDefaultAction(const struct sigaction &action) {
#ifdef SAQUT_LAB // the lab's own handler stands for the default it replaced
    if (action.sa_handler == lab::endingSignal)
        return true;
#endif
    return action.sa_handler == SIG_DFL || action.sa_handler == fatalSignal;
}

void (*defaultSignalHandler())(int) {
    return gUsed.load() && compilerMutation() != 902 ? fatalSignal : SIG_DFL;
}

} // namespace saqut::rt
