// The files a source tool works on (`fmt`, `lint`): a file, or the `.sqt` files of a folder.
#pragma once

#include <string>
#include <vector>

namespace saqut::driver {

// Appends the files of `path` to `files`, sorted. False when a folder could not be read (said on
// stderr); what could be found is still listed. A path that is not a folder is listed as it is.
bool sourceFiles(const std::string &path, std::vector<std::string> &files);

// The whole content of a regular file; false after saying why on stderr.
bool readSource(const std::string &path, std::string &content);

// `saqut: cannot <what> '<path>': <why>` on stderr; false.
bool cannot(const std::string &what, const std::string &path, const char *why);

} // namespace saqut::driver
