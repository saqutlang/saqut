// A declaration as its source writes it, and the comment above it. Hover, completion and the
// import index (driver/ModuleExports.h) read declarations through this, so they look alike.
#pragma once

#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"

#include <string>

namespace saqut::frontend {

// The source from `begin` to `end` on one line, without `export` and a trailing `{` or `;`.
std::string oneLineSource(const SourceFile &file, size_t begin, size_t end);

// `int area(shape : Shape)` of a function or method, `class Name extends Base` of a type.
std::string declarationHeader(const SourceFile &file, const SyntaxNode &declaration);

// The comment directly above the declaration: the `//` lines without the slashes, or what stands
// between `/*` and `*/` without a `*` margin.
std::string commentAbove(const SourceFile &file, const SyntaxNode &declaration);

} // namespace saqut::frontend
