// The handlers of the editor features; each has its own file.
#pragma once

#include "language/EditorFeatures.h"

namespace saqut::language {

// DocumentHighlight.cpp
llvm::json::Value documentHighlights(FeatureContext &context, const llvm::json::Object &params);

// TypeTargets.cpp
llvm::json::Value typeDefinition(FeatureContext &context, const llvm::json::Object &params);
llvm::json::Value implementations(FeatureContext &context, const llvm::json::Object &params);

// WorkspaceSymbols.cpp
llvm::json::Value workspaceSymbols(FeatureContext &context, const llvm::json::Object &params);

// FoldingRanges.cpp
llvm::json::Value foldingRanges(FeatureContext &context, const llvm::json::Object &params);

// SelectionRanges.cpp
llvm::json::Value selectionRanges(FeatureContext &context, const llvm::json::Object &params);

// InlayHints.cpp
llvm::json::Value inlayHints(FeatureContext &context, const llvm::json::Object &params);

// SemanticTokens.cpp
llvm::json::Value semanticTokensFull(FeatureContext &context, const llvm::json::Object &params);
llvm::json::Value semanticTokensRange(FeatureContext &context, const llvm::json::Object &params);
llvm::json::Object semanticTokensCapability();

// RangeFormatting.cpp
llvm::json::Value rangeFormatting(FeatureContext &context, const llvm::json::Object &params);

// CallHierarchy.cpp
llvm::json::Value prepareCallHierarchy(FeatureContext &context, const llvm::json::Object &params);
llvm::json::Value incomingCalls(FeatureContext &context, const llvm::json::Object &params);
llvm::json::Value outgoingCalls(FeatureContext &context, const llvm::json::Object &params);

// DocumentLinks.cpp
llvm::json::Value documentLinks(FeatureContext &context, const llvm::json::Object &params);

// HintActions.cpp

} // namespace saqut::language
