// The debugger engine as the debug adapter (src/debugger/DebugAdapter.*) sees it; it knows nothing
// about the protocol. The program runs unoptimized in a child process that the engine traces with
// ptrace. A breakpoint is one replaced instruction byte, so a program runs at full speed until it
// stops; the runtime itself contains no debugger code.
//
// While the program is stopped every thread is stopped. "Thread" is always a saQut (green) thread:
// it may continue on another OS thread, and a step follows the saQut thread.
//
// Calls: any OS thread, one at a time; the engine hands them to its own tracing thread. Listener
// functions run on that tracing thread and must not call the engine back.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace saqut::debugger {

struct LaunchOptions {
    std::string program; // the .sqt entry file
    std::vector<std::string> arguments;
    std::string workingDirectory;         // empty: the adapter's own
    std::vector<std::string> environment; // additional `NAME=value`
    bool stopOnEntry = false;             // stop at the first line of main
};

enum class StopReason { Entry, Breakpoint, Step, Pause, Panic };

struct Stop {
    StopReason reason = StopReason::Breakpoint;
    uint64_t thread = 0;
    std::vector<int> breakpoints; // ids of the breakpoints hit
    std::string text;             // Panic: the panic message
};

struct Breakpoint {
    int id = 0;
    bool verified = false; // false: no code on or after this line in that function
    unsigned line = 0;     // the line it was moved to
    std::string message;   // why it is not verified
};

struct Thread {
    uint64_t id = 0;   // 1 is main
    std::string name;  // the spawned function
    std::string state; // "running", "waiting: receive", "waiting: mutex", "waiting: join", ...
};

struct Frame {
    uint64_t id = 0; // valid until the program continues
    std::string function;
    std::string path; // as the compiler was given it; `std/array.sqt` for the embedded files
    unsigned line = 0;
    unsigned column = 0;
    bool isStandard = false; // embedded std code: the editor shows it greyed out
};

struct Variable {
    std::string name;
    std::string type;          // saQut type text
    std::string value;         // one line: `42`, `"text"`, `Point {x = 1, y = 2}`, `int[3]`, `null`
    uint64_t children = 0;     // for children(); 0: none
    uint64_t indexedCount = 0; // an array's length: the editor asks for ranges
    uint64_t object = 0;       // of an array or a string: what `.length` is read from
    bool isString = false;
};

struct MemoryUse {
    uint64_t liveObjects = 0;
    uint64_t liveBytes = 0;     // of saQut objects
    uint64_t residentBytes = 0; // of the whole process
};

class Listener {
  public:
    virtual ~Listener() = default;
    virtual void stopped(const Stop &stop) = 0;
    virtual void output(const std::string &text, bool isError) = 0;
    virtual void exited(int code) = 0; // the last call
};

class Debugger {
  public:
    virtual ~Debugger() = default; // kills a running program

    // Compiles the program and loads it, stopped before its first instruction, so breakpoints can
    // be set. False with compile errors or the reason in `error`.
    virtual bool launch(const LaunchOptions &options, std::string &error) = 0;
    // Replaces every breakpoint of the file. Allowed while the program runs.
    virtual std::vector<Breakpoint> setBreakpoints(const std::string &path,
                                                   const std::vector<unsigned> &lines) = 0;
    virtual void resume() = 0;
    virtual void pause() = 0;
    virtual void stepOver(uint64_t thread) = 0;
    virtual void stepInto(uint64_t thread) = 0;
    virtual void stepOut(uint64_t thread) = 0;
    virtual void terminate() = 0;

    // While stopped:
    virtual std::vector<Thread> threads() = 0;
    virtual std::vector<Frame> stack(uint64_t thread) = 0;    // innermost first
    virtual std::vector<Variable> locals(uint64_t frame) = 0; // parameters first
    virtual std::vector<Variable> children(uint64_t reference, uint64_t first, uint64_t count) = 0;
    // A variable, field or element path (`a.items[3].name`); no calls and no operators.
    virtual std::optional<Variable> evaluate(uint64_t frame, const std::string &path,
                                             std::string &error) = 0;
    virtual MemoryUse memoryUse() = 0;
};

std::unique_ptr<Debugger> createDebugger(Listener &listener);

} // namespace saqut::debugger
