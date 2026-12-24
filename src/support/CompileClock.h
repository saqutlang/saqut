// Where the time of one compilation goes (`bench --profile`, K-152). Off unless a CompileClock is
// alive: then every StageTimer adds the time of its scope to its stage. One compilation at a time,
// on one thread; stages do not nest.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>

namespace saqut {

enum class CompileStage {
    Parse,
    Check,
    Lower,
    Translate,
    Optimize,
    MachineCode,
    Link,
    Count,
};

// The names `bench --profile` and `build --trace` report the stages by.
inline constexpr std::array<const char *, static_cast<size_t>(CompileStage::Count)> kStageNames = {
    "read and parse", "type check",   "HeavyIR, LightIR", "to LLVM IR",
    "LLVM optimize",  "machine code", "link"};

class CompileClock {
  public:
    CompileClock() { active() = this; }
    CompileClock(const CompileClock &) = delete;
    ~CompileClock() { stop(); }

    void stop() {
        if (active() == this)
            active() = nullptr;
    }
    double milliseconds(CompileStage stage) const { return spent_[static_cast<size_t>(stage)]; }
    void add(CompileStage stage, double milliseconds) {
        spent_[static_cast<size_t>(stage)] += milliseconds;
    }

    static CompileClock *&active() {
        static CompileClock *clock = nullptr;
        return clock;
    }

    // functions with a body given to LLVM
    size_t userFunctions = 0, standardFunctions = 0, generatedFunctions = 0;

  private:
    std::array<double, static_cast<size_t>(CompileStage::Count)> spent_{};
};

class StageTimer {
  public:
    explicit StageTimer(CompileStage stage) : clock_(CompileClock::active()), stage_(stage) {
        if (clock_ != nullptr)
            begin_ = std::chrono::steady_clock::now();
    }
    StageTimer(const StageTimer &) = delete;
    ~StageTimer() {
        if (clock_ != nullptr)
            clock_->add(stage_, std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - begin_)
                                    .count());
    }

  private:
    CompileClock *clock_;
    CompileStage stage_;
    std::chrono::steady_clock::time_point begin_;
};

} // namespace saqut
