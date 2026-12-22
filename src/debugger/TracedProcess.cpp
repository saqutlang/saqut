// Starting and controlling the debuggee (TracedProcess.h).
#include "debugger/TracedProcess.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace saqut::debugger {

namespace {

struct Pipes {
    int output[2] = {-1, -1};
    int error[2] = {-1, -1};
    bool open() { return pipe2(output, O_CLOEXEC) == 0 && pipe2(error, O_CLOEXEC) == 0; }
    void closeAll() {
        for (int *descriptor : {&output[0], &output[1], &error[0], &error[1]})
            if (*descriptor >= 0)
                ::close(*descriptor), *descriptor = -1;
    }
};

std::vector<std::string> environmentOfChild(const std::vector<std::string> &additional) {
    std::vector<std::string> result;
    for (char **entry = environ; *entry != nullptr; ++entry)
        result.push_back(*entry);
    for (const std::string &value : additional) {
        std::string name = value.substr(0, value.find('=') + 1);
        std::erase_if(result, [&](const std::string &old) { return old.rfind(name, 0) == 0; });
        result.push_back(value);
    }
#ifdef SAQUT_ASAN_BUILD
    // LeakSanitizer attaches with ptrace itself and cannot under a tracer
    result.push_back("ASAN_OPTIONS=detect_leaks=0");
#endif
#ifdef SAQUT_TSAN_BUILD
    // the generated code is not instrumented under the debugger, so ThreadSanitizer cannot see
    // its reference counting and would report the runtime's frees as races
    result.push_back("TSAN_OPTIONS=report_bugs=0");
#endif
    return result;
}

std::vector<char *> pointers(std::vector<std::string> &strings) {
    std::vector<char *> result;
    for (std::string &string : strings)
        result.push_back(string.data());
    result.push_back(nullptr);
    return result;
}

// Between fork and exec: only async-signal-safe calls.
[[noreturn]] void becomeDebuggee(Pipes &pipes, const char *directory, char **arguments,
                                 char **environment) {
    setpgid(0, 0);
    int nothing = open("/dev/null", O_RDONLY);
    dup2(nothing, 0);
    dup2(pipes.output[1], 1);
    dup2(pipes.error[1], 2);
    syscall(SYS_close_range, 3u, ~0u, 0u); // no descriptor of the front process
    if (directory != nullptr && chdir(directory) != 0) {
        static const char message[] = "saqut: cannot enter the working directory\n";
        ssize_t ignored = write(2, message, sizeof message - 1);
        (void)ignored;
        _exit(2);
    }
    raise(SIGSTOP); // the tracer attaches here
    execve("/proc/self/exe", arguments, environment);
    _exit(127);
}

} // namespace

TracedProcess::~TracedProcess() {
    kill();
    if (waiter_.joinable())
        waiter_.join();
}

bool TracedProcess::start(const ProcessSpecification &specification, std::string &error) {
    std::vector<std::string> arguments = specification.arguments;
    arguments.insert(arguments.begin(), "saqut");
    std::vector<std::string> environment = environmentOfChild(specification.environment);
    std::vector<char *> argumentPointers = pointers(arguments);
    std::vector<char *> environmentPointers = pointers(environment);
    const char *directory =
        specification.workingDirectory.empty() ? nullptr : specification.workingDirectory.c_str();
    // "/proc/self/exe" in the child is this executable until it changes directory or execs
    Pipes pipes;
    if (!pipes.open()) {
        error = std::string("cannot create pipes: ") + std::strerror(errno);
        pipes.closeAll();
        return false;
    }
    pid_t child = fork();
    if (child == 0)
        becomeDebuggee(pipes, directory, argumentPointers.data(), environmentPointers.data());
    int status = 0;
    bool attached =
        child > 0 && waitpid(child, &status, WUNTRACED) == child && WIFSTOPPED(status) &&
        ptrace(PTRACE_SEIZE, child, nullptr, PTRACE_O_TRACECLONE | PTRACE_O_EXITKILL) == 0;
    if (!attached) {
        error = std::string("cannot trace the program: ") + std::strerror(errno);
        if (child > 0)
            ::kill(child, SIGKILL), waitpid(child, &status, 0);
        pipes.closeAll();
        return false;
    }
    process_ = child;
    alive_ = true;
    threads_[child] = {};
    close(pipes.output[1]);
    close(pipes.error[1]);
    output_.start(queue_, pipes.output[0], pipes.error[0]);
    waiter_ = std::thread([this] { waitLoop(); });
    ::kill(child, SIGCONT);
    return true;
}

// Every change of a thread of the debuggee's process group becomes an event.
void TracedProcess::waitLoop() {
    pid_t group = process_;
    for (;;) {
        int status = 0;
        pid_t thread = waitpid(-group, &status, __WALL);
        if (thread < 0 && errno == EINTR)
            continue;
        if (thread < 0)
            return; // no traced thread is left
        Event event;
        event.kind = Event::Kind::Wait;
        event.thread = thread;
        event.status = status;
        bool last = thread == group && (WIFEXITED(status) || WIFSIGNALED(status));
        queue_.push(std::move(event));
        if (last)
            return;
    }
}

Trace TracedProcess::decodeStop(pid_t thread, int status) {
    Trace trace;
    trace.thread = thread;
    int signal = WSTOPSIG(status);
    int what = status >> 16;
    TracedThread &traced = threads_[thread];
    traced.stopped = true;
    if (what == PTRACE_EVENT_CLONE) {
        unsigned long created = 0;
        ptrace(PTRACE_GETEVENTMSG, thread, nullptr, &created);
        threads_.try_emplace(static_cast<pid_t>(created));
        trace.kind = Trace::Kind::Cloned;
    } else if (what == PTRACE_EVENT_STOP) {
        trace.kind = Trace::Kind::Stopped;
    } else if (signal == SIGTRAP) {
        siginfo_t information{};
        ptrace(PTRACE_GETSIGINFO, thread, nullptr, &information);
        trace.kind = information.si_code == SI_KERNEL || information.si_code == TRAP_BRKPT
                         ? Trace::Kind::Breakpoint
                         : Trace::Kind::Stepped;
    } else {
        trace.kind = Trace::Kind::Signal;
        trace.signal = signal;
    }
    return trace;
}

