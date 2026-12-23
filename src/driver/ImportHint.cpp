// See ImportHint.h.
#include "driver/ImportHint.h"

#include "support/CompilerMutation.h"

#include <filesystem>

namespace saqut::driver {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr size_t kMaxHintSources = 3;

} // namespace

std::optional<MissingName> missingName(const frontend::Diagnostic &diagnostic) {
    // the checker writes these three with the name in backticks
    struct Shape {
        DiagnosticCode code;
        std::string_view start;
        Wanted wanted;
    };
    static constexpr Shape kShapes[] = {
        {DiagnosticCode::UndefinedName, "unknown name `", Wanted::Any},
        {DiagnosticCode::UndefinedFunction, "unknown function `", Wanted::Function},
        {DiagnosticCode::NotSupportedYet, "unknown or unsupported type `", Wanted::Type}};
    std::string_view message = diagnostic.message;
    for (const Shape &shape : kShapes) {
        if (diagnostic.code != shape.code || !message.starts_with(shape.start))
            continue;
        if (shape.wanted == Wanted::Type &&
            compilerMutation() == 531) // mutation 531: no import for an unknown type
            continue;
        std::string_view rest = message.substr(shape.start.size());
        size_t end = rest.find('`');
        if (end == std::string_view::npos || end == 0)
            return std::nullopt;
        return MissingName{std::string(rest.substr(0, end)), shape.wanted};
    }
    return std::nullopt;
}

bool accepts(Wanted wanted, NameKind kind) {
    switch (wanted) {
    case Wanted::Any:
        return true;
    case Wanted::Function:
        return kind == NameKind::Function;
    case Wanted::Type:
        return kind == NameKind::Struct || kind == NameKind::Class || kind == NameKind::Interface ||
               kind == NameKind::Enum;
    }
    return false;
}

bool declaresOrImports(const SyntaxNode &unit, std::string_view name) {
    for (const SyntaxNode *item : unit.children) {
        if (item->kind == NodeKind::Import) {
            for (const SyntaxNode *specifier : item->children)
                if (specifier->kind == NodeKind::ImportSpecifier &&
                    (specifier->children.empty() ? specifier->text
                                                 : specifier->children[0]->text) == name)
                    return true;
        } else if (item->kind == NodeKind::Let || item->kind == NodeKind::Const) {
            for (const SyntaxNode *declarator : item->children)
                if (declarator->text == name)
                    return true;
        } else if (item->text == name) {
            return true;
        }
    }
    return false;
}

std::string importHint(const std::string &name, const std::vector<ImportSource> &sources) {
    std::string result;
    size_t count = 0;
    for (const ImportSource &source : sources) {
        if (!source.exported || count == kMaxHintSources)
            continue;
        result += count++ == 0 ? "import it: " : " or ";
        result += "import { " + name + " } from \"" + source.path + "\";";
    }
    if (count != 0)
        return result;
    for (const ImportSource &source : sources) {
        if (count == kMaxHintSources ||
            compilerMutation() == 532) // mutation 532: a private name gives no hint
            break;
        result += (count++ == 0 ? "`" + name + "` is in " : ", ") + source.path;
    }
    return result.empty() ? result : result + " but is not exported";
}

std::optional<std::string> writtenImportPath(const std::string &name) {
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

std::optional<std::string> importPathFrom(const std::string &importer, const std::string &target) {
    std::filesystem::path directory = std::filesystem::path(importer).parent_path();
    return writtenImportPath(
        compilerMutation() == 544 // mutation 544: the file name alone is written
            ? std::filesystem::path(target).filename().string()
            : std::filesystem::path(target).lexically_relative(directory).generic_string());
}

std::vector<ImportSource> importSources(const MissingName &missing, const std::string &importer,
                                        const std::vector<ModuleFile> &files) {
    std::vector<ImportSource> result;
    auto add = [&](const std::vector<ModuleName> &names, const std::string &written) {
        for (const ModuleName &name : names)
            if (name.name == missing.name && accepts(missing.wanted, name.kind))
                result.push_back({written, name.exported});
    };
    for (const StandardModule &module : standardModules())
        add(module.names, module.name);
    for (const ModuleFile &file : files)
        if (std::optional<std::string> written = importPathFrom(importer, file.path))
            add(*file.names, *written);
    return result;
}

} // namespace saqut::driver
