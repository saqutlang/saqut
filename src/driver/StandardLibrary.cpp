#include "driver/StandardLibrary.h"

#include <string>

namespace saqut::driver {

static std::vector<StandardSource> &testSources() {
    static std::vector<StandardSource> sources;
    return sources;
}

void registerTestStandardSource(const char *name, const char *text) {
    testSources().push_back({name, text});
}

const StandardSource *findStandardSource(std::string_view name) {
    for (const StandardSource &source : standardSources())
        if (name == source.name)
            return &source;
    for (const StandardSource &source : testSources())
        if (name == source.name)
            return &source;
    return nullptr;
}

const std::vector<std::string_view> &implicitStandardModules() {
    static const std::vector<std::string_view> names = {"string", "array"};
    return names;
}

std::string standardFileName(std::string_view name) { return "std/" + std::string(name) + ".sqt"; }

} // namespace saqut::driver
