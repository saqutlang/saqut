// One sample to its kind and function (profile/Attribution.h).
#include "profile/Attribution.h"

#include "support/CompilerMutation.h"

namespace saqut::profile {

namespace {

// libc, libgcc and libstdc++ say nothing about the work: their caller does.
bool isForeign(ProgramImage &image, uint64_t pc) {
    const std::vector<Frame> &frames = image.frames(pc);
    return frames.empty() || frames.front().kind == FrameKind::Foreign;
}

// The functions of a return address; empty when the word cannot be one.
const std::vector<Frame> *callerAt(ProgramImage &image, uint64_t address) {
    if (!image.followsCall(address))
        return nullptr;
    const std::vector<Frame> &frames = image.frames(address - 1);
    return frames.empty() || frames.front().kind == FrameKind::Foreign ? nullptr : &frames;
}

// The innermost first: the functions at the address, then those of the callers. A foreign function
// keeps no frame, so its caller is the first return address found on the stack.
std::vector<const Frame *> chainOf(const Record &record, ProgramImage &image) {
    std::vector<const Frame *> chain;
    auto add = [&](const std::vector<Frame> &frames) {
        for (const Frame &frame : frames)
            chain.push_back(&frame);
    };
    add(image.frames(record.pc));
    if (isForeign(image, record.pc))
        for (uint64_t word : record.candidates)
            if (const std::vector<Frame> *caller = callerAt(image, word)) {
                add(*caller);
                break;
            }
    for (uint64_t address : record.frames)
        add(image.frames(address - 1)); // the call, not what follows it
    return chain;
}

Kind kindOf(const std::vector<const Frame *> &chain) {
    bool inOurs = false; // in a function of ours that the table does not list
    for (const Frame *frame : chain) {
        if (auto kind = listedKind(*frame))
            return *kind;
        if (frame->kind == FrameKind::User)
            return inOurs ? Kind::Other : Kind::Code;
        inOurs = inOurs || frame->kind == FrameKind::Runtime || frame->kind == FrameKind::Standard;
    }
    return Kind::Other;
}

const Frame *userFunction(const std::vector<const Frame *> &chain, const Record &record,
                          ProgramImage &image) {
    for (const Frame *frame : chain)
        // mutation 518: a function of the standard library is listed like the user's
        if (frame->kind == FrameKind::User ||
            (compilerMutation() == 518 && frame->kind == FrameKind::Standard))
            return frame;
    // the chain of frame pointers was cut off: what is left on the stack
    for (uint64_t word : record.candidates)
        if (const std::vector<Frame> *caller = callerAt(image, word))
            for (const Frame &frame : *caller)
                if (frame.kind == FrameKind::User)
                    return &frame;
    return nullptr;
}

// The OS thread of `main` outside the program's own threads: what comes before the first and
// after the last of them.
bool isStartOrExit(const std::vector<const Frame *> &chain) {
    bool inStart = false;
    for (const Frame *frame : chain) {
        if (frame->kind == FrameKind::User)
            return false;
        inStart = inStart || frame->name == "_start";
    }
    return inStart;
}

} // namespace

Totals attribute(const SampleSet &samples, ProgramImage &image) {
    Totals totals;
    for (const Record &record : samples.records) {
        std::vector<const Frame *> chain = chainOf(record, image);
        // mutation 1192: the start of the program is counted like its work
        if (isStartOrExit(chain) && compilerMutation() != 1192) {
            totals.start += record.weight;
            continue;
        }
        ++totals.samples;
        totals.all += record.weight;
        totals.kinds[static_cast<int>(kindOf(chain))] += record.weight;
        if (const Frame *frame = userFunction(chain, record, image))
            totals.functions[{frame->name, frame->file, frame->line}] += record.weight;
    }
    return totals;
}

} // namespace saqut::profile
