// DWARF type names (docs/heavyir-debug.md) in saQut spelling.
#include "debugger/Values.h"

#include <cctype>

namespace saqut::debugger {

namespace {

std::string replacedWord(const std::string &word) {
    static const std::pair<const char *, const char *> names[] = {
        {"i32", "int"},   {"u8", "byte"},    {"u32", "uint"},   {"i64", "long"},
        {"u64", "ulong"}, {"f64", "double"}, {"dec", "decimal"}};
    for (const auto &[from, to] : names)
        if (word == from)
            return to;
    return word;
}

} // namespace

std::string writtenTypeName(const std::string &dwarfName) {
    std::string text = dwarfName;
    if (text.size() > 2 && text.compare(text.size() - 2, 2, " *") == 0)
        text.resize(text.size() - 2);
    std::string result, word;
    auto flush = [&] {
        // `saqut::`, `sqt.` and the module prefixes `m5.` are not part of the source name
        size_t dot = word.rfind('.');
        result += replacedWord(dot == std::string::npos ? word : word.substr(dot + 1));
        word.clear();
    };
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (text.compare(i, 7, "saqut::") == 0) {
            i += 6;
            continue;
        }
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.') {
            word += c;
            continue;
        }
        flush();
        result += c;
    }
    flush();
    if (result.rfind("array<", 0) == 0 && result.back() == '>')
        return result.substr(6, result.size() - 7) + "[]";
    return result;
}

} // namespace saqut::debugger
