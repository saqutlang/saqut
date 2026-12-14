// Debug sözleşmesi testleri: DWARF doğrulaması, .saqut_debug, lldb (AOT + JIT). lldb zorunlu.
#pragma once

#include "backend/Jit.h"

namespace saqut::driver {

// Başarısız test sayısını döner.
int debugTests(const backend::JitOptions &opts);

} // namespace saqut::driver
