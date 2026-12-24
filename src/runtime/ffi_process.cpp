// The bodies of std/process.sqt (DECISIONS.md K-129, K-139). Children are started with
// `posix_spawn` (only async-signal-safe work between fork and exec), waited for through a pidfd
// on the descriptor watcher, never with `SIGCHLD`.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/process.h"
#include "runtime/rt.h"
#include "runtime/sigpipe.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <csignal>
#include <fcntl.h>
#include <mutex>
#include <new>
#include <spawn.h>
#include <string>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>

namespace saqut::rt {

namespace {

// A pipe whose two ends are `CLOEXEC` and above 2 (a program may run with a closed standard
// stream); `ours` (0 reads, 1 writes) is non blocking. 0 or the error.
int makePipe(int (&ends)[2], int ours) {
    // mutation 405: the ends are inherited by children that run at the same time
    bool leak = compilerMutation() == 405;
    if (pipe2(ends, leak ? 0 : O_CLOEXEC) != 0)
        return errno;
    for (int &end : ends) {
        if (end > 2)
            continue;
        int moved = fcntl(end, leak ? F_DUPFD : F_DUPFD_CLOEXEC, 3);
        if (moved < 0)
            return errno;
        close(end);
        end = moved;
    }
    if (fcntl(ends[ours], F_SETFL, O_NONBLOCK) != 0)
        return errno;
    return 0;
}

int startChild(std::vector<std::string> &arguments, int in, int out, int err, pid_t &pid) {
    std::vector<char *> argv;
    for (std::string &argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (in >= 0)
        posix_spawn_file_actions_adddup2(&actions, in, 0);
    else // no input was given: end of input at once
        posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, out, 1);
    posix_spawn_file_actions_adddup2(&actions, err, 2);
    // whatever else is open here is none of the child's business
    if (compilerMutation() != 405)
        posix_spawn_file_actions_addclosefrom_np(&actions, 3);

    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t none, defaults;
    sigemptyset(&none);
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE); // handled signals go back to the default by themselves
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

    int error = posix_spawnp(&pid, argv[0], &actions, &attributes, argv.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    return error;
}

} // namespace

void closeAndForget(int &descriptor) {
    if (descriptor >= 0)
        close(descriptor);
    descriptor = -1;
}

int spawnChild(std::vector<std::string> &arguments, bool withInput, Child &child) {
    // an inherited "ignore" would make the kernel reap the children itself
    static std::once_flag childSignal;
    std::call_once(childSignal, [] { std::signal(SIGCHLD, SIG_DFL); });

    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    int error = withInput ? makePipe(in, 1) : 0;
    if (error == 0)
        error = makePipe(out, 0);
    if (error == 0)
        error = makePipe(err, 0);
    if (error == 0)
        error = startChild(arguments, in[0], out[1], err[1], child.pid);
    closeAndForget(in[0]);
    closeAndForget(out[1]);
    closeAndForget(err[1]);
    if (error == 0) {
        child.pidfd = static_cast<int>(syscall(SYS_pidfd_open, child.pid, 0));
        if (child.pidfd < 0) { // not reaped yet, so the number still is this child
            error = errno;
            kill(child.pid, SIGKILL);
            reapChild(child.pid);
        }
    }
    if (error != 0) {
        closeAndForget(in[1]);
        closeAndForget(out[0]);
        closeAndForget(err[0]);
        return error;
    }
    child.in = in[1];
    child.out = out[0];
    child.err = err[0];
    return 0;
}

int reapChild(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return 0;
    if (WIFSIGNALED(status))
        // mutation 403: a killed child looks like one that succeeded
        return compilerMutation() == 403 ? 0 : 128 + WTERMSIG(status);
    return WEXITSTATUS(status);
}

namespace {

// One `exec`: the pipes and the pidfd in an epoll descriptor of its own, which the watcher waits
// for; so writing the input and reading both outputs happen at the same time.
class Exec {
  public:
    Exec(std::string input) : input_(std::move(input)) {}
    ~Exec() {
        if (child_.pid > 0 && !reaped_) {
            kill(child_.pid, SIGKILL);
            reapChild(child_.pid);
        }
        closeAndForget(child_.in);
        closeAndForget(child_.out);
        closeAndForget(child_.err);
        closeAndForget(child_.pidfd);
        if (epoll_ >= 0) // the watcher watched it: it is closed through the watcher
            closeDescriptor(epoll_);
    }
    Exec(const Exec &) = delete;
    Exec &operator=(const Exec &) = delete;

