// The diagnostic handler behind `ir --why` (backend/Remarks.h).
#include "backend/Remarks.h"

#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/DiagnosticHandler.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/InstIterator.h>

namespace saqut::backend {

namespace {

// The others (gvn, regalloc, asm-printer, size-info, ...) speak of LLVM's own matters.
bool isListenedTo(llvm::StringRef pass) {
    return pass == "loop-vectorize" || pass == "slp-vectorizer" || pass == "inline" ||
           pass == "loop-unroll" || pass == "licm";
}

// The function written in the source that holds this location: after inlining it is not the
// function LLVM is working on.
std::string sourceFunction(const llvm::DiagnosticInfoIROptimization &info, unsigned line,
                           unsigned column) {
    auto holds = [&](const llvm::Instruction &instruction) -> const llvm::DILocation * {
        const llvm::DILocation *at = instruction.getDebugLoc().get();
        return at && at->getLine() == line && at->getColumn() == column ? at : nullptr;
    };
    auto symbol = [](const llvm::DILocation *at) {
        return at->getScope()->getSubprogram()->getLinkageName().str();
    };
    if (const llvm::BasicBlock *block = info.getCodeRegion())
        for (const llvm::Instruction &instruction : *block)
            if (const llvm::DILocation *at = holds(instruction))
                return symbol(at);
    for (const llvm::Instruction &instruction : llvm::instructions(info.getFunction()))
        if (const llvm::DILocation *at = holds(instruction))
            return symbol(at);
    return info.getFunction().getName().str();
}

class Collector : public llvm::DiagnosticHandler {
  public:
    explicit Collector(std::vector<Remark> &remarks) : remarks_(remarks) {}

    bool isAnalysisRemarkEnabled(llvm::StringRef pass) const override { return isListenedTo(pass); }
    bool isMissedOptRemarkEnabled(llvm::StringRef pass) const override {
        return isListenedTo(pass);
    }
    bool isPassedOptRemarkEnabled(llvm::StringRef pass) const override {
        return isListenedTo(pass);
    }
    bool isAnyRemarkEnabled() const override { return true; }

    bool handleDiagnostics(const llvm::DiagnosticInfo &diagnostic) override {
        const auto *info = llvm::dyn_cast<llvm::DiagnosticInfoIROptimization>(&diagnostic);
        if (info == nullptr)
            return false; // a warning or an error: LLVM prints it as always
        if (!isListenedTo(info->getPassName()) || !info->isLocationAvailable())
            return true;
        Remark remark;
        remark.kind = info->isPassed()   ? Remark::Kind::Passed
                      : info->isMissed() ? Remark::Kind::Missed
                                         : Remark::Kind::Analysis;
        remark.pass = info->getPassName().str();
        remark.name = info->getRemarkName().str();
        remark.message = info->getMsg();
        remark.file = info->getAbsolutePath();
        remark.line = info->getLocation().getLine();
        remark.column = info->getLocation().getColumn();
        remark.function = sourceFunction(*info, remark.line, remark.column);
        if (const llvm::BasicBlock *block = info->getCodeRegion())
            remark.region = info->getFunction().getName().str() + ":" + block->getName().str();
        for (const auto &argument : info->getArgs())
            if (argument.Key != "String")
                remark.arguments[argument.Key] = argument.Val;
        remarks_.push_back(std::move(remark));
        return true;
    }

  private:
    std::vector<Remark> &remarks_;
};

} // namespace

std::unique_ptr<llvm::DiagnosticHandler> remarkCollector(std::vector<Remark> &remarks) {
    return std::make_unique<Collector>(remarks);
}

} // namespace saqut::backend
