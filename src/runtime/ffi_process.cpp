// The bodies of std/process.sqt (DECISIONS.md K-129, K-139). Children are started with
// `posix_spawn` (only async-signal-safe work between fork and exec), waited for through a pidfd
// on the descriptor watcher, never with `SIGCHLD`.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/abandon.h"
#include "runtime/environment.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/process.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "runtime/sigpipe.h"
#include "runtime/sources.h"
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
#include <sys/stat.h>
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

// `posix_spawn` of the program, trying the directories of `PATH` in order as `execvp` does.
int spawnSearched(pid_t &pid, std::vector<char *> &argv, std::vector<char *> &envp,
                  const std::string &path, const posix_spawn_file_actions_t &actions,
                  const posix_spawnattr_t &attributes) {
    std::string name = argv[0];
    if (name.empty())
        return ENOENT;
    if (name.find('/') != std::string::npos)
        return posix_spawn(&pid, name.c_str(), &actions, &attributes, argv.data(), envp.data());
    bool denied = false;
    for (const std::string &candidate : programCandidates(name, path)) {
        int error =
            posix_spawn(&pid, candidate.c_str(), &actions, &attributes, argv.data(), envp.data());
        if (error == EACCES)
            denied = true;
        else if (error != ENOENT && error != ENOTDIR)
            return error;
    }
    return denied ? EACCES : ENOENT;
}

std::vector<char *> pointers(std::vector<std::string> &strings) {
    std::vector<char *> all;
    for (std::string &text : strings)
        all.push_back(text.data());
    all.push_back(nullptr);
    return all;
}

int startChild(std::vector<std::string> &arguments, const SpawnSettings &settings, int in, int out,
               int err, pid_t &pid) {
    // mutation 951: the child gets the environment of the program, not the given one
    std::vector<std::string> environment = settings.environment && compilerMutation() != 951
                                               ? *settings.environment
                                               : environmentSnapshot();
    // mutation 954: what `setEnv` changed does not reach the child
    if (!settings.environment && compilerMutation() == 954) {
        environment.clear();
        for (char **entry = environ; *entry != nullptr; ++entry)
            environment.emplace_back(*entry);
    }
    std::vector<char *> argv = pointers(arguments), envp = pointers(environment);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    // mutation 952: the directory is ignored
    if (settings.directory && compilerMutation() != 952)
        posix_spawn_file_actions_addchdir_np(&actions, settings.directory->c_str());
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
    posix_spawnattr_setpgroup(&attributes, 0);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF |
                                              (settings.ownGroup ? POSIX_SPAWN_SETPGROUP : 0));

    // mutation 958: the program is searched in the `PATH` of this program
    std::string path = searchPath(compilerMutation() == 958 ? environmentSnapshot() : environment);
    int error = spawnSearched(pid, argv, envp, path, actions, attributes);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    return error;
}

// The child and, when it has a group of its own, what it started in it. Only while the child is
// not reaped: until then its number cannot belong to anything else.
void killChild(pid_t pid, bool ownGroup) {
    // mutation 950: what the child started lives on
    if (ownGroup && compilerMutation() != 950)
        kill(-pid, SIGKILL);
    kill(pid, SIGKILL);
}

// Whether the child has ended, without reaping it.
bool hasEnded(pid_t pid) {
    siginfo_t info{};
    return waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOHANG | WNOWAIT) == 0 &&
           info.si_pid != 0;
}

} // namespace

std::string searchPath(const std::vector<std::string> &environment) {
    for (const std::string &entry : environment)
        if (entry.starts_with("PATH="))
            return entry.substr(5);
    return "/bin:/usr/bin";
}

std::vector<std::string> programCandidates(const std::string &name, const std::string &path) {
    std::vector<std::string> all;
    for (size_t start = 0; start <= path.size();) {
        size_t end = std::min(path.find(':', start), path.size());
        std::string directory = path.substr(start, end - start);
        start = end + 1;
        all.push_back((directory.empty() ? "." : directory) + "/" + name);
    }
    return all;
}

