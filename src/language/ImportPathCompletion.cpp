// importPathCompletions: what can be written inside the quotes of `import ... from "..."`
// (DECISIONS.md L-11, K-78): the standard modules, and the `.sqt` files and directories next to the
// importing file. One directory level is read for each request.
#include "driver/StandardLibrary.h"
#include "frontend/Lexer.h"
#include "frontend/Parser.h"
#include "language/Completion.h"
#include "language/CursorContext.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>

namespace saqut::language {

namespace fs = std::filesystem;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// A directory this large is cut off: the server answers one request at a time.
constexpr size_t kMaxEntries = 5000;

// Whether `import { name }` can name this top level declaration of a standard module.
bool isImportable(const SyntaxNode &node) {
    if (!node.exported || node.text.substr(0, 2) == "__")
        return false;
    if (node.kind != NodeKind::Function)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child->kind == NodeKind::ParameterList && !child->children.empty()) {
            std::string_view first = child->children.front()->text;
            return first != "self" && first != "type"; // a member, written `value.name()`
        }
    return true;
}

// The standard modules with something to import, read from their embedded sources once. `string`
// and `array` only hold members, `channel` and `sync` only hidden types.
const std::vector<std::string> &importableStandardModules() {
    static const std::vector<std::string> modules = [] {
        std::vector<std::string> names;
        for (const driver::StandardSource &source : driver::standardSources()) {
            frontend::DiagnosticSink sink;
            frontend::SourceFile file(source.name, source.text);
            frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
            const auto &items = tree.root->children;
            if (compilerMutation() == 420 || // mutation 420: every embedded file is listed
                std::any_of(items.begin(), items.end(),
                            [](const SyntaxNode *item) { return isImportable(*item); }))
                names.push_back(source.name);
        }
        return names;
    }();
    return modules;
}

// The text between the quotes for `name`; nullopt when it cannot be written there.
std::optional<std::string> writtenName(const std::string &name) {
    std::string result;
    for (char c : name) {
        if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < ' ')
            return std::nullopt;
        result += c;
        if (c == '{' || c == '}')
            result += c; // `{{` is a literal brace
    }
    return result;
}

Completion entry(std::string text, SymbolKind kind, const char *detail,
                 frontend::SourceSpan replace) {
    Completion result;
    result.name = std::move(text);
    result.detail = detail;
    result.kind = kind;
    result.replace = replace;
    return result;
}

struct Segment {
    frontend::SourceSpan file;      // what a file or module name replaces
    frontend::SourceSpan directory; // also the `/` that already follows
};

void addDirectory(std::vector<Completion> &result, const fs::path &directory,
                  const fs::path &importer, const Segment &segment) {
    std::vector<Completion> directories, files;
    std::error_code error;
    fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, error);
    size_t seen = 0;
    for (; !error && it != fs::directory_iterator() && seen < kMaxEntries;
         it.increment(error), ++seen) {
        std::string raw = it->path().filename().string();
        std::optional<std::string> name = writtenName(raw);
        if (!name || (raw.front() == '.' && compilerMutation() != 421)) // mutation 421: hidden
            continue;
        std::error_code ignored; // a looping or dangling link is neither
        if (it->is_directory(ignored)) {
            Completion item =
                entry(*name + "/", SymbolKind::Folder, "directory", segment.directory);
            item.retrigger = compilerMutation() != 422; // mutation 422: no new list after it
            directories.push_back(std::move(item));
        } else if (it->path().extension() == ".sqt" && it->is_regular_file(ignored)) {
            if (fs::equivalent(it->path(), importer, ignored) &&
                compilerMutation() != 423) // mutation 423: the file imports itself
                continue;
            files.push_back(entry(*name, SymbolKind::File, "file", segment.file));
        }
    }
    auto byName = [](const Completion &a, const Completion &b) { return a.name < b.name; };
    for (std::vector<Completion> *group : {&files, &directories}) {
        std::sort(group->begin(), group->end(), byName);
        std::move(group->begin(), group->end(), std::back_inserter(result));
    }
}

} // namespace

std::optional<std::vector<Completion>> importPathCompletions(const frontend::SourceFile &file,
                                                             size_t offset) {
    std::optional<PathString> path = importPathAt(file, offset);
    if (!path)
        return std::nullopt;
    std::string_view text = file.text();
    std::string_view typed = text.substr(path->begin, offset - path->begin);
    size_t slash = typed.rfind('/');
    size_t segmentBegin = slash == std::string_view::npos ? path->begin : path->begin + slash + 1;
    if (compilerMutation() == 425) // mutation 425: the whole path is replaced
        segmentBegin = path->begin;
    size_t segmentEnd = std::min(text.find('/', offset), path->end);
    auto span = [&](size_t end) {
        return frontend::SourceSpan{file.id(), static_cast<uint32_t>(segmentBegin),
                                    static_cast<uint32_t>(end)};
    };
    bool slashFollows = segmentEnd < path->end && compilerMutation() != 426; // mutation 426: `//`
    Segment segment{span(segmentEnd), span(slashFollows ? segmentEnd + 1 : segmentEnd)};

    std::vector<Completion> result;
    std::string prefix =
        slash == std::string_view::npos
            ? std::string()
            : frontend::decodeStringLiteral("\"" + std::string(typed.substr(0, slash + 1)) + "\"");
    if (prefix.empty())
        for (const std::string &name : importableStandardModules())
            result.push_back(entry(name, SymbolKind::Module, "standard module", segment.file));
    // an unsaved buffer has no directory; an import path is never absolute
    fs::path importer(file.name());
    std::error_code ignored;
    if (importer.is_absolute() && !fs::path(prefix).is_absolute() &&
        fs::is_directory(importer.parent_path(), ignored))
        addDirectory(result, (importer.parent_path() / prefix).lexically_normal(), importer,
                     segment);
    return result;
}

} // namespace saqut::language
