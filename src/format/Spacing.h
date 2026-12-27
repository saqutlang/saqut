// Whether one space stands between two items of a line.
#pragma once

#include "format/Items.h"

namespace saqut::format {

// `current` follows `previous` on the same line; `before` is the item in front of `previous`.
// `closesLiteral`: `current` is the `}` of a struct value.
bool spaceBetween(const Item *before, const Item &previous, const Item &current,
                  bool closesLiteral);

} // namespace saqut::format
