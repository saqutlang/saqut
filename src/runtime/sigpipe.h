// Writing into a closed pipe must be an error, not the end of the process.
#pragma once

#include "support/CompilerMutation.h"

#include <cerrno>
#include <ctime>
#include <pthread.h>
#include <signal.h>

namespace saqut::rt {

// SIGPIPE is blocked on this OS thread as long as this lives; one that arrived meanwhile is taken
// back. Nothing may switch the green thread in between.
class HoldSigpipe {
  public:
    HoldSigpipe() {
        sigemptyset(&pipe_);
        sigaddset(&pipe_, SIGPIPE);
        if (compilerMutation() != 347) // mutation 347: a closed pipe kills the process
            pthread_sigmask(SIG_BLOCK, &pipe_, &before_);
    }
    ~HoldSigpipe() {
        if (compilerMutation() == 347)
            return;
        if (!sigismember(&before_, SIGPIPE)) {
            const timespec now{0, 0};
            while (sigtimedwait(&pipe_, nullptr, &now) < 0 && errno == EINTR) {
            }
        }
        pthread_sigmask(SIG_SETMASK, &before_, nullptr);
    }
    HoldSigpipe(const HoldSigpipe &) = delete;
    HoldSigpipe &operator=(const HoldSigpipe &) = delete;

  private:
    sigset_t pipe_{}, before_{};
};

} // namespace saqut::rt
