// `textDocument/documentLink`: the path of an `import` opens the module it names.
#include "driver/StandardLibrary.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"

#include <filesystem>

namespace saqut::language {

namespace json = llvm::json;

json::Value documentLinks(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    if (!target.file)
        return nullptr;
    const compiler::SourceSet &sources = target.analysis->checked().sources();
    const compiler::SourceModule &module = sources.modules[target.file->id()];
    LineIndex lines(target.file->text());
    json::Array result;
    for (const auto &[item, imported] : module.imports) {
        if (item->children.empty() || imported >= sources.modules.size())
            continue;
        frontend::SourceSpan path = item->children.back()->span;
        if (path.end < path.begin + 2)
            continue;
        const frontend::SourceFile &file = *sources.modules[imported].file;
        // an embedded std file does not exist on disk; one opened by its path does
        std::string stem = std::filesystem::path(file.name()).stem().string();
        bool embedded =
            sources.modules[imported].isStandard && file.name() == driver::standardFileName(stem);
        result.push_back(
            json::Object{{"range", rangeJson(lines, {path.file, path.begin + 1, path.end - 1})},
                         {"target", jsonText(context.publisher.uriOf(file, embedded))}});
    }
    return result;
}

} // namespace saqut::language
