// The functions std/*.sqt declares without a body (DECISIONS.md K-129). Their bodies are the
// runtime's ffi_*.cpp files, which include the generated ForeignPrototypes.h. The table below is
// generated too (tools/GenerateForeign.cpp); only the JIT needs it, an AOT program links by name.
#pragma once

#include <utility>
#include <vector>

namespace saqut::rt {

const std::vector<std::pair<const char *, void *>> &foreignSymbols();

} // namespace saqut::rt
