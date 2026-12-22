// Stepping (Stepper.h).
#include "debugger/Stepper.h"
#include "support/CompilerMutation.h"

namespace saqut::debugger {

void Stepper::place(uint64_t address) {
    if (Site *site = breakpoints_.insert(address))
        site->step = true;
}

void Stepper::startEntry(const Function &main) {
    kind_ = Kind::Entry;
    place(main.body);
}

void Stepper::placeLineSites() {
    for (const LineRow &row : function_->rows)
        if (row.statement && row.line != 0 && row.address >= function_->body &&
            (row.line != line_ || row.file != file_)) {
            lineSites_.insert(row.address);
            place(row.address);
        }
}

void Stepper::start(Kind kind, uint64_t record, const std::vector<RawFrame> &frames) {
    cancel();
    // the frame that is stepped: the innermost one of the user's code
    size_t current = 0;
    while (current < frames.size() && frames[current].function->standard)
        ++current;
    if (current == frames.size())
        return;
    kind_ = kind;
    record_ = record;
    const RawFrame &frame = frames[current];
    function_ = frame.function;
    frameBase_ = frame.framePointer;
    const LineRow *row = function_->rowAt(frame.codeAddress);
    line_ = row != nullptr ? row->line : 0;
    file_ = row != nullptr ? row->file : 0;
    for (size_t caller = current + 1; caller < frames.size(); ++caller)
        if (!frames[caller].function->standard) {
            returnSite_ = frames[caller].pc;
            place(returnSite_);
            break;
        }
    if (kind != Kind::Out)
        placeLineSites();
    if (kind != Kind::Into)
        return;
    for (const auto &function : symbols_.functions())
        if (!function->standard && !function->rows.empty()) {
            entrySites_.insert(function->body);
            place(function->body);
        }
}

// Instead of stopping at every line of every deeper call: run until the call made by the stepped
// frame returns.
void Stepper::skipDeeperFrame(uint64_t frameBase) {
    uint64_t base = frameBase;
    for (size_t depth = 0; depth < (1u << 20); ++depth) {
        uint64_t caller = 0, address = 0;
        if (!process_.read(base, caller) || caller <= base || caller > frameBase_)
            return;
        if (caller != frameBase_) {
            base = caller;
            continue;
        }
        if (!process_.read(base + kReturnAddressOffset, address))
            return;
        skipSite_ = address;
        skipStack_ = base + kCallerStackOffset;
        breakpoints_.clearStep();
        place(skipSite_);
        if (returnSite_ != 0)
            place(returnSite_);
        for (uint64_t entry : entrySites_)
            place(entry);
        return;
    }
}

bool Stepper::atNewLine(uint64_t address) const {
    const LineRow *row = function_->rowAt(address);
    return row != nullptr && (row->line != line_ || row->file != file_);
}

bool Stepper::hit(uint64_t record, const Registers &registers) {
    uint64_t address = registers.pc();
    if (kind_ == Kind::Entry)
        return true;
    if (record != record_ && compilerMutation() != 291) // mutation 291: any thread ends a step
        return false;
    if (skipSite_ != 0 && address == skipSite_ && registers.stackPointer() == skipStack_) {
        skipSite_ = 0;
        placeLineSites();
        return false;
    }
    if (address == returnSite_ && registers.stackPointer() > frameBase_)
        return true;
    // a call made below the stepped frame
    if (entrySites_.count(address) != 0 && registers.framePointer() < frameBase_)
        return true;
    if (lineSites_.count(address) == 0)
        return false;
    uint64_t base = registers.framePointer();
    if (base == frameBase_)
        return atNewLine(address);
    if (base > frameBase_)
        return true;               // the stepped frame is gone
    if (compilerMutation() == 292) // mutation 292: a step over ends in a deeper frame
        return true;
    if (skipSite_ == 0)
        skipDeeperFrame(base);
    return false;
}

void Stepper::cancel() {
    kind_ = Kind::None;
    lineSites_.clear();
    entrySites_.clear();
    returnSite_ = skipSite_ = skipStack_ = 0;
    breakpoints_.clearStep();
}

} // namespace saqut::debugger
