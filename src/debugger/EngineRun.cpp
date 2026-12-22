// Running the debuggee and stopping it (Engine.h): breakpoints hit, panics, faults, pause, steps.
#include "debugger/Engine.h"

#include "runtime/rt.h"

#include <csignal>
#include <sys/ptrace.h>

namespace saqut::debugger {

namespace {

bool isFault(int signal) {
    return signal == SIGSEGV || signal == SIGBUS || signal == SIGFPE || signal == SIGILL;
}

} // namespace

void Engine::resume() {
    call([this] {
        if (state_ == State::Stopped)
            resumeAll();
    });
}

void Engine::resumeAll() {
    frames_.clear();
    session_->values->clear();
    TracedProcess &process = session_->process;
    std::vector<pid_t> standing;
    for (auto &[thread, traced] : process.threads())
        if (traced.stepPast)
            standing.push_back(thread);
    for (pid_t thread : standing) {
        if (!process.alive() || process.threads().count(thread) == 0)
            continue;
        process.threads()[thread].stepPast = false;
        session_->breakpoints.stepPast(thread);
    }
    if (!process.alive()) {
        finishExit();
        return;
    }
    state_ = State::Running;
    for (auto &[thread, traced] : process.threads())
        if (traced.stopped)
            process.continueThread(thread);
}

void Engine::handleWait(pid_t thread, int status) {
    TracedProcess &process = session_->process;
    if (!process.alive())
        return;
    Trace trace = process.decode(thread, status);
    switch (trace.kind) {
    case Trace::Kind::ProcessExit:
        finishExit();
        break;
    case Trace::Kind::ThreadExit:
        break;
    case Trace::Kind::Breakpoint:
        if (state_ == State::Running)
            handleBreakpoint(trace.thread);
        break;
    case Trace::Kind::Signal:
        if (state_ == State::Running)
            handleSignal(trace);
        break;
    default: // a new thread, or one that was stopped by us earlier
        if (state_ == State::Running)
            process.continueThread(trace.thread);
        break;
    }
}

void Engine::handleBreakpoint(pid_t thread) {
    Session &session = *session_;
    Registers registers;
    if (!readRegisters(thread, registers))
        return;
    uint64_t address = breakpointAddress(registers.pc());
    const Site *site = session.breakpoints.find(address);
    if (site == nullptr) {
        // Either a removed breakpoint of ours whose trap was still pending when the thread was
        // interrupted (the byte is back: run it), or an `int3` of the program
        uint8_t instruction = 0;
        if (session.process.read(address, instruction) && instruction != kBreakpointByte)
            writeProgramCounter(thread, address);
        else
            session.process.threads()[thread].pendingSignal = SIGTRAP;
        session.process.continueThread(thread);
        return;
    }
    writeProgramCounter(thread, address);
    registers.value[Registers::kPc] = address;
    session.process.stopAll();
    if (!session.process.alive()) {
        finishExit();
        return;
    }
    session.process.threads()[thread].stepPast = true;
    Stop stop;
    if (site->panic) {
        stop.reason = StopReason::Panic;
        std::string where = argument(registers, 1) != 0
                                ? session.process.readText(argument(registers, 1))
                                : "<unknown>";
        stop.text = std::string(rt::panicMessage(static_cast<int32_t>(argument(registers, 0)))) +
                    " at " + where + ":" +
                    std::to_string(static_cast<int32_t>(argument(registers, 2))) + ":" +
                    std::to_string(static_cast<int32_t>(argument(registers, 3)));
        report(std::move(stop), thread);
    } else if (!site->breakpoints.empty()) {
        stop.reason = StopReason::Breakpoint;
        stop.breakpoints.assign(site->breakpoints.begin(), site->breakpoints.end());
        report(std::move(stop), thread);
    } else {
        auto green = session.runtime->threadOfStack(registers.stackPointer());
        bool entry = session.stepper.isEntry();
        if (session.stepper.active() && session.stepper.hit(green ? green->record : 0, registers)) {
            stop.reason = entry ? StopReason::Entry : StopReason::Step;
            report(std::move(stop), thread);
        } else
            resumeAll();
    }
}

// A memory fault is reported like a panic (the guard region below a stack: stack overflow); when
// the program goes on, the signal reaches its handler.
void Engine::handleSignal(const Trace &trace) {
    Session &session = *session_;
    TracedThread &traced = session.process.threads()[trace.thread];
    if (trace.signal != SIGSTOP)
        traced.pendingSignal = trace.signal;
    if (!isFault(trace.signal) || traced.faultSeen) {
        session.process.continueThread(trace.thread);
        return;
    }
    siginfo_t information{};
    ptrace(PTRACE_GETSIGINFO, trace.thread, nullptr, &information);
    uint64_t address = reinterpret_cast<uint64_t>(information.si_addr);
    Registers registers;
    readRegisters(trace.thread, registers);
    auto green = session.runtime->threadOfStack(registers.stackPointer());
    if (!green) // the signal stack: the thread of the faulting address
        green = session.runtime->threadOfStack(address);
    bool overflow = green && address >= green->guardLow && address < green->guardHigh;
    // a second fault that is not an overflow is the handler giving up: deliver it
    traced.faultSeen = !overflow;
    session.process.stopAll();
    Stop stop;
    stop.reason = StopReason::Panic;
    char text[64];
    std::snprintf(text, sizeof text, "memory fault at address 0x%llx",
                  static_cast<unsigned long long>(address));
    stop.text = overflow ? rt::panicMessage(rt::PANIC_STACK_OVERFLOW) : std::string(text);
    report(std::move(stop), trace.thread);
}

uint64_t Engine::greenThreadOf(pid_t thread) {
    Registers registers;
    if (!readRegisters(thread, registers))
        return 0;
    auto green = session_->runtime->threadOfStack(registers.stackPointer());
    return green ? green->id : 0;
}

void Engine::report(Stop stop, pid_t thread) {
    session_->stepper.cancel();
    state_ = State::Stopped;
    frames_.clear();
    session_->values->clear();
    session_->native.reset(session_->process);
    stop.thread = greenThreadOf(thread);
    if (stop.thread == 0)
        stop.thread = 1;
    flushOutput();
    listener_.stopped(stop);
}

void Engine::pause() {
    call([this] { interrupt(); });
}

void Engine::interrupt() {
    if (state_ != State::Running)
        return;
    TracedProcess &process = session_->process;
    process.stopAll();
    if (!process.alive()) {
        finishExit();
        return;
    }
    session_->native.reset(process);
    // the thread to show: one that runs the program's code
    pid_t chosen = 0;
    for (auto &[thread, traced] : process.threads()) {
        Registers registers;
        if (!readRegisters(thread, registers))
            continue;
        auto green = session_->runtime->threadOfStack(registers.stackPointer());
        if (green &&
            !walkStack(process, session_->symbols, session_->native, registers, 1).frames.empty()) {
            chosen = thread;
            break;
        }
    }
    Stop stop;
    stop.reason = StopReason::Pause;
    report(std::move(stop), chosen != 0 ? chosen : process.id());
}

void Engine::step(Stepper::Kind kind, uint64_t id) {
    call([this, kind, id] {
        if (state_ != State::Stopped)
            return;
        session_->native.reset(session_->process);
        if (auto thread = session_->runtime->thread(id))
            session_->stepper.start(kind, thread->record, framesOf(*thread));
        resumeAll();
    });
}

} // namespace saqut::debugger