Trace TracedProcess::decode(pid_t thread, int status) {
    if (WIFSTOPPED(status))
        return decodeStop(thread, status);
    Trace trace;
    trace.thread = thread;
    trace.kind = Trace::Kind::ThreadExit;
    threads_.erase(thread);
    if (thread == process_) {
        trace.kind = Trace::Kind::ProcessExit;
        trace.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        exitCode_ = trace.exitCode;
        alive_ = false;
        threads_.clear();
    }
    return trace;
}

void TracedProcess::stopAll() {
    for (auto &[thread, traced] : threads_)
        if (!traced.stopped)
            ptrace(PTRACE_INTERRUPT, thread, nullptr, nullptr);
    auto running = [this] {
        for (auto &entry : threads_)
            if (!entry.second.stopped)
                return true;
        return false;
    };
    while (alive_ && running()) {
        Event event = queue_.popWait();
        Trace trace = decode(event.thread, event.status);
        if (trace.kind == Trace::Kind::Breakpoint) {
            Registers registers;
            if (readRegisters(trace.thread, registers))
                writeProgramCounter(trace.thread, breakpointAddress(registers.pc()));
        } else if (trace.kind == Trace::Kind::Signal) {
            // a fault happens again when the instruction runs again; other signals are delivered
            bool fault = trace.signal == SIGSEGV || trace.signal == SIGBUS ||
                         trace.signal == SIGFPE || trace.signal == SIGILL;
            if (!fault && trace.signal != SIGSTOP)
                threads_[trace.thread].pendingSignal = trace.signal;
        }
    }
}

void TracedProcess::continueThread(pid_t thread) {
    TracedThread &traced = threads_[thread];
    ptrace(PTRACE_CONT, thread, nullptr, static_cast<long>(traced.pendingSignal));
    traced.pendingSignal = 0;
    traced.stopped = false;
}

bool TracedProcess::stepThread(pid_t thread) {
    for (int attempt = 0; attempt < 64; ++attempt) {
        if (!singleStep(thread, 0))
            return false;
        threads_[thread].stopped = false;
        Event event;
        Trace trace;
        do {
            event = queue_.popWait();
            trace = decode(event.thread, event.status);
        } while (alive_ && trace.thread != thread);
        if (!alive_ || trace.kind == Trace::Kind::ThreadExit)
            return false;
        if (trace.kind == Trace::Kind::Stepped)
            return true;
        if (trace.kind == Trace::Kind::Breakpoint) { // a trap that was still pending: not a step
            Registers registers;
            if (readRegisters(thread, registers))
                writeProgramCounter(thread, breakpointAddress(registers.pc()));
        }
        if (trace.kind == Trace::Kind::Signal && trace.signal != SIGCONT)
            return true; // the instruction faulted: it will report when the thread goes on
    }
    return false;
}

void TracedProcess::kill() {
    if (!alive_)
        return;
    ::kill(process_, SIGKILL);
    while (alive_) {
        Event event = queue_.popWait();
        decode(event.thread, event.status);
    }
}

bool TracedProcess::read(uint64_t address, void *buffer, size_t length) const {
    if (!alive_ || address == 0 || address + length < address)
        return false;
    iovec local{buffer, length};
    iovec remote{reinterpret_cast<void *>(address), length};
    return process_vm_readv(process_, &local, 1, &remote, 1, 0) == static_cast<ssize_t>(length);
}

std::string TracedProcess::readText(uint64_t address, size_t limit) const {
    std::string text;
    while (text.size() < limit) {
        char chunk[64];
        size_t wanted = std::min(sizeof chunk, limit - text.size());
        uint64_t at = address + text.size();
        wanted = std::min<size_t>(wanted, 4096 - at % 4096); // never past an unmapped page
        if (!read(at, chunk, wanted))
            break;
        size_t length = strnlen(chunk, wanted);
        text.append(chunk, length);
        if (length < wanted)
            break;
    }
    return text;
}

bool TracedProcess::writeByte(uint64_t address, uint8_t value, uint8_t *previous) {
    pid_t stopped = 0;
    for (auto &[thread, traced] : threads_)
        if (traced.stopped) {
            stopped = thread;
            break;
        }
    if (stopped == 0)
        return false;
    uint64_t aligned = address & ~uint64_t(7);
    errno = 0;
    long word = ptrace(PTRACE_PEEKTEXT, stopped, aligned, nullptr);
    if (errno != 0)
        return false;
    auto *bytes = reinterpret_cast<uint8_t *>(&word);
    if (previous != nullptr)
        *previous = bytes[address - aligned];
    bytes[address - aligned] = value;
    return ptrace(PTRACE_POKETEXT, stopped, aligned, word) == 0;
}

uint64_t TracedProcess::residentBytes() const {
    std::string path = "/proc/" + std::to_string(process_) + "/statm";
    std::FILE *file = alive_ ? std::fopen(path.c_str(), "r") : nullptr;
    if (file == nullptr)
        return 0;
    unsigned long long size = 0, resident = 0;
    int read = std::fscanf(file, "%llu %llu", &size, &resident);
    std::fclose(file);
    return read == 2 ? resident * static_cast<uint64_t>(sysconf(_SC_PAGESIZE)) : 0;
}

} // namespace saqut::debugger
