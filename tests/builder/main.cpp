// Builder testlerinin yürütülebilir dosyası (ctest: `builder`). CLI'ın parçası değildir; docs/ARCHITECTURE.md §6.
#include "backend/Jit.h"
#include "driver/BuilderTests.h"

int main() {
    saqut::backend::JitOptions options;
    return saqut::driver::builderTests(options) ? 1 : 0;
}
