// The handlers of the editor features; each has its own file.
#pragma once

#include "language/EditorFeatures.h"

namespace saqut::language {

// DocumentHighlight.cpp
llvm::json::Value documentHighlights(FeatureContext &context, const llvm::json::Object &params);

} // namespace saqut::language