    int run(std::vector<std::string> &arguments, bool withInput) {
        if (int error = spawnChild(arguments, withInput, child_))
            return error;
        epoll_ = epoll_create1(EPOLL_CLOEXEC);
        if (epoll_ < 0)
            return errno;
        if (withInput && input_.empty())
            closeAndForget(child_.in);
        for (int descriptor : {child_.in, child_.out, child_.err, child_.pidfd}) {
            if (descriptor < 0)
                continue;
            epoll_event event{descriptor == child_.in ? EPOLLOUT : EPOLLIN, {}};
            event.data.fd = descriptor;
            if (epoll_ctl(epoll_, EPOLL_CTL_ADD, descriptor, &event) != 0)
                return errno;
        }
        while (!reaped_) {
            epoll_event events[4];
            int count = epoll_wait(epoll_, events, 4, 0);
            if (count <= 0) {
                if (waitForDescriptor(epoll_, IoDirection::Read) != WaitResult::Ready)
                    return EBADF;
                continue;
            }
            for (int i = 0; i < count && !reaped_; ++i)
                if (int error = serve(events[i].data.fd))
                    return error;
            rt_yield(); // a child that is always ready must not keep the worker to itself
        }
        return 0;
    }

    std::string output[2];
    int code = 0;

  private:
    int serve(int descriptor) {
        if (descriptor == child_.in) {
            feed();
            return 0;
        }
        if (descriptor == child_.out)
            return take(child_.out, output[0], kChunk) < 0 ? failure_ : 0;
        if (descriptor == child_.err)
            return take(child_.err, output[1], kChunk) < 0 ? failure_ : 0;
        return finish();
    }

    // As much input as fits; closed when all of it went out or nobody reads it any more.
    void feed() {
        HoldSigpipe hold;
        ssize_t count = write(child_.in, input_.data() + written_, input_.size() - written_);
        if (count > 0)
            written_ += static_cast<size_t>(count);
        bool broken = count < 0 && errno != EAGAIN && errno != EINTR;
        if (broken || written_ == input_.size())
            closeAndForget(child_.in); // closing takes it out of the epoll set
    }

    // One read of at most `limit` bytes; the pipe is closed at its end. Bytes read, 0 for none,
    // -1 with `failure_` set.
    ssize_t take(int &descriptor, std::string &into, size_t limit) {
        char buffer[kChunk];
        ssize_t count = read(descriptor, buffer, std::min(limit, sizeof buffer));
        if (count > 0) {
            if (into.size() + static_cast<size_t>(count) > static_cast<size_t>(kMaxArrayLength)) {
                failure_ = kErrorOutputTooLarge;
                return -1;
            }
            into.append(buffer, static_cast<size_t>(count));
            return count;
        }
        if (count == 0)
            closeAndForget(descriptor);
        else if (errno != EAGAIN && errno != EINTR) {
            failure_ = errno;
            return -1;
        }
        return 0;
    }

    // The child ended: what it left in the pipes is taken, and no more. A grandchild may hold a
    // pipe open for ever.
    int finish() {
        code = reapChild(child_.pid);
        reaped_ = true;
        int *pipes[2] = {&child_.out, &child_.err};
        for (int i = 0; i < 2; ++i) {
            int left = 0;
            if (*pipes[i] < 0 || ioctl(*pipes[i], FIONREAD, &left) != 0)
                continue;
            // mutation 402: what is still in the pipe at the exit is lost
            while (left > 0 && *pipes[i] >= 0 && compilerMutation() != 402) {
                ssize_t count = take(*pipes[i], output[i], static_cast<size_t>(left));
                if (count < 0)
                    return failure_;
                if (count == 0)
                    break;
                left -= static_cast<int>(count);
            }
        }
        return 0;
    }

    static constexpr size_t kChunk = 16 * 1024; // on the stack of a green thread

