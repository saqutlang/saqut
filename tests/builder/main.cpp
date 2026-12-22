// Executable of the Builder tests (ctest: `builder`). Not part of the CLI; see docs/ARCHITECTURE.md §6.
#include "backend/Jit.h"
#include "builder/BuilderTests.h"

int main() {
    saqut::backend::JitOptions options;
    return saqut::driver::builderTests(options) ? 1 : 0;
}
