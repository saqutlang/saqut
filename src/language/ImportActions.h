// textDocument/codeAction: "Import `name` from ..." for an undefined name or unknown type.
#pragma once

#include "language/Analysis.h"
#include "language/Positions.h"
#include "language/ProjectIndex.h"

#include <llvm/Support/JSON.h>

#include <string>

namespace saqut::language {

// The fixes for the diagnostics of `file` that touch [begin, end].
llvm::json::Value importActionsJson(const Analysis &analysis, const frontend::SourceFile &file,
                                    size_t begin, size_t end, const std::string &uri,
                                    ProjectIndex &index, DocumentStore &documents);

} // namespace saqut::language
