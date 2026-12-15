// The frontendtest executable (ctest: `frontend`). It is not part of the CLI.
// Usage: frontendtest [name-filter]; for the mutation script the output format is `[FAIL] name:
// ...` lines.
#include "TestSupport.h"

#include <cstdio>
#include <string>

namespace saqut::frontend::testing {

std::vector<TestCase> &registry() {
    static std::vector<TestCase> cases;
    return cases;
}

namespace {
std::vector<std::string> currentFailures;
}

void recordFailure(const std::string &message) { currentFailures.push_back(message); }

} // namespace saqut::frontend::testing

int main(int argc, char **argv) {
    using namespace saqut::frontend::testing;
    std::string filter = argc > 1 ? argv[1] : "";
    int passed = 0, failed = 0;
    for (const TestCase &testCase : registry()) {
        if (!filter.empty() && testCase.name.find(filter) == std::string::npos)
            continue;
        currentFailures.clear();
        testCase.body();
        if (currentFailures.empty()) {
            ++passed;
            continue;
        }
        ++failed;
        for (const std::string &message : currentFailures)
            std::printf("[FAIL] %s: %s\n", testCase.name.c_str(), message.c_str());
    }
    std::printf("frontend tests: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
