// .saqut_debug v1: language-specific information that does not fit in DWARF
// (docs/heavyir-debug.md)
//   { [8 x i8] "SQDBG\0\0\0", i32 version = 1, i32 typeCount, i32 fnCount, i32 pad,
//     typeCount x { ptr dwarfName, ptr langKind, ptr desc, ptr irName },
//     fnCount   x { ptr dwarfName, ptr langKind, ptr linkageName, ptr ownerDwarfName } }
#pragma once

#include "heavyir/LowerDescriptors.h"

namespace saqut::hir::lowering {

void emitSaqutDebug(const LowerContext &context, DescriptorEmitter &descriptors,
                    LiteralPool &literals);

} // namespace saqut::hir::lowering
