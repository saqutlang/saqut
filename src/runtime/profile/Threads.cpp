// Which OS threads are sampled (K-146): every one the program has, each with a timer on its own CPU
// clock. The profiled program is linked with `--wrap=pthread_create` and `--wrap=sigaction`
// (driver/Linker.cpp), so the runtime itself knows nothing of the sampler.
#include "runtime/RuntimeFunctions.h"
#include "runtime/profile/Sampler.h"
#include "support/CompilerMutation.h"
#include "support/ProfileFormat.h"

#include <ctime>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

extern "C" {
int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __real_sigaction(int, const struct sigaction *, struct sigaction *);
int __wrap_sigaction(int, const struct sigaction *, struct sigaction *);
}

namespace saqut::rt {

namespace {

constexpr size_t kAlternateBytes = 64 * 1024;

// The alternate signal stack, the stack bounds and the timer of the calling OS thread, for as long
// as the object lives.
class ThreadSampling {
  public:
    ThreadSampling() {
        rememberStack();
        installStack();
        startTimer();
    }
    ThreadSampling(const ThreadSampling &) = delete;
    ~ThreadSampling() {
        if (armed_)
            timer_delete(timer_);
        if (memory_ != MAP_FAILED) {
            stack_t none{};
            none.ss_flags = SS_DISABLE;
            sigaltstack(&none, nullptr);
            munmap(memory_, kAlternateBytes);
        }
    }

  private:
    void rememberStack() {
        pthread_attr_t attributes;
        if (pthread_getattr_np(pthread_self(), &attributes) != 0)
            return;
        void *low = nullptr;
        size_t size = 0;
        if (pthread_attr_getstack(&attributes, &low, &size) == 0)
            sampler::setOsStack(low, size);
        pthread_attr_destroy(&attributes);
    }
    void installStack() {
        memory_ = mmap(nullptr, kAlternateBytes, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (memory_ == MAP_FAILED)
            return;
        stack_t stack{};
        stack.ss_sp = memory_;
        stack.ss_size = kAlternateBytes;
        sigaltstack(&stack, nullptr);
    }
    void startTimer() {
        sigevent event{};
        event.sigev_notify = SIGEV_THREAD_ID;
        event.sigev_signo = sampler::profileSignal();
        event._sigev_un._tid = static_cast<pid_t>(syscall(SYS_gettid));
        itimerspec period{};
        period.it_interval.tv_nsec = profile::kSampleIntervalNanos;
        // at once: the kernel fires a processor timer at its next tick, which lies anywhere in a
        // run. A first period of a whole interval would never see the start of a short run
        // mutation 1194: the first sample comes after a whole interval
        period.it_value.tv_nsec =
            compilerMutation() == 1194 ? profile::kSampleIntervalNanos : 1;
        armed_ =
            memory_ != MAP_FAILED && timer_create(CLOCK_THREAD_CPUTIME_ID, &event, &timer_) == 0;
        if (!armed_ || timer_settime(timer_, 0, &period, nullptr) != 0)
            sampler::countThreadFailure();
    }

    void *memory_ = MAP_FAILED;
    timer_t timer_{};
    bool armed_ = false;
};

struct Start {
    void *(*function)(void *);
    void *argument;
};

void *sampledThread(void *raw) {
    Start start = *static_cast<Start *>(raw);
    delete static_cast<Start *>(raw);
    ThreadSampling sampling;
    return start.function(start.argument);
}

} // namespace

// Called first in `main` of a profiled program.
extern "C" void rt_profile_start(const char *path) {
    if (sampler::open(path))
        static ThreadSampling first; // the OS thread of `main`, as long as the process
}

} // namespace saqut::rt

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attributes,
                          void *(*function)(void *), void *argument) {
    using namespace saqut::rt;
    // mutation 513: only the first OS thread is sampled
    if (!sampler::active() || saqut::compilerMutation() == 513)
        return __real_pthread_create(thread, attributes, function, argument);
    auto *start = new Start{function, argument};
    int error = __real_pthread_create(thread, attributes, sampledThread, start);
    if (error != 0)
        delete start;
    return error;
}

// The program may listen to any signal it is allowed to, the sampler's among them: its action is
// kept aside and the handler of the sampler passes what was sent on to it.
int __wrap_sigaction(int number, const struct sigaction *action, struct sigaction *before) {
    using namespace saqut::rt;
    if (!sampler::active() || number != sampler::profileSignal())
        return __real_sigaction(number, action, before);
    if (before)
        *before = sampler::programAction();
    if (action)
        sampler::programAction() = *action;
    return 0;
}
