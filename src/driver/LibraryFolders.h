// Where `saqut run` and its like look for the libraries of `extern` blocks (DECISIONS.md K-164).
#pragma once

#include <string>

namespace saqut::driver {

// The program's folder is the one of `programPath` (empty: there is no program file); the
// compiler's `lib` folder is searched last. Built executables do not use this.
void searchLibrariesFor(const std::string &programPath);

// The two folders it sets, for a program that has to set them itself (`saqut lab`).
struct LibrarySearch {
    std::string program, compiler;
};
LibrarySearch librarySearchFor(const std::string &programPath);

} // namespace saqut::driver
