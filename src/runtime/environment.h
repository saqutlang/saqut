// The environment of the program (std/sys.sqt): a copy of what it was started with, changed under
// a lock. `environ` itself is never written, because glibc's `getenv` in another thread would race
// with `setenv`; children get the copy (ffi_process.cpp).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::rt {

// `name` has no `=` and no zero byte (the callers check).
std::optional<std::string> environmentValue(std::string_view name);
void setEnvironmentValue(std::string_view name, std::string_view value);
void removeEnvironmentValue(std::string_view name);
// Every variable as "name=value".
std::vector<std::string> environmentSnapshot();

} // namespace saqut::rt
