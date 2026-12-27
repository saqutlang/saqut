// The way from a .hir file to a verified module and from there to verified LightIR.
#pragma once

#include "heavyir/HIR.h"
#include "lightir/IR.h"

#include <memory>
#include <string>
#include <vector>

namespace saqut::driver {

bool readFile(const std::string &path, std::string &out);

// Parse + verify. On error writes the first one to `error` ("file:line:column: message") and all
// verifier errors to `allErrors`.
std::unique_ptr<hir::Module> loadHir(const std::string &path, std::string &error,
                                     std::vector<std::string> *allErrors = nullptr);

// Lower + verify the LightIR (a lowering error = a compiler bug)
std::unique_ptr<lir::Module> lowerChecked(const hir::Module &module, std::string &error,
                                          bool debug = false, bool profile = false,
                                          bool linesForRemarks = false,
                                          bool markCounters = false);

// A `@main` the driver can call: `func i64 @main()` or `func void @main()`. Reports its absence.
bool checkEntryPoint(const hir::Module &module);

} // namespace saqut::driver
