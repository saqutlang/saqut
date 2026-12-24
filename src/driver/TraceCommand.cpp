// Collecting the trace of a build (driver/TraceCommand.h).
#include "driver/TraceCommand.h"

#include "backend/PassTimes.h"
#include "driver/SqtDriver.h"
#include "driver/TraceReport.h"
#include "support/CompileClock.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <chrono>

namespace saqut::driver {

namespace {

void slowestFirst(std::vector<TraceRow> &rows) {
    // mutation 934: the rows are left in the order of the names
    if (compilerMutation() == 934)
        return;
    std::stable_sort(rows.begin(), rows.end(), [](const TraceRow &a, const TraceRow &b) {
        return a.milliseconds > b.milliseconds;
    });
}

std::vector<TraceRow> stageRows(const CompileClock &clock, double total) {
    std::vector<TraceRow> rows;
    double named = 0;
    for (size_t i = 0; i < kStageNames.size(); ++i) {
        double spent = clock.milliseconds(static_cast<CompileStage>(i));
        rows.push_back({kStageNames[i], "", spent});
        named += spent;
    }
    rows.push_back({"other", "", std::max(0.0, total - named)});
    return rows;
}

std::vector<TraceRow> functionRows(const backend::PassTimes &times, const FunctionPlaces &places) {
    std::vector<TraceRow> rows;
    for (const auto &[symbol, spent] : times.functions()) {
        auto known = places.find(symbol);
        // the compiler's own functions (drops, entry wrappers) have no name in the source
        if (known == places.end())
            rows.push_back({symbol, "compiler", spent});
        else
            rows.push_back({known->second.name, known->second.place, spent});
    }
    slowestFirst(rows);
    return rows;
}

} // namespace

int traceBuild(const char *path, const backend::JitOptions &options, const char *outPath) {
    CompileClock clock;
    backend::PassTimes times;
    backend::JitOptions traced = options;
    traced.passTimes = &times;
    FunctionPlaces places;
    auto begin = std::chrono::steady_clock::now();
    if (int code = sqtBuild(path, traced, outPath, &places))
        return code;
    Trace trace;
    trace.total =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    trace.stages = stageRows(clock, trace.total);
    for (const auto &[pass, spent] : times.passes())
        trace.passes.push_back({pass, "", spent});
    slowestFirst(trace.passes);
    trace.functions = functionRows(times, places);
    printTrace(trace);
    return 0;
}

} // namespace saqut::driver
