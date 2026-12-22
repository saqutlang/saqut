// Internal to the HeavyIR verifier: the list of errors and where each one points.
#pragma once

#include "heavyir/HIR.h"

#include <string>
#include <utility>
#include <vector>

namespace saqut::hir::verification {

class Report {
  public:
    // "line:column: ", the prefix of an error located in the text
    static std::string position(unsigned line, unsigned column) {
        return std::to_string(line) + ":" + std::to_string(column) + ": ";
    }
    // the function being verified: names the place of an error that has no text location
    void setFunction(const Function *function) { function_ = function; }
    // an error at an instruction, or at a block when there is no instruction
    void at(const Instruction *I, const Block *bb, const std::string &message);
    // an error whose whole text the caller has built
    void add(const std::string &message) { errors_.push_back(message); }
    std::vector<std::string> take() { return std::move(errors_); }

  private:
    std::vector<std::string> errors_;
    const Function *function_ = nullptr;
};

} // namespace saqut::hir::verification
