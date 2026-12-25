// Where the libraries of `extern` blocks are looked for (DECISIONS.md K-164).
#pragma once

#include <string>

namespace saqut::rt {

// `saqut run` says where the program's file is and where the compiler's own `lib` folder is, an
// empty string for none. An executable says nothing: its own folder is the program's folder.
void setForeignSearchFolders(std::string programFolder, std::string compilerFolder);

} // namespace saqut::rt
