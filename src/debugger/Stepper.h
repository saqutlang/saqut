// The running step (step over, into, out): which temporary breakpoints it needs and what a hit of
// one means. A step belongs to a green thread and to one frame of it, told apart by the frame
// base, so recursion and a thread that moved to another OS thread are followed correctly.
#pragma once

#include "debugger/Breakpoints.h"
#include "debugger/Stack.h"

#include <cstdint>
#include <set>

namespace saqut::debugger {

class Stepper {
  public:
    enum class Kind { None, Entry, Over, Into, Out };

    Stepper(Breakpoints &breakpoints, const Symbols &symbols, const TracedProcess &process)
        : breakpoints_(breakpoints), symbols_(symbols), process_(process) {}

    bool active() const { return kind_ != Kind::None; }
    bool isEntry() const { return kind_ == Kind::Entry; }
    // Stops at the first statement of `main`.
    void startEntry(const Function &main);
    // `frames` is the stack of the green thread whose record is at `record`.
    void start(Kind kind, uint64_t record, const std::vector<RawFrame> &frames);
    // A thread stands on a site of the step: true when the step is done.
    bool hit(uint64_t record, const Registers &registers);
    void cancel();

  private:
    void placeLineSites();
    void place(uint64_t address);
    void skipDeeperFrame(uint64_t frameBase);
    bool atNewLine(uint64_t address) const;

    Breakpoints &breakpoints_;
    const Symbols &symbols_;
    const TracedProcess &process_;
    Kind kind_ = Kind::None;
    uint64_t record_ = 0;
    const Function *function_ = nullptr;
    uint64_t frameBase_ = 0;
    unsigned line_ = 0, file_ = 0;
    std::set<uint64_t> lineSites_, entrySites_;
    uint64_t returnSite_ = 0;
    uint64_t skipSite_ = 0, skipStack_ = 0; // back from a deeper call of the same function
};

} // namespace saqut::debugger
