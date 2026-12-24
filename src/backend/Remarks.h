// LLVM's optimization remarks (passed, missed, analysis) as data, for `ir --why`. Only the passes
// whose remarks say something about the source program are listened to.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace llvm {
struct DiagnosticHandler;
}

namespace saqut::backend {

struct Remark {
    enum class Kind { Passed, Missed, Analysis };
    Kind kind = Kind::Passed;
    std::string pass, name, message; // LLVM's pass name, remark name and words
    std::string file;                // empty: the remark has no source location
    unsigned line = 0, column = 0;
    std::string function; // the symbol of the source function the location is in
    // the block LLVM speaks of (a loop's header), with the LLVM function it is in
    std::string region;
    std::map<std::string, std::string> arguments; // LLVM's named values ("Callee", "Cost", ...)
};

// Appends to `remarks`, in the order LLVM reports them.
std::unique_ptr<llvm::DiagnosticHandler> remarkCollector(std::vector<Remark> &remarks);

} // namespace saqut::backend
