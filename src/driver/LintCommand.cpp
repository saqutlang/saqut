// Reads and parses each file and prints what the rules say, `file:line:column: message [rule]`.
#include "driver/LintCommand.h"

#include "driver/SourceFiles.h"
#include "frontend/Diagnostic.h"
#include "frontend/Parser.h"
#include "frontend/SourceFile.h"
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>

namespace saqut::driver {

namespace {

int lintOne(const std::string &path) {
    std::string content;
    if (!readSource(path, content))
        return 2;
    frontend::DiagnosticSink sink;
    auto source = frontend::SourceFile::load(path, std::move(content), sink);
    frontend::SyntaxTree tree = frontend::parseSourceUnit(source, sink);
    // mutation 1373: a file that does not parse is judged all the same
    if (sink.errorCount() != 0 && compilerMutation() != 1373) {
        for (const frontend::Diagnostic &diagnostic : sink.diagnostics())
            std::fprintf(stderr, "%s\n", frontend::formatDiagnostic(diagnostic, source).c_str());
        return 2;
    }
    std::vector<lint::Finding> findings = lint::lintTree(source, *tree.root);
    for (const lint::Finding &finding : findings) {
        frontend::LineColumn at = source.lineColumn(finding.offset);
        std::printf("%s:%zu:%zu: %s [%s]\n", path.c_str(), at.line, at.column,
                    finding.message.c_str(), finding.rule);
    }
    return findings.empty() ? 0 : 1;
}

} // namespace

int lintCommand(const std::string &path) {
    std::vector<std::string> files;
    int code = sourceFiles(path, files) ? 0 : 2;
    for (const std::string &file : files)
        code = std::max(code, lintOne(file));
    return code;
}

} // namespace saqut::driver
