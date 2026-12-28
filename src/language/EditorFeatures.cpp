// The table of the editor features and what `initialize` announces for them.
#include "language/EditorFeatures.h"

#include "language/Features.h"

namespace saqut::language {

namespace json = llvm::json;

namespace {

struct Feature {
    const char *method;
    FeatureHandler handler;
};

constexpr Feature kFeatures[] = {
    {"textDocument/documentHighlight", documentHighlights},
};

} // namespace

FeatureHandler findFeature(llvm::StringRef method) {
    for (const Feature &feature : kFeatures)
        if (method == feature.method)
            return feature.handler;
    return nullptr;
}

void addFeatureCapabilities(json::Object &capabilities) {
    capabilities["documentHighlightProvider"] = true;
}

} // namespace saqut::language
