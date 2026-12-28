// Hover on a built-in word that no declaration stands behind: `channel`, `mutex`, `atomic` and the
// constraints of a type parameter.
#pragma once

#include "frontend/SourceFile.h"
#include "language/Analysis.h"

#include <optional>

namespace saqut::language {

std::optional<Hover> wordHover(const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
