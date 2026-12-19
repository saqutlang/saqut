#include "compiler/TestPrimitives.h"

namespace saqut::compiler {

static std::vector<TestPrimitive> &registry() {
    static std::vector<TestPrimitive> primitives;
    return primitives;
}

void registerTestPrimitive(const TestPrimitive &primitive) { registry().push_back(primitive); }

const std::vector<TestPrimitive> &testPrimitives() { return registry(); }

} // namespace saqut::compiler
