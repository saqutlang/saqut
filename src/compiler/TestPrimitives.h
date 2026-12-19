// Hidden primitives that exist only while the sqt tests run (DECISIONS.md K-78). The standard
// library has no primitive of its own yet; the tests of the mechanism (a std file may call a
// hidden primitive, any other file may not) register one here before they compile a program.
// A production run never registers anything, so the table stays empty.
#pragma once

#include <string>
#include <vector>

namespace saqut::compiler {

// A hidden primitive `long name(long)` bound to the runtime symbol `symbol`.
struct TestPrimitive {
    std::string name, symbol;
};

void registerTestPrimitive(const TestPrimitive &primitive);
const std::vector<TestPrimitive> &testPrimitives();

} // namespace saqut::compiler
