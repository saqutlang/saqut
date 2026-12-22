#include "language/Analysis.h"

#include <algorithm>

namespace saqut::language {

std::unique_ptr<Analysis> Analysis::analyze(const std::string &entryPath,
                                            driver::SourceReader reader) {
    frontend::DiagnosticSink sink;
    driver::ModuleLoader loader(sink, std::move(reader));
    loader.load(entryPath);
    return std::unique_ptr<Analysis>(
        new Analysis(compiler::checkProgram(loader.takeSources(), std::move(sink))));
}

const std::vector<frontend::Diagnostic> &Analysis::problems() const {
    return checked_.diagnostics().diagnostics();
}

const frontend::SourceFile *Analysis::file(const std::string &path) const {
    const auto &files = checked_.sources().files;
    auto found = std::find_if(files.begin(), files.end(),
                              [&](const auto &file) { return file->name() == path; });
    return found == files.end() ? nullptr : found->get();
}

} // namespace saqut::language
