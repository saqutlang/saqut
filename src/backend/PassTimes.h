// `build --trace`: how long LLVM's optimization passes take, by pass and by function. It only
// watches the pass managers; the code is the same with and without it.
#pragma once

#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace llvm {
class PassInstrumentationCallbacks;
}

namespace saqut::backend {

class PassTimes {
  public:
    // `callbacks` must be the one the PassBuilder was made with.
    void watch(llvm::PassInstrumentationCallbacks &callbacks);

    // Milliseconds. A pass that runs other passes counts only its own time, so nothing is twice.
    const std::map<std::string, double> &passes() const { return passes_; }
    // By symbol name. Module passes work on no single function and are in no entry.
    const std::map<std::string, double> &functions() const { return functions_; }

  private:
    struct Running {
        std::chrono::steady_clock::time_point begin;
        std::vector<std::string> functions; // what it works on
        double inside = 0;                  // of the passes it ran
    };
    void finish(const std::string &pass);

    std::vector<Running> running_;
    std::map<std::string, double> passes_, functions_;
};

} // namespace saqut::backend
