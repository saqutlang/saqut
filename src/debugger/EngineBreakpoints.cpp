// The user's breakpoints (Engine.h): which addresses a source line means.
#include "debugger/Engine.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <climits>

namespace saqut::debugger {

namespace {

bool isCode(const LineRow &row, const Function &function, unsigned file) {
    return row.statement && row.line != 0 && row.file == file && row.address >= function.body;
}

// The line the breakpoint moves to and the functions that have code there. Inside a function only
// its own later lines count; between functions the next line with code.
unsigned resolveLine(const Symbols &symbols, unsigned file, unsigned line,
                     std::vector<const Function *> &with) {
    unsigned innermost = 0; // the line of the innermost function that contains `line`
    for (const auto &function : symbols.functions())
        if (function->file == file && function->line <= line && function->lastLine() >= line)
            innermost = std::max(innermost, function->line);
    unsigned target = UINT_MAX;
    for (const auto &function : symbols.functions()) {
        bool encloses = function->line <= line && function->lastLine() >= line;
        for (const LineRow &row : function->rows) {
            if (!isCode(row, *function, file) || row.line < line)
                continue;
            if (row.line == line || innermost == 0 || (encloses && function->line == innermost))
                target = std::min(target, row.line);
        }
    }
    if (target == UINT_MAX)
        return 0;
    for (const auto &function : symbols.functions())
        if (std::any_of(function->rows.begin(), function->rows.end(), [&](const LineRow &row) {
                return row.line == target && isCode(row, *function, file);
            }))
            with.push_back(function.get());
    return target;
}

} // namespace

// The number of the file named by `path`; -1: no code from it. Rows, not functions: a file with
// only module variables has its code in another file's function.
long Engine::fileOf(const Symbols &symbols, const std::string &path) const {
    std::set<unsigned> seen;
    for (const auto &function : symbols.functions())
        for (const LineRow &row : function->rows)
            // mutation 297: only the files that have functions
            if (row.line != 0 && (compilerMutation() != 297 || row.file == function->file) &&
                seen.insert(row.file).second && absolutePath(symbols.path(row.file)) == path)
                return row.file;
    return -1;
}

std::vector<Breakpoint> Engine::placeBreakpoints(const std::string &path,
                                                 const std::vector<unsigned> &lines) {
    Session &session = *session_;
    std::string wanted = absolutePath(path);
    for (int id : session.breakpointsOfFile[wanted])
        session.breakpoints.removeUser(id);
    session.breakpointsOfFile[wanted].clear();
    long file = fileOf(session.symbols, wanted);
    std::vector<Breakpoint> result;
    for (unsigned line : lines) {
        Breakpoint breakpoint;
        breakpoint.id = session.nextBreakpoint++;
        breakpoint.line = line;
        std::vector<const Function *> functions;
        unsigned target =
            file < 0 ? 0 : resolveLine(session.symbols, unsigned(file), line, functions);
        for (const Function *function : functions) {
            uint64_t address = UINT64_MAX;
            for (const LineRow &row : function->rows)
                if (row.line == target && isCode(row, *function, unsigned(file)))
                    address = std::min(address, row.address);
            if (Site *site = session.breakpoints.insert(address)) {
                site->breakpoints.insert(breakpoint.id);
                breakpoint.verified = true;
                breakpoint.line = target;
            }
        }
        if (!breakpoint.verified)
            breakpoint.message = file < 0 ? "the program has no code from this file"
                                          : "no code on or after this line";
        session.breakpointsOfFile[wanted].push_back(breakpoint.id);
        result.push_back(std::move(breakpoint));
    }
    return result;
}

std::vector<Breakpoint> Engine::setBreakpoints(const std::string &path,
                                               const std::vector<unsigned> &lines) {
    return call([&]() -> std::vector<Breakpoint> {
        if (session_ == nullptr || state_ == State::Exited)
            return {};
        bool running = state_ == State::Running;
        if (running)
            session_->process.stopAll();
        if (!session_->process.alive()) {
            finishExit();
            return {};
        }
        auto result = placeBreakpoints(path, lines);
        if (running) {
            state_ = State::Stopped;
            resumeAll();
        }
        return result;
    });
}

} // namespace saqut::debugger
