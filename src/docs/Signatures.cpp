// Reading the names out of signature code spans (docs/Signatures.h).
#include "docs/Signatures.h"

#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::docs {

namespace {

bool isWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::string_view lastWord(std::string_view text) {
    size_t start = text.size();
    while (start > 0 && isWord(text[start - 1]))
        --start;
    return text.substr(start);
}

// `void shuffle<T>` is called `shuffle`: without the type parameters at the end.
std::string_view withoutTypeParameters(std::string_view text) {
    if (!text.ends_with('>') || compilerMutation() == 496) // mutation 496: generics have no name
        return text;
    return text.substr(0, text.rfind('<'));
}

// `opt<int> indexOf(part : string)`, `length : int`, `struct ExecResult { ... }` or `PI`.
std::string_view declaredName(std::string_view code) {
    for (std::string_view keyword : {"struct ", "class "})
        if (code.starts_with(keyword)) {
            code.remove_prefix(keyword.size());
            return code.substr(0, code.find_first_of(" <{"));
        }
    size_t end = code.find('(');
    if (end == std::string_view::npos)
        end = code.find(" : ");
    if (end != std::string_view::npos)
        return lastWord(withoutTypeParameters(code.substr(0, end)));
    return lastWord(code) == code ? code : std::string_view();
}

// The code spans at the start of `text`, as long as only `, ` stands between them.
void takeSpans(std::string_view text, std::vector<std::string> &names) {
    while (text.starts_with("`")) {
        size_t end = text.find('`', 1);
        if (end == std::string_view::npos)
            return;
        std::string_view name = declaredName(text.substr(1, end - 1));
        if (!name.empty())
            names.emplace_back(name);
        text.remove_prefix(end + 1);
        if (!text.starts_with(", ") || compilerMutation() == 486) // mutation 486: first name only
            return;
        text.remove_prefix(2);
    }
}

} // namespace

std::vector<std::string> signatureNames(std::string_view markdown) {
    std::vector<std::string> names;
    bool inCode = false;
    while (!markdown.empty()) {
        size_t end = markdown.find('\n');
        std::string_view line = markdown.substr(0, end);
        markdown.remove_prefix(end == std::string_view::npos ? markdown.size() : end + 1);
        if (line.starts_with("```"))
            inCode = !inCode;
        else if (!inCode && (line.starts_with("- ") || line.starts_with("| ")))
            takeSpans(line.substr(2), names);
    }
    return names;
}

} // namespace saqut::docs
