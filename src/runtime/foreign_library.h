// Where the libraries of `extern` blocks are looked for (DECISIONS.md K-164).
#pragma once

#include <cstddef>
#include <string>

namespace saqut::rt {

// `saqut run` says where the program's file is and where the compiler's own `lib` folder is, an
// empty string for none. An executable says nothing: its own folder is the program's folder.
void setForeignSearchFolders(std::string programFolder, std::string compilerFolder);

// The addresses of functions that a loaded `optional` block has, all of them from one block;
// false when no block has them all. For the runtime's own use of a library that a std module
// loads (tls_transport.cpp): the runtime links none of them.
bool foreignOptionalSymbols(const char *const *names, void **addresses, size_t count);

} // namespace saqut::rt
