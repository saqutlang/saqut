// The URIs of the protocol: `file://` for files on disk, `saqut-std:/name.sqt` for the embedded
// standard library (std/name.sqt), which exists in no directory.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace saqut::language {

// The path of a `file:` URI, percent decoded; nullopt for any other URI.
std::optional<std::string> pathFromUri(std::string_view uri);
// `path` must be absolute.
std::string uriFromPath(std::string_view path);

// "std/math.sqt" -> "saqut-std:/math.sqt".
std::string standardUri(std::string_view fileName);
// "saqut-std:/math.sqt" -> "std/math.sqt"; nullopt for any other URI.
std::optional<std::string> standardFileFromUri(std::string_view uri);

// The key under which two spellings of one file compare equal (as the module loader does it).
std::string canonicalPath(const std::string &path);

} // namespace saqut::language
