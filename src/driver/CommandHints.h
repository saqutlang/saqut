// What to say to a command line that names no usable file or command (driver/CommandHints.cpp).
#pragma once

#include <string_view>

namespace saqut::driver {

// `run` and `fmt` take `.sqt` (and the developers' `.hir`, `.lir`): says why `path` is none of
// them, or cannot be opened. The exit code.
int reportUnusableFile(const char *path);

// A first word that is no command: a file named without `.sqt`, or a typing mistake.
int reportUnknownCommand(const char *word, const char *usageLine);
bool isCommandName(std::string_view word);
// `check` of a folder: it takes one file.
int reportFolderForCheck(const char *folder);

} // namespace saqut::driver
