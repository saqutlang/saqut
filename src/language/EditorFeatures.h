// The editor requests beyond the basic queries, one file per request (DECISIONS.md K-136). The
// server only asks this table whether a method is one of them.
#pragma once

#include "language/DiagnosticPublisher.h"
#include "language/DocumentStore.h"
#include "language/ProjectIndex.h"

#include <llvm/Support/JSON.h>

namespace saqut::language {

// What a feature may read of the server.
struct FeatureContext {
    DocumentStore &documents;
    ProjectIndex &project;
    const DiagnosticPublisher &publisher;
};

using FeatureHandler = llvm::json::Value (*)(FeatureContext &context,
                                             const llvm::json::Object &params);

// Null when `method` is none of the features.
FeatureHandler findFeature(llvm::StringRef method);
// The `capabilities` entries of `initialize`.
void addFeatureCapabilities(llvm::json::Object &capabilities);

} // namespace saqut::language