    Child child_;
    int epoll_ = -1;
    bool reaped_ = false;
    std::string input_;
    size_t written_ = 0;
    int failure_ = 0;
};

// A process started by `startProcess`; the number in `Process` finds it. Entries stay: `wait` and
// `kill` work for as long as the program runs.
struct Running {
    pid_t pid = -1;
    int pidfd = -1;          // closed when the child was reaped
    int in = -1;             // -1: closed by `input.close()`
    int out = -1, err = -1;  // until their channels take them
    bool lostReader = false; // `in` was closed because the child ended
    int code = 0;
    bool reaped = false;
};

struct Processes {
    std::mutex lock;
    std::unordered_map<int64_t, Running> byId;
    int64_t last = 0;
};
Processes &processes() { // never destroyed: the watcher thread may reap while the program ends
    static Processes *instance = new Processes();
    return *instance;
}

// Under the lock: takes the exit code of an ended child, so that no zombie stays, and wakes those
// who wait for it.
void tryReap(Running &process) {
    if (process.reaped)
        return;
    siginfo_t info{};
    if (waitid(P_PID, static_cast<id_t>(process.pid), &info, WEXITED | WNOHANG | WNOWAIT) != 0 ||
        info.si_pid == 0)
        return;
    process.code = reapChild(process.pid);
    process.reaped = true;
    closeDescriptor(process.pidfd);
    process.pidfd = -1;
    // nobody will close an input that is never used again; mutation 766: it stays open
    if (process.in >= 0 && compilerMutation() != 766) {
        closeDescriptor(process.in); // wakes a `write` that waits for room
        process.in = -1;
        process.lostReader = true;
    }
}

// On the watcher's thread: the child ended, whether or not somebody calls `wait`.
void childEnded(int64_t ticket) {
    int own = static_cast<int>(ticket >> 32);
    int64_t id = ticket & 0xffffffff;
    {
        std::lock_guard<std::mutex> lock(processes().lock);
        auto found = processes().byId.find(id);
        if (found != processes().byId.end())
            tryReap(found->second);
    }
    close(own);
}

int64_t startProcess(std::vector<std::string> &arguments, int &error) {
    Child child;
    error = spawnChild(arguments, true, child);
    if (error != 0)
        return -1;
    int64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(processes().lock);
        id = ++processes().last;
        processes().byId[id] = {child.pid, child.pidfd, child.in, child.out, child.err, 0, false};
    }
    // a second descriptor of the same process: the first one is watched by the threads that wait
    int own = fcntl(child.pidfd, F_DUPFD_CLOEXEC, 3);
    // mutation 408: nobody reaps a child that is not waited for
    if (own >= 0 && compilerMutation() != 408 &&
        !watchOnce(own, childEnded, (static_cast<int64_t>(own) << 32) | id))
        close(own);
    return id;
}

// Under the lock.
Running *find(int64_t id) {
    auto found = processes().byId.find(id);
    return found == processes().byId.end() ? nullptr : &found->second;
}

// All of `data` into the input of the child, parking while the pipe is full. 0 or the error.
int writeInput(int64_t id, const std::string &data) {
    size_t written = 0;
    while (written < data.size()) {
        {
            std::lock_guard<std::mutex> lock(processes().lock);
            Running *process = find(id);
            if (process == nullptr)
                return ESRCH;
            if (process->in < 0) // an ended child fails a write as its pipe did: `EPIPE`
                return process->lostReader && compilerMutation() != 767 ? EPIPE : kErrorInputClosed;
            HoldSigpipe hold;
            ssize_t count = write(process->in, data.data() + written, data.size() - written);
            if (count >= 0) {
                written += static_cast<size_t>(count);
                continue;
            }
            if (errno != EAGAIN && errno != EINTR)
                return errno;
            if (armDescriptor(process->in, IoDirection::Write) != WaitResult::Ready)
                return EBADF;
        }
        awaitDescriptor();
    }
    return 0;
}

// The exit code; -1 with the error.
int waitFor(int64_t id, int &error) {
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(processes().lock);
            Running *process = find(id);
            if (process == nullptr) {
                error = ESRCH;
                return -1;
            }
            tryReap(*process);
            if (process->reaped)
                return process->code;
            WaitResult armed = armDescriptor(process->pidfd, IoDirection::Read);
            if (armed != WaitResult::Ready) {
                error = EBADF;
                return -1;
            }
        }
        awaitDescriptor();
    }
}

