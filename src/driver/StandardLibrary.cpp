#include "driver/StandardLibrary.h"

#include <string>

namespace saqut::driver {

const StandardSource *findStandardSource(std::string_view name) {
    for (const StandardSource &source : standardSources())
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
