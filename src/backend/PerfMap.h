// `run --perf`: the addresses of the JIT-compiled functions in the file `perf report` reads them
// from, /tmp/perf-<pid>.map (`start size name`, hexadecimal).
#pragma once

#include <llvm/ExecutionEngine/Orc/LLJIT.h>

#include <map>
#include <string>

namespace saqut::backend {

// Symbol name -> the name in the source. A symbol that is not listed keeps its own.
using SourceNames = std::map<std::string, std::string>;

// Only watches the linker: the code is the same with and without it. A map that cannot be written
// is one warning line on stderr, and the program runs all the same.
void writePerfMap(llvm::orc::LLJIT &jit, const SourceNames &names);

} // namespace saqut::backend
