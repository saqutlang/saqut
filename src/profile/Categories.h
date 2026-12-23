// The kinds of work of the report and which functions belong to them (profile/Categories.def).
#pragma once

#include "profile/ProgramImage.h"

#include <optional>

namespace saqut::profile {

enum class Kind {
#define SAQUT_PROFILE_KIND(identifier, title) identifier,
#define SAQUT_PROFILE_RUNTIME(identifier, name)
#define SAQUT_PROFILE_STANDARD(identifier, name)
#include "profile/Categories.def"
    Code, // the user's own
    Other,
};

inline constexpr int kKinds = static_cast<int>(Kind::Other) + 1;

const char *title(Kind kind);

// The kind a function is listed under; nothing for one that is not listed.
std::optional<Kind> listedKind(const Frame &frame);

} // namespace saqut::profile
