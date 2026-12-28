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
    {"textDocument/typeDefinition", typeDefinition},
    {"textDocument/implementation", implementations},
    {"workspace/symbol", workspaceSymbols},
    {"textDocument/foldingRange", foldingRanges},
    {"textDocument/selectionRange", selectionRanges},
    {"textDocument/inlayHint", inlayHints},
    {"textDocument/semanticTokens/full", semanticTokensFull},
    {"textDocument/semanticTokens/range", semanticTokensRange},
    {"textDocument/rangeFormatting", rangeFormatting},
    {"textDocument/prepareCallHierarchy", prepareCallHierarchy},
    {"callHierarchy/incomingCalls", incomingCalls},
    {"callHierarchy/outgoingCalls", outgoingCalls},
    {"textDocument/documentLink", documentLinks},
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
    capabilities["typeDefinitionProvider"] = true;
    capabilities["implementationProvider"] = true;
    capabilities["workspaceSymbolProvider"] = true;
    capabilities["foldingRangeProvider"] = true;
    capabilities["selectionRangeProvider"] = true;
    capabilities["inlayHintProvider"] = true;
    capabilities["semanticTokensProvider"] = semanticTokensCapability();
    capabilities["documentRangeFormattingProvider"] = true;
    capabilities["callHierarchyProvider"] = true;
    capabilities["documentLinkProvider"] = json::Object{};
}

} // namespace saqut::language