void closeAndForget(int &descriptor) {
    if (descriptor >= 0)
        close(descriptor);
    descriptor = -1;
}

int spawnChild(std::vector<std::string> &arguments, bool withInput, const SpawnSettings &settings,
               Child &child) {
    // an inherited "ignore" would make the kernel reap the children itself; a handler of
    // `signals([SIGCHLD])` stays. mutation 955: it is replaced too
    struct sigaction current{};
    sigaction(SIGCHLD, nullptr, &current);
    if (current.sa_handler == SIG_IGN || compilerMutation() == 955)
        std::signal(SIGCHLD, SIG_DFL);

    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    int error = withInput ? makePipe(in, 1) : 0;
    if (error == 0)
        error = makePipe(out, 0);
    if (error == 0)
        error = makePipe(err, 0);
    if (error == 0)
        error = startChild(arguments, settings, in[0], out[1], err[1], child.pid);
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

// A timeout of `milliseconds` from now as a `nowNanos()` time; 0 is none.
int64_t deadlineIn(int milliseconds) {
    return milliseconds > 0 ? nowNanos() + int64_t{milliseconds} * 1000000 : kNoDeadline;
}

// On the watcher's thread: a child of a dead `exec` ended.
void reapAbandoned(int64_t ticket) {
    int pidfd = static_cast<int>(ticket >> 32);
    reapChild(static_cast<pid_t>(ticket & 0xffffffff));
    close(pidfd);
}

// One `exec`: the pipes and the pidfd in an epoll descriptor of its own, which the watcher waits
// for; so writing the input and reading both outputs happen at the same time.
class Exec : public Abandonable {
  public:
    Exec(std::string input, SpawnSettings settings, int timeout)
        : settings_(std::move(settings)), timeout_(timeout), input_(std::move(input)) {}
    ~Exec() override {
        if (child_.pid > 0 && !reaped_) {
            killChild(child_.pid, settings_.ownGroup);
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

    // The thread died while the child ran: the pipes close, the child is left to run and is
    // reaped when it ends (K-139).
    void abandon() override {
        if (epoll_ >= 0)
            closeDescriptor(epoll_);
        epoll_ = -1;
        closeAndForget(child_.in);
        closeAndForget(child_.out);
        closeAndForget(child_.err);
        if (child_.pid > 0 && !reaped_) {
            int64_t ticket = (static_cast<int64_t>(child_.pidfd) << 32) | child_.pid;
            if (watchOnce(child_.pidfd, reapAbandoned, ticket))
                child_.pidfd = -1;
        }
        child_.pid = -1; // no longer this object's to kill
        // the object itself stays with the dead frame: its buffers need not
        input_ = std::string();
        output[0] = std::string();
        output[1] = std::string();
    }

    int run(std::vector<std::string> &arguments, bool withInput) {
        if (int error = spawnChild(arguments, withInput, settings_, child_))
            return error;
        int64_t deadline = deadlineIn(timeout_);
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
            if (deadline != kNoDeadline && nowNanos() >= deadline)
                // a child that ended in time did not time out, however late this thread runs
                return hasEnded(child_.pid) ? finish() : kErrorTimedOut;
            epoll_event events[4];
            int count = epoll_wait(epoll_, events, 4, 0);
            if (count <= 0) {
                WaitResult waited = armDescriptor(epoll_, IoDirection::Read, deadline);
                if (waited == WaitResult::Ready)
                    waited = awaitDescriptor();
                if (waited != WaitResult::Ready && waited != WaitResult::TimedOut)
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

    SpawnSettings settings_;
    int timeout_;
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
    int pidfd = -1;                       // closed when the child was reaped
    int in = -1;                          // -1: closed by `input.close()`
    int out = -1, err = -1;               // until their channels take them
    int64_t outSource = 0, errSource = 0; // then these (sources.h)
    bool lostReader = false;              // `in` was closed because the child ended
    int code = 0;
    bool reaped = false;
    bool ownGroup = false;
    int timeout = 0;    // milliseconds; 0: none
    uint64_t timer = 0; // of the timeout, cancelled when the child was reaped
    bool timedOut = false;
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
    if (process.timer != 0)
        cancelScheduled(process.timer);
    // it may have ended by itself just before the timer killed it
    process.timedOut = process.timedOut && process.code == 128 + SIGKILL;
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

// On the watcher's thread: the timeout of a started process passed.
void timeIsUp(int64_t id) {
    std::lock_guard<std::mutex> lock(processes().lock);
    auto found = processes().byId.find(id);
    if (found == processes().byId.end())
        return;
    Running &process = found->second;
    tryReap(process); // one that ended in time did not time out
    if (process.reaped)
        return;
    process.timedOut = true;
    killChild(process.pid, process.ownGroup); // `childEnded` reaps it
}

int64_t startProcess(std::vector<std::string> &arguments, const SpawnSettings &settings,
                     int timeout, int &error) {
    Child child;
    error = spawnChild(arguments, true, settings, child);
    if (error != 0)
        return -1;
    int64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(processes().lock);
        id = ++processes().last;
        Running &process = processes().byId[id];
        process = {child.pid, child.pidfd, child.in, child.out, child.err};
        process.ownGroup = settings.ownGroup;
        process.timeout = timeout;
        if (timeout > 0)
            process.timer = scheduleAt(deadlineIn(timeout), timeIsUp, id);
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

// The exit code; -1 with the error, -2 when its timeout killed it.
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
            // mutation 956: a timeout looks like any kill
            if (process->reaped)
                return process->timedOut && compilerMutation() != 956 ? -2 : process->code;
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

// What the std wrapper handed over of a `ProcessOptions`. 0 or the error.
int settingsOf(void *directory, int32_t hasDirectory, void *names, void *values,
               int32_t hasEnvironment, int32_t timeout, SpawnSettings &into) {
    into.ownGroup = timeout > 0;
    if (hasDirectory != 0) {
        into.directory = stringBytes(directory);
        if (into.directory->find('\0') != std::string::npos)
            return kErrorZeroByte;
    }
    if (hasEnvironment == 0)
        return 0;
    auto *nameArray = static_cast<ArrayHeader *>(names);
    auto *valueArray = static_cast<ArrayHeader *>(values);
    into.environment.emplace();
    for (int64_t i = 0; i < nameArray->len; ++i) {
        std::string_view name = stringBytes(static_cast<void **>(nameArray->data)[i]);
        std::string_view value = stringBytes(static_cast<void **>(valueArray->data)[i]);
        if (name.empty() || name.find('=') != std::string_view::npos)
            return kErrorVariableName;
        if (name.find('\0') != std::string_view::npos || value.find('\0') != std::string_view::npos)
            return kErrorZeroVariable;
        // the last of two equal names counts
        std::string start = std::string(name) + "=";
        std::erase_if(*into.environment,
                      [&](const std::string &entry) { return entry.starts_with(start); });
        into.environment->push_back(start + std::string(value));
    }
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

// Whether a child can be started in `directory`; the reason is left for the error.
bool rt_process_directory(void *directory) {
    stackHeadroom();
    std::string path(stringBytes(directory));
    struct stat status{};
    int error = 0;
    if (path.find('\0') != std::string::npos)
        error = kErrorZeroByte;
    else if (stat(path.c_str(), &status) != 0)
        error = errno;
    else if (!S_ISDIR(status.st_mode))
        error = ENOTDIR;
    else if (access(path.c_str(), X_OK) != 0)
        error = errno;
    setForeignError(error);
    return error == 0;
}

// The exit code, -1 when it could not be run, -2 when the timeout killed it. `output` and
// `errorOutput` are empty `byte[]`.
int32_t rt_process_exec(void *program, void *args, void *input, int32_t hasInput, void *output,
                        void *errorOutput, void *directory, int32_t hasDirectory, void *names,
                        void *values, int32_t hasEnvironment, int32_t timeout) {
    stackHeadroom();
    std::string results[2];
    int code = 0, error = 0;
    try {
        std::vector<std::string> arguments;
        SpawnSettings settings;
        error = argumentsOf(program, args, arguments);
        if (error == 0)
            error = settingsOf(directory, hasDirectory, names, values, hasEnvironment, timeout,
                               settings);
        if (error == 0) {
            auto *array = static_cast<ArrayHeader *>(input);
            std::string bytes(static_cast<const char *>(array->data),
                              static_cast<size_t>(hasInput != 0 ? array->len : 0));
            auto exec = std::make_shared<Exec>(std::move(bytes), std::move(settings), timeout);
            AbandonGuard guard(exec);
            error = exec->run(arguments, hasInput != 0);
            results[0] = std::move(exec->output[0]);
            results[1] = std::move(exec->output[1]);
            code = exec->code;
        }
    } catch (const std::bad_alloc &) {
        error = ENOMEM;
    }
    setForeignError(error);
    if (error != 0)
        return error == kErrorTimedOut ? -2 : -1;
    fillBytes(output, results[0]); // every descriptor is closed: the allocation may end the thread
    fillBytes(errorOutput, results[1]);
    return code;
}

// The number of the process, -1 when it could not be started.
int64_t rt_process_start(void *program, void *args, void *directory, int32_t hasDirectory,
                         void *names, void *values, int32_t hasEnvironment, int32_t timeout) {
    stackHeadroom();
    int error = 0;
    int64_t id = -1;
    try {
        std::vector<std::string> arguments;
        SpawnSettings settings;
        error = argumentsOf(program, args, arguments);
        if (error == 0)
            error = settingsOf(directory, hasDirectory, names, values, hasEnvironment, timeout,
                               settings);
        if (error == 0)
            id = startProcess(arguments, settings, timeout, error);
        if (id > 0)
            resourceOpened(processAbandon, id);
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
    process->outSource = readChannelFrom(output, process->out, sample);
    process->errSource = readChannelFrom(errorOutput, process->err, sample);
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

} // extern "C"

void processAbandon(int64_t id) {
    int64_t outputs[2] = {0, 0};
    {
        std::lock_guard<std::mutex> lock(processes().lock);
        if (Running *process = find(id)) {
            // pipes that no channel has taken yet: the thread died between start and attach
            closeAndForget(process->out);
            closeAndForget(process->err);
            outputs[0] = process->outSource;
            outputs[1] = process->errSource;
        }
    }
    // the outputs first: a child that reads the end of its input finds them closed already
    for (int64_t source : outputs)
        sourceStop(source);
    rt_process_close_input(id);
}

extern "C" {

// The number of a started process; it stays after the process has ended.
int32_t rt_process_id_of(int64_t id) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    return process == nullptr ? 0 : process->pid;
}

bool rt_process_running(int64_t id) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    if (process == nullptr)
        return false;
    tryReap(*process);                                    // the watcher may not have got to it yet
    return !process->reaped || compilerMutation() == 953; // mutation 953: it never ends
}

// Through the pidfd, as `kill`: an ended child is left alone.
bool rt_process_signal(int64_t id, int32_t number) {
    stackHeadroom();
    int error = 0;
    {
        std::lock_guard<std::mutex> lock(processes().lock);
        Running *process = find(id);
        if (process == nullptr)
            error = ESRCH;
        else if (!process->reaped &&
                 syscall(SYS_pidfd_send_signal, process->pidfd, number, nullptr, 0) != 0)
            error = errno;
    }
    setForeignError(error);
    return error == 0;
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

// The timeout the process was started with, in milliseconds.
int32_t rt_process_timeout(int64_t id) {
    stackHeadroom();
    std::lock_guard<std::mutex> lock(processes().lock);
    Running *process = find(id);
    return process == nullptr ? 0 : process->timeout;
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
