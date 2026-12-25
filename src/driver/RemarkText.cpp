// The wording of `ir --why` (driver/RemarkText.h).
#include "driver/RemarkText.h"

#include "support/CompilerMutation.h"

#include <cstdlib>
#include <string_view>

namespace saqut::driver {

namespace {

using backend::Remark;

std::string argument(const Remark &remark, const char *key) {
    auto found = remark.arguments.find(key);
    return found == remark.arguments.end() ? std::string() : found->second;
}

// A loop with a second way out, the start of several reasons below.
#define SAQUT_EARLY_EXIT                                                                           \
    "it can leave from the middle (a break, a return or a failed runtime check)"

// LLVM's words for why a loop is not vectorized, by remark name.
std::optional<std::string> vectorizeReason(const std::string &name) {
    static constexpr std::pair<std::string_view, std::string_view> reasons[] = {
        {"CantComputeNumberOfIterations", "the number of rounds is not known before the loop"},
        {"UnsupportedUncountableLoop", "the number of rounds is not known before the loop"},
        {"CantIdentifyArrayBounds", "the range of memory it reads and writes cannot be worked out"},
        {"CantReorderMemOps",
         "reading and writing memory in another order could change the result"},
        {"UnsafeDep", "a round may use what another round writes"},
        {"NonReductionValueUsedOutsideLoop",
         "a value from the loop is used after it and is not a plain sum, product, minimum or "
         "maximum"},
        {"CantVectorizeLibcall",
         "it contains a call that cannot be made for several values at once"},
        {"UnknownLatchExitCountEarlyExitLoop", SAQUT_EARLY_EXIT},
        {"NoConditionLoadForEarlyExitLoop", SAQUT_EARLY_EXIT},
        {"WritesInEarlyExitLoop", SAQUT_EARLY_EXIT " and it writes to memory"},
        {"RecurrencesInEarlyExitLoop",
         SAQUT_EARLY_EXIT " and it carries a value from one round to the next"},
        {"UnsafeOperationsEarlyExitLoop",
         SAQUT_EARLY_EXIT " and some of its work must not run before that is known"},
        {"EarlyExitLoopWithStridedFaultOnlyFirstLoad",
         SAQUT_EARLY_EXIT " and it does not read memory one value after the other"},
        {"EarlyExitLoadInvariantAddress",
         SAQUT_EARLY_EXIT " on a value read from the same place in every round"},
        {"EarlyExitTooManySuccessors", SAQUT_EARLY_EXIT " through a branch with several ways"},
        {"CantVectorizeInstruction",
         "it contains an operation that cannot be done for several values at once"},
        {"CantVectorizeInstructionReturnType",
         "it makes a kind of value that cannot be held several at once"},
        {"NonSimpleLoad",
         "it contains a read that must be done one at a time (atomic or volatile)"},
        {"NoInductionVariable", "no counter that grows by a fixed step was found"},
        {"NoIntegerInductionVariable", "it has no whole-number counter"},
        {"NoCFGForSelect", "its branches cannot be turned into a choice between values"},
        {"CantReorderFPOps",
         "adding floating-point numbers in another order could change the result"},
        {"CFGNotUnderstood", "the shape of its branches is not supported (such as a second exit)"},
        {"LoopContainsSwitch", "it contains a switch"},
        {"LoopContainsUnsupportedSwitch", "it contains a switch"},
        {"VectorizationNotBeneficial", "LLVM estimates that it would not be faster"},
    };
    for (const auto &[known, words] : reasons)
        // mutation 1112: a reason is left in LLVM's words
        if (name == known && !(name == "WritesInEarlyExitLoop" && compilerMutation() == 1112))
            return std::string(words);
    return std::nullopt;
}

std::optional<RemarkText> vectorizeText(const Remark &remark) {
    if (remark.kind == Remark::Kind::Passed) {
        std::string width = argument(remark, "VectorizationFactor");
        std::string interleave = argument(remark, "InterleaveCount");
        if (remark.name == "Vectorized" && !width.empty())
            return RemarkText{true, "vectorized: " + width + " values at a time",
                              static_cast<unsigned>(std::strtoul(width.c_str(), nullptr, 10))};
        if (!interleave.empty())
            return RemarkText{true, "interleaved: " + interleave + " rounds side by side"};
        return RemarkText{true, remark.message};
    }
    if (remark.name == "MissedDetails")
        return RemarkText{false, "not vectorized"};
    // the second half of the same verdict: a loop that is not vectorized may still be interleaved
    if (remark.name.find("Interleav") != std::string::npos)
        return std::nullopt;
    if (auto reason = vectorizeReason(remark.name))
        return RemarkText{false, "not vectorized: " + *reason};
    std::string words = remark.message;
    constexpr std::string_view prefix = "loop not vectorized: ";
    if (words.starts_with(prefix))
        words.erase(0, prefix.size());
    return RemarkText{false, "not vectorized: " + words};
}

std::optional<RemarkText> inlineText(const Remark &remark, const backend::SourceNames &names) {
    auto callee = names.find(argument(remark, "Callee"));
    // the runtime (C++, not compiled here) and the functions the compiler makes for itself
    if (callee == names.end() || remark.name == "NoDefinition")
        return std::nullopt;
    std::string name = "'" + callee->second + "'";
    if (remark.kind == Remark::Kind::Passed)
        return RemarkText{true, "inlined: " + name + " is copied here instead of being called"};
    if (remark.name == "TooCostly")
        return RemarkText{false, "not inlined: " + name + " is too big (LLVM's cost " +
                                     argument(remark, "Cost") + ", limit " +
                                     argument(remark, "Threshold") + ")"};
    if (remark.name == "NeverInline")
        return RemarkText{false, "not inlined: " + name + " (" + argument(remark, "Reason") + ")"};
    return RemarkText{false, remark.message};
}

std::optional<RemarkText> unrollText(const Remark &remark) {
    if (remark.kind != Remark::Kind::Passed)
        return std::nullopt; // what was not unrolled is no loss worth a line
    std::string count = argument(remark, "UnrollCount");
    if (remark.name == "FullyUnrolled")
        return RemarkText{true, "unrolled completely: the " + count +
                                    " rounds are written out, no loop is left"};
    if (remark.name == "PartialUnrolled")
        return RemarkText{true, "unrolled: " + count + " rounds in one turn of the loop"};
    if (remark.name == "Peeled")
        return RemarkText{true, "peeled: the first " + argument(remark, "PeelCount") +
                                    " rounds are done in front of the loop"};
    return RemarkText{true, remark.message};
}

std::optional<RemarkText> invariantText(const Remark &remark) {
    if (remark.name == "Hoisted" || remark.name == "Sunk" || remark.name == "InstSunk")
        return RemarkText{true, "moved out of the loop: work that is the same in every round"};
    if (remark.name == "PromoteLoopAccessesToScalar")
        return RemarkText{true, "kept in a register during the loop: a value that was in memory"};
    if (remark.name == "LoadWithLoopInvariantAddressInvalidated")
        return RemarkText{false, "a value is read again in every round: the loop may change it"};
    if (remark.name == "LoadWithLoopInvariantAddressCondExecuted")
        return RemarkText{
            false, "a value is read again in every round: it is only read under a condition"};
    return RemarkText{remark.kind == Remark::Kind::Passed, remark.message};
}

#undef SAQUT_EARLY_EXIT

} // namespace

std::optional<RemarkText> remarkText(const backend::Remark &remark,
                                     const backend::SourceNames &names) {
    // mutation 923: LLVM's own words, all of them
    if (compilerMutation() == 923)
        return RemarkText{remark.kind == Remark::Kind::Passed, remark.message};
    if (remark.pass == "loop-vectorize")
        return vectorizeText(remark);
    if (remark.pass == "inline")
        return inlineText(remark, names);
    if (remark.pass == "loop-unroll")
        return unrollText(remark);
    if (remark.pass == "licm")
        return invariantText(remark);
    if (remark.pass == "slp-vectorizer" && remark.kind == Remark::Kind::Passed)
        return RemarkText{true, "vectorized: neighbouring operations are done together"};
    return std::nullopt;
}

} // namespace saqut::driver
