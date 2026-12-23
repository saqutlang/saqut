// The table as data (profile/Categories.h).
#include "profile/Categories.h"

#include "support/CompilerMutation.h"

#include <string>
#include <unordered_map>

namespace saqut::profile {

namespace {

using Table = std::unordered_map<std::string, Kind>;

const Table &runtimeTable() {
    static const Table table = {
#define SAQUT_PROFILE_KIND(identifier, title)
#define SAQUT_PROFILE_RUNTIME(identifier, name) {name, Kind::identifier},
#define SAQUT_PROFILE_STANDARD(identifier, name)
#include "profile/Categories.def"
    };
    return table;
}

const Table &standardTable() {
    static const Table table = {
#define SAQUT_PROFILE_KIND(identifier, title)
#define SAQUT_PROFILE_RUNTIME(identifier, name)
#define SAQUT_PROFILE_STANDARD(identifier, name) {name, Kind::identifier},
#include "profile/Categories.def"
    };
    return table;
}

std::optional<Kind> find(const Table &table, const std::string &name) {
    auto at = table.find(name);
    return at == table.end() ? std::nullopt : std::optional(at->second);
}

} // namespace

const char *title(Kind kind) {
    static const char *const titles[] = {
#define SAQUT_PROFILE_KIND(identifier, title) title,
#define SAQUT_PROFILE_RUNTIME(identifier, name)
#define SAQUT_PROFILE_STANDARD(identifier, name)
#include "profile/Categories.def"
        "your code", "other"};
    return titles[static_cast<int>(kind)];
}

std::optional<Kind> listedKind(const Frame &frame) {
    switch (frame.kind) {
    case FrameKind::User:
        return std::nullopt;
    case FrameKind::Standard: { // "first<int>" is listed as "first<>"
        // mutation 517: the functions of the standard library are not looked up
        if (compilerMutation() == 517)
            return std::nullopt;
        size_t arguments = frame.name.find('<');
        return find(standardTable(), arguments == std::string::npos
                                         ? frame.name
                                         : frame.name.substr(0, arguments) + "<>");
    }
    case FrameKind::Generated:
        if (frame.name.rfind("drop.", 0) == 0)
            return Kind::Release;
        if (frame.name == "__saqut_decimal") // backend/LoweringDebug.cpp
            return Kind::Decimal;
        return find(runtimeTable(), frame.name);
    case FrameKind::Runtime:
    case FrameKind::Foreign:
        return find(runtimeTable(), frame.name);
    }
    return std::nullopt;
}

} // namespace saqut::profile
