#include "heavyir/VerifierReport.h"

namespace saqut::hir::verification {

void Report::at(const Instruction *I, const Block *bb, const std::string &message) {
    if (I && I->textLine)
        errors_.push_back(position(I->textLine, I->textCol) + message);
    else if (!I && bb && bb->textLine)
        errors_.push_back(position(bb->textLine, bb->textCol) + message);
    else
        errors_.push_back("@" + (function_ ? function_->name : std::string("?")) +
                          (bb ? "/" + bb->name : "") + ": " + message);
}

} // namespace saqut::hir::verification
