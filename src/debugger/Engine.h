// The implementation of `Debugger` (Debugger.h): one tracing thread that owns the debuggee. Calls
// of the interface are queued to it and waited for. Files: Engine.cpp (life cycle), EngineRun.cpp
// (running and stopping), EngineBreakpoints.cpp, EngineInspect.cpp (threads, stack, values).
#pragma once

#include "debugger/Breakpoints.h"
#include "debugger/Debuggee.h"
#include "debugger/Debugger.h"
#include "debugger/NativeFrames.h"
#include "debugger/RemoteRuntime.h"
#include "debugger/SourceIndex.h"
#include "debugger/Stack.h"
#include "debugger/Stepper.h"
#include "debugger/Symbols.h"
#include "debugger/TracedProcess.h"
#include "debugger/Values.h"

#include <future>
#include <map>
#include <memory>
#include <thread>

namespace saqut::debugger {

class Engine : public Debugger {
  public:
    explicit Engine(Listener &listener);
    ~Engine() override;

    bool launch(const LaunchOptions &options, std::string &error) override;
    std::vector<Breakpoint> setBreakpoints(const std::string &path,
                                           const std::vector<unsigned> &lines) override;
    void resume() override;
    void pause() override;
    void stepOver(uint64_t thread) override { step(Stepper::Kind::Over, thread); }
    void stepInto(uint64_t thread) override { step(Stepper::Kind::Into, thread); }
    void stepOut(uint64_t thread) override { step(Stepper::Kind::Out, thread); }
    void terminate() override;
    std::vector<Thread> threads() override;
    std::vector<Frame> stack(uint64_t thread) override;
    std::vector<Variable> locals(uint64_t frame) override;
    std::vector<Variable> children(uint64_t reference, uint64_t first, uint64_t count) override;
    std::optional<Variable> evaluate(uint64_t frame, const std::string &path,
                                     std::string &error) override;
    MemoryUse memoryUse() override;

  private:
    enum class State { Idle, Stopped, Running, Exited };

    // Everything that belongs to one debuggee.
    struct Session {
        explicit Session(EventQueue &queue)
            : process(queue), breakpoints(process), stepper(breakpoints, symbols, process) {}
        TracedProcess process;
        Breakpoints breakpoints;
        Symbols symbols;
        Stepper stepper;
        NativeFrames native;
        SourceIndex sources;
        DebuggeeInformation information{};
        std::unique_ptr<RemoteRuntime> runtime;
        std::unique_ptr<Values> values;
        std::string directory; // what relative paths of the program are relative to
        std::map<std::string, std::vector<int>> breakpointsOfFile;
        int nextBreakpoint = 1;
    };

    template <typename Function> auto call(Function function) {
        using Result = decltype(function());
        std::packaged_task<Result()> task(std::move(function));
        auto result = task.get_future();
        Event event;
        event.command = [&task] { task(); };
        queue_.push(std::move(event));
        return result.get();
    }

    void run(); // the tracing thread
    void handle(Event &event);
    void deliverOutput(Event &event);
    void flushOutput();

    bool launchNow(const LaunchOptions &options, std::string &error);
    bool waitForReady(std::string &error, uint64_t &informationAddress);
    bool loadProgram(uint64_t informationAddress, std::string &error);

    void resumeAll();
    void handleWait(pid_t thread, int status);
    void handleBreakpoint(pid_t thread);
    void handleSignal(const Trace &trace);
    void report(Stop stop, pid_t thread);
    void finishExit();
    void interrupt();
    void step(Stepper::Kind kind, uint64_t thread);
    void kill();

    std::vector<Breakpoint> placeBreakpoints(const std::string &path,
                                             const std::vector<unsigned> &lines);
    std::string absolutePath(const std::string &path) const;
    long fileOf(const Symbols &symbols, const std::string &path) const;

    std::vector<RawFrame> framesOf(const RemoteThread &thread);
    uint64_t greenThreadOf(pid_t thread);
    std::vector<Thread> listThreads();
    std::string waitingState(const RemoteThread &thread);
    std::vector<Frame> stackNow(uint64_t thread);
    std::vector<Variable> localsNow(uint64_t frame);
    void addLocal(std::vector<Variable> &result, const RawFrame &frame, const LocalVariable &local);
    void addCaptures(std::vector<Variable> &result, const RawFrame &frame,
                     const LocalVariable &environment);
    std::optional<Variable> evaluateNow(uint64_t frame, const std::string &path,
                                        std::string &error);

    Listener &listener_;
    EventQueue queue_;
    std::unique_ptr<Session> session_;
    std::vector<RawFrame> frames_; // handed out since the last stop; id = index + 1
    State state_ = State::Idle;
    bool quit_ = false;
    std::thread thread_;
};

} // namespace saqut::debugger