// The program and its arguments as C++ strings, copied before anything parks. 0 or the error.
int argumentsOf(void *program, void *args, std::vector<std::string> &into) {
    auto *array = static_cast<ArrayHeader *>(args);
    into.emplace_back(stringBytes(program));
    for (int64_t i = 0; i < array->len; ++i)
        into.emplace_back(stringBytes(static_cast<void **>(array->data)[i]));
    for (const std::string &argument : into)
        // mutation 401: the argument is cut at its zero byte and the program runs
        if (argument.find('\0') != std::string::npos && compilerMutation() != 401)
            return kErrorZeroArgument;
    return 0;
}

} // namespace

extern "C" {

int32_t rt_process_pid() { return getpid(); }

// Empty: it failed.
void *rt_process_cwd() {
    stackHeadroom();
    char path[PATH_MAX];
    bool known = getcwd(path, sizeof path) != nullptr;
    setForeignError(known ? 0 : errno);
    return makeString(known ? path : "");
}

bool rt_process_chdir(void *path) {
    stackHeadroom();
    std::string text(stringBytes(path));
    int error = text.find('\0') != std::string::npos ? kErrorZeroByte
                : chdir(text.c_str()) == 0           ? 0
                                                     : errno;
    setForeignError(error);
    return error == 0;
}

// The exit code, -1 when it could not be run. `output` and `errorOutput` are empty `byte[]`.
int32_t rt_process_exec(void *program, void *args, void *input, int32_t hasInput, void *output,
                        void *errorOutput) {
    stackHeadroom();
    std::string results[2];
    int code = 0, error = 0;
    try {
        std::vector<std::string> arguments;
        error = argumentsOf(program, args, arguments);
        if (error == 0) {
            auto *array = static_cast<ArrayHeader *>(input);
            std::string bytes(static_cast<const char *>(array->data),
                              static_cast<size_t>(hasInput != 0 ? array->len : 0));
            Exec exec(std::move(bytes));
            error = exec.run(arguments, hasInput != 0);
            results[0] = std::move(exec.output[0]);
            results[1] = std::move(exec.output[1]);
            code = exec.code;
        }
    } catch (const std::bad_alloc &) {
        error = ENOMEM;
    }
    setForeignError(error);
    if (error != 0)
        return -1;
    fillBytes(output, results[0]); // every descriptor is closed: the allocation may end the thread
    fillBytes(errorOutput, results[1]);
    return code;
}

// The number of the process, -1 when it could not be started.
int64_t rt_process_start(void *program, void *args) {
    stackHeadroom();
    int error = 0;
    int64_t id = -1;
    try {
        std::vector<std::string> arguments;
        error = argumentsOf(program, args, arguments);
        if (error == 0)
            id = startProcess(arguments, error);
    } catch (const std::bad_alloc &) {
        error = ENOMEM;
    }
    setForeignError(error);
    return id;
}

// Hands the two output pipes to the channels of the new `Process`.
void rt_process_attach(int64_t id, void *output, void *errorOutput, void *sample) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    if (process == nullptr || process->out < 0)
        return;
    readChannelFrom(output, process->out, sample);
    readChannelFrom(errorOutput, process->err, sample);
    process->out = process->err = -1;
}

bool rt_process_write(int64_t id, void *data) {
    stackHeadroom();
    int error = 0;
    try {
        auto *array = static_cast<ArrayHeader *>(data);
        std::string bytes(static_cast<const char *>(array->data), static_cast<size_t>(array->len));
        error = writeInput(id, bytes);
    } catch (const std::bad_alloc &) {
        error = ENOMEM;
    }
    setForeignError(error);
    return error == 0;
}

void rt_process_close_input(int64_t id) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    if (process == nullptr)
        return;
    process->lostReader = false; // the program closed it: that is what a write reports
    if (process->in < 0)
        return;
    closeDescriptor(process->in); // wakes a `write` that waits for room
    process->in = -1;
}

// Through the pidfd: once the child is reaped its number may belong to another process.
void rt_process_kill(int64_t id) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    if (process != nullptr && !process->reaped &&
        compilerMutation() != 407) // mutation 407: nothing
        syscall(SYS_pidfd_send_signal, process->pidfd, SIGKILL, nullptr, 0);
}

int32_t rt_process_wait(int64_t id) {
    stackHeadroom();
    int error = 0;
    int code = waitFor(id, error);
    setForeignError(error);
    return code;
}

} // extern "C"

} // namespace saqut::rt
