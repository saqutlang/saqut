// See Fuzz.h.
#include "Fuzz.h"

#include "frontend/Lexer.h"
#include "language/Analysis.h"

#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/common_interface_defs.h>
#endif

#include <csignal>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <unistd.h>

namespace saqut::language::testing {

namespace {

char currentCase[512];

void onCrash(int signal) {
    const char *what = signal == SIGALRM ? "\nHANG in " : "\nCRASH in ";
    if (write(2, what, strlen(what)) < 0 || write(2, currentCase, strlen(currentCase)) < 0)
        _exit(2);
    if (write(2, "\n", 1) < 0)
        _exit(2);
    _exit(1);
}

void runQueries(const Analysis &analysis, const frontend::SourceFile &file, size_t focus) {
    analysis.symbols(file);
    size_t offsets[] = {focus, focus > 0 ? focus - 1 : 0, file.size() / 2};
    for (size_t offset : offsets) {
        offset = std::min(offset, file.size());
        analysis.definitionAt(file, offset);
        analysis.hoverAt(file, offset);
        analysis.referencesAt(file, offset);
        analysis.completionsAt(file, offset);
    }
}

void runCase(const std::string &path, const std::string &text, size_t focus,
             const std::string &label, bool queries) {
    snprintf(currentCase, sizeof currentCase, "%s %s", path.c_str(), label.c_str());
    alarm(20);
    auto reader = [&](const std::string &asked, std::string &error) -> std::optional<std::string> {
        return asked == path ? std::optional<std::string>(text)
                             : driver::readSourceFromDisk(asked, error);
    };
    auto analysis = Analysis::analyze(path, reader);
    if (const frontend::SourceFile *file = analysis->file(path); file != nullptr && queries)
        runQueries(*analysis, *file, focus);
    alarm(0);
}

struct Piece {
    size_t begin, end;
};

std::vector<Piece> tokensOf(const std::string &path, const std::string &text) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file(path, text);
    std::vector<Piece> pieces;
    for (const frontend::Token &token : frontend::lexAll(file, sink))
        if (!token.isTrivia() && token.kind != frontend::TokenKind::EndOfFile)
            pieces.push_back({token.span.begin, token.span.end});
    return pieces;
}

void cutFile(const std::string &path, const std::string &text, const std::vector<Piece> &tokens,
             const FuzzOptions &options, FuzzCounts &counts) {
    size_t step = 1;
    if (options.cutsPerFile != 0 && tokens.size() > options.cutsPerFile) {
        step = (tokens.size() + options.cutsPerFile - 1) / options.cutsPerFile;
        ++counts.sampledFiles;
    }
    for (size_t i = 0; i < tokens.size(); i += step) {
        size_t cut = tokens[i].end;
        bool queries = counts.cuts % options.queryEvery == 0;
        runCase(path, text.substr(0, cut), cut, "cut at " + std::to_string(cut), queries);
        counts.queried += queries;
        ++counts.cuts;
    }
}

void mutateFile(const std::string &path, const std::string &text, const std::vector<Piece> &tokens,
                const FuzzOptions &options, FuzzCounts &counts) {
    std::mt19937 random(static_cast<unsigned>(text.size()));
    for (size_t i = 0; i < options.mutationsPerFile && !tokens.empty(); ++i) {
        const Piece &token = tokens[random() % tokens.size()];
        bool drop = i % 2 == 0;
        std::string changed = text;
        if (drop)
            changed.erase(token.begin, token.end - token.begin);
        else
            changed.insert(token.end, " " + text.substr(token.begin, token.end - token.begin));
        bool queries = counts.mutations % options.queryEvery == 0;
        runCase(path, changed, token.begin,
                (drop ? "without token at " : "doubled token at ") + std::to_string(token.begin),
                queries);
        counts.queried += queries;
        ++counts.mutations;
    }
}

} // namespace

FuzzCounts fuzzFiles(const std::vector<std::string> &paths, const FuzzOptions &options) {
#ifdef __SANITIZE_ADDRESS__
    // the sanitizer reports the crash itself; name the case after it
    __sanitizer_set_death_callback([] { fprintf(stderr, "\nCRASH in %s\n", currentCase); });
    std::signal(SIGALRM, onCrash);
#else
    for (int signal : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGALRM})
        std::signal(signal, onCrash);
#endif
    FuzzCounts counts;
    for (const std::string &path : paths) {
        std::ifstream input(path, std::ios::binary);
        std::stringstream buffer;
        buffer << input.rdbuf();
        std::string text = buffer.str();
        std::vector<Piece> tokens = tokensOf(path, text);
        runCase(path, text, 0, "unchanged", true);
        cutFile(path, text, tokens, options, counts);
        mutateFile(path, text, tokens, options, counts);
        ++counts.files;
    }
    return counts;
}

} // namespace saqut::language::testing
