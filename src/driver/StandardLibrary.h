// The standard library sources, embedded in the binary from std/*.sqt (DECISIONS.md K-55, K-78).
// `string` and `array` define the built-in members and are loaded into every program; the other
// modules (`math`...) are loaded by an `import { abs } from "math";`.
#pragma once

#include <string_view>
#include <vector>

namespace saqut::driver {

struct StandardSource {
    const char *name; // the file name without `.sqt`: "string", "math"
    const char *text;
};

// Generated (cmake/EmbedStandardLibrary.cmake), sorted by name.
const std::vector<StandardSource> &standardSources();

// Tests only: a standard module that is not embedded (the probe module of the primitive tests).
// `text` must outlive the program.
void registerTestStandardSource(const char *name, const char *text);

// Null when there is no such standard module.
const StandardSource *findStandardSource(std::string_view name);

// The modules every program loads, in this order.
const std::vector<std::string_view> &implicitStandardModules();

// The name a diagnostic shows for a standard file: `std/math.sqt`.
std::string standardFileName(std::string_view name);

} // namespace saqut::driver
