// .sqt (frontend0) sürücüsü: derle -> HeavyIR -> çalıştır / AOT / --emit-hir; ve tests/sqt testleri.
#pragma once

#include "backend/Jit.h"

#include <string>
#include <vector>

namespace saqut::driver {

int sqtMain(const std::string &cmd, const char *file, const backend::JitOptions &opts, bool dumpLIR, bool timing,
            int emitHir, const char *outPath, const std::vector<std::string> &progArgs);

// tests/sqt/*.sqt (JIT + AOT, çıktı/sızıntı), tests/sqt-neg/*.sqt (derleme hataları). Başarısız sayısı döner.
int sqtTests(const backend::JitOptions &opts);

} // namespace saqut::driver
