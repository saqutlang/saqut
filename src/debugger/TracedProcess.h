// The debuggee as a traced Linux process: starting it, its OS threads, stopping and continuing all
// of them, its memory. Every function but `start`'s helper threads runs on the engine's tracing
// thread (ptrace requires one tracer). It knows nothing about breakpoints or source code.
#pragma once

#include "debugger/ArchX86.h"
#include "debugger/ChildOutput.h"
#include "debugger/EventQueue.h"

#include <cstdint>
#include <map>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace saqut::debugger {

struct ProcessSpecification {
    std::vector<std::string> arguments; // argv after the program name of this executable
    std::string workingDirectory;
    std::vector<std::string> environment; // additional `NAME=value`
};

struct TracedThread {
    bool stopped = false;
    bool stepPast = false;  // it stopped at a breakpoint that was handled: lift it to go on
    int pendingSignal = 0;  // delivered when it continues
    bool faultSeen = false; // a fatal signal of it was already reported
};

// What one `waitpid` status means.
struct Trace {
    enum class Kind { Breakpoint, Stepped, Signal, Stopped, Cloned, ThreadExit, ProcessExit };
    Kind kind = Kind::Stopped;
    pid_t thread = 0;
    int signal = 0;
    int exitCode = 0;
};

class TracedProcess {
  public:
    explicit TracedProcess(EventQueue &queue) : queue_(queue) {}
    ~TracedProcess(); // kills and reaps a process that still lives

    // Starts this executable with `arguments`, traced, running towards its first trap.
    bool start(const ProcessSpecification &specification, std::string &error);
    bool alive() const { return alive_; }
    pid_t id() const { return process_; }
    int exitCode() const { return exitCode_; }
    std::map<pid_t, TracedThread> &threads() { return threads_; }
    ChildOutput &output() { return output_; }

    // Applies a wait status to the thread table.
    Trace decode(pid_t thread, int status);
    // Stops every running thread. Breakpoint traps met on the way are undone (the program counter
    // goes back), so that they happen again after the next continue.
    void stopAll();
    void continueThread(pid_t thread);
    // Executes one instruction of a stopped thread while the others stay stopped.
    bool stepThread(pid_t thread);
    void kill();

    bool read(uint64_t address, void *buffer, size_t length) const;
    template <typename Value> bool read(uint64_t address, Value &value) const {
        static_assert(std::is_trivially_copyable_v<Value>);
        return read(address, &value, sizeof value);
    }
    // A string of at most `limit` bytes that ends with NUL.
    std::string readText(uint64_t address, size_t limit = 512) const;
    // Replaces one byte of the code; needs a stopped thread.
    bool writeByte(uint64_t address, uint8_t value, uint8_t *previous);
    uint64_t residentBytes() const;

  private:
    void waitLoop();
    Trace decodeStop(pid_t thread, int status);

    EventQueue &queue_;
    ChildOutput output_;
    std::thread waiter_;
    std::map<pid_t, TracedThread> threads_;
    pid_t process_ = 0;
    bool alive_ = false;
    int exitCode_ = 0;
};

} // namespace saqut::debugger
