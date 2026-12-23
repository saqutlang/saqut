// The built-in LightIR programs: built with lir::Builder, JIT compiled and called from C++.
#pragma once

#include "lightir/Builder.h"

namespace saqut::driver {

// with --debug the tests attach locations to a fake source file (test.saq)
extern unsigned gSrc;

void buildFib(lir::Module &m);
void buildSum(lir::Module &m);
void buildDecimal(lir::Module &m);
void buildSwitch(lir::Module &m);
void buildChecked(lir::Module &m);
void buildAtomics(lir::Module &m);
void buildIndirect(lir::Module &m);
void buildIntrinsics(lir::Module &m);
void buildHost(lir::Module &m, bool x86);
void buildGc(lir::Module &m);

} // namespace saqut::driver
