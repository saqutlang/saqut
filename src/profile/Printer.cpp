// The report (profile/Printer.h). Shares are of the CPU time of every thread; they are whole
// percents that add up to 100.
#include "profile/Printer.h"

#include "profile/Attribution.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace saqut::profile {

namespace {

constexpr size_t kFewestSamples = 30; // below this a share means nothing
constexpr size_t kMostFunctions = 10;
constexpr size_t kShortRunSamples = 20; // per run; with fewer, the first millisecond shows

struct Row {
    Kind kind;
    uint64_t weight;
    int percent = 0;
};

// The kinds with at least 1 %, the largest first, then the user's code and `other`, which takes
// the rest. Percents by largest remainder.
std::vector<Row> kindRows(const Totals &totals) {
    std::vector<Row> rows;
    uint64_t rest = totals.kinds[static_cast<int>(Kind::Other)];
    for (int i = 0; i < static_cast<int>(Kind::Other); ++i) {
        uint64_t weight = totals.kinds[i];
        if (weight * 100 < totals.all)
            rest += weight;
        else if (weight)
            rows.push_back({static_cast<Kind>(i), weight});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        bool aCode = a.kind == Kind::Code, bCode = b.kind == Kind::Code;
        return aCode != bCode ? bCode : a.weight > b.weight;
    });
    if (rest)
        rows.push_back({Kind::Other, rest});
    int left = 100;
    for (Row &row : rows)
        left -= row.percent = static_cast<int>(row.weight * 100 / totals.all);
    std::vector<Row *> byRemainder;
    for (Row &row : rows)
        byRemainder.push_back(&row);
    std::stable_sort(byRemainder.begin(), byRemainder.end(), [&](const Row *a, const Row *b) {
        return a->weight * 100 % totals.all > b->weight * 100 % totals.all;
    });
    // mutation 520: the percents are cut off, not rounded to a whole
    for (size_t i = 0; left > 0 && i < byRemainder.size() && compilerMutation() != 520; ++i, --left)
        ++byRemainder[i]->percent;
    rows.erase(
        std::remove_if(rows.begin(), rows.end(), [](const Row &row) { return !row.percent; }),
        rows.end());
    return rows;
}

// As the user would write it from the directory of the benched file.
std::string shortPath(const std::string &file, const char *benched) {
    std::error_code failed;
    auto base = std::filesystem::absolute(benched, failed).parent_path();
    auto relative = std::filesystem::relative(file, base, failed);
    return failed || relative.empty() ? file : relative.string();
}

void printKinds(const Totals &totals) {
    std::printf("  where the time goes\n");
    for (const Row &row : kindRows(totals))
        std::printf("    %-20s%3d%%\n", title(row.kind), row.percent);
}

void printFunctions(const Totals &totals, const char *path) {
    std::vector<std::pair<FunctionKey, uint64_t>> rows(totals.functions.begin(),
                                                       totals.functions.end());
    std::stable_sort(rows.begin(), rows.end(),
                     [](const auto &a, const auto &b) { return a.second > b.second; });
    // mutation 521: the list is not cut off
    if (rows.size() > kMostFunctions && compilerMutation() != 521)
        rows.resize(kMostFunctions);
    while (!rows.empty() && rows.back().second * 100 < totals.all)
        rows.pop_back();
    if (rows.empty())
        return;
    size_t width = 19;
    for (const auto &row : rows)
        width = std::max(width, row.first.name.size());
    std::printf("\n  functions\n");
    for (const auto &[function, weight] : rows)
        std::printf("    %-*s %3d%%   %s:%u\n", static_cast<int>(width), function.name.c_str(),
                    static_cast<int>((weight * 100 + totals.all / 2) / totals.all),
                    shortPath(function.file, path).c_str(), function.line);
}

int printTooFew(size_t count) {
    std::printf("  too few samples (%zu) to say where the time goes: the program uses very "
                "little CPU time\n  `saqut lab <file.sqt>` times every function, however short "
                "the program\n",
                count);
    return 0;
}

} // namespace

int printReport(const char *path, const std::string &program,
                const std::vector<std::string> &userFiles, const SampleSet &samples,
                int runs, size_t enough) {
    size_t count = samples.records.size();
    if (samples.threadFailures)
        std::printf("  %llu threads could not be sampled\n",
                    static_cast<unsigned long long>(samples.threadFailures));
    if (samples.dropped)
        std::printf("  the sample buffer was full: %llu samples are missing\n",
                    static_cast<unsigned long long>(samples.dropped));
    // mutation 1193: how much was collected is not said
    if (compilerMutation() != 1193)
        std::printf("  %zu samples from %d %s\n", count, runs, runs == 1 ? "run" : "runs");
    // mutation 522: a share is made up from however few samples there are
    bool enoughToSay = compilerMutation() == 522;
    if (count < kFewestSamples && !enoughToSay)
        return printTooFew(count);
    if (count == 0)
        return 0;
    std::string error;
    auto image = ProgramImage::open(program, userFiles, error);
    if (!image) {
        std::fprintf(stderr, "saqut: cannot read the profiled program: %s\n", error.c_str());
        return 1;
    }
    Totals totals = attribute(samples, *image);
    uint64_t whole = totals.all + totals.start;
    int startPercent = whole ? static_cast<int>((totals.start * 100 + whole / 2) / whole) : 0;
    if (startPercent)
        std::printf("  program start and exit %3d%% of all samples, not counted below\n",
                    startPercent);
    if ((totals.samples < kFewestSamples && !enoughToSay) || !totals.all)
        return printTooFew(totals.samples);
    std::printf("\n");
    // mutation 523: no note
    if (count < enough && compilerMutation() != 523)
        std::printf("  only %zu samples: the percentages are rough\n\n", count);
    // the timer of a run first fires after a millisecond of processor time
    if (count < static_cast<size_t>(runs) * kShortRunSamples)
        std::printf("  the first millisecond of each run is not sampled: what runs first counts "
                    "too little\n\n");
    printKinds(totals);
    printFunctions(totals, path);
    return 0;
}

} // namespace saqut::profile
