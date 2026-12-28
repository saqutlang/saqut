#include "language/ProtocolConversion.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <map>

namespace saqut::language {

namespace json = llvm::json;

namespace {

// Protocol numbers of SymbolKind and CompletionItemKind.
int symbolNumber(SymbolKind kind) {
    switch (kind) {
    case SymbolKind::Function:
        return 12;
    case SymbolKind::Method:
        return 6;
    case SymbolKind::Constructor:
        return 9;
    case SymbolKind::Struct:
        return 23;
    case SymbolKind::Class:
        return 5;
    case SymbolKind::Interface:
        return 11;
    case SymbolKind::Enum:
        return 10;
    case SymbolKind::EnumMember:
        return 22;
    case SymbolKind::Field:
        return 8;
    case SymbolKind::Constant:
        return 14;
    case SymbolKind::Variable:
        return 13;
    case SymbolKind::Parameter:
        return 13;
    case SymbolKind::TypeParameter:
        return 26;
    case SymbolKind::Module:
        return 2;
    case SymbolKind::Keyword:
        return 13;
    case SymbolKind::File:
        return 1;
    case SymbolKind::Folder:
        return 13; // not in the outline
    }
    return 13;
}

int completionNumber(SymbolKind kind) {
    switch (kind) {
    case SymbolKind::Function:
        return 3;
    case SymbolKind::Method:
        return 2;
    case SymbolKind::Constructor:
        return 4;
    case SymbolKind::Struct:
        return 22;
    case SymbolKind::Class:
        return 7;
    case SymbolKind::Interface:
        return 8;
    case SymbolKind::Enum:
        return 13;
    case SymbolKind::EnumMember:
        return 20;
    case SymbolKind::Field:
        return 5;
    case SymbolKind::Constant:
        return 21;
    case SymbolKind::Variable:
        return 6;
    case SymbolKind::Parameter:
        return 6;
    case SymbolKind::TypeParameter:
        return 25;
    case SymbolKind::Module:
        return 9;
    case SymbolKind::Keyword:
        return 14;
    case SymbolKind::File:
        return 17;
    case SymbolKind::Folder:
        return 19;
    }
    return 1;
}

// The index of each file is built once per answer.
class Indexes {
  public:
    const LineIndex &of(const frontend::SourceFile &file) {
        return indexes_.try_emplace(&file, file.text()).first->second;
    }

  private:
    std::map<const frontend::SourceFile *, LineIndex> indexes_;
};

json::Value symbolJson(const LineIndex &lines, const Symbol &symbol) {
    // the editor rejects a selection outside the symbol's range and an empty name
    frontend::SourceSpan whole = symbol.span;
    whole.begin = std::min(whole.begin, symbol.nameSpan.begin);
    whole.end = std::max(whole.end, symbol.nameSpan.end);
    json::Object object{{"name", symbol.name.empty() ? json::Value("?") : jsonText(symbol.name)},
                        {"detail", jsonText(symbol.detail)},
                        {"kind", symbolNumber(symbol.kind)},
                        {"range", rangeJson(lines, whole)},
                        {"selectionRange", rangeJson(lines, symbol.nameSpan)}};
    if (!symbol.children.empty())
        object["children"] = symbolsJson(lines, symbol.children);
    return object;
}

// Markdown joins lines; two spaces before the end keep them as the comment has them.
std::string withLineBreaks(const std::string &text) {
    std::string result;
    for (char c : text) {
        if (c == '\n' && !result.empty() && result.back() != '\n')
            result += "  ";
        result += c;
    }
    return result;
}

} // namespace

json::Value jsonText(std::string_view text) {
    llvm::StringRef ref(text.data(), text.size());
    if (json::isUTF8(ref))
        return json::Value(ref.str());
    return json::Value(json::fixUTF8(ref));
}

json::Value positionJson(Position position) {
    return json::Object{{"line", static_cast<int64_t>(position.line)},
                        {"character", static_cast<int64_t>(position.character)}};
}

json::Value rangeJson(const LineIndex &lines, frontend::SourceSpan span) {
    return json::Object{{"start", positionJson(lines.positionAt(span.begin))},
                        {"end", positionJson(lines.positionAt(std::max(span.begin, span.end)))}};
}

json::Value diagnosticJson(const LineIndex &lines, const frontend::Diagnostic &diagnostic) {
    std::string message = diagnostic.message;
    if (!diagnostic.suggestion.empty())
        message += "\n" + diagnostic.suggestion;
    int severity = diagnostic.severity == frontend::Severity::Error     ? 1
                   : diagnostic.severity == frontend::Severity::Warning ? 2
                                                                        : 3;
    json::Object result{{"range", rangeJson(lines, diagnostic.span)},
                        {"severity", severity},
                        {"code", jsonText(frontend::diagnosticCodeName(diagnostic.code))},
                        {"source", "saqut"},
                        {"message", jsonText(message)}};
    // DiagnosticTag.Unnecessary: the editor shows the range faded
    bool unused = diagnostic.code == frontend::DiagnosticCode::UnusedVariable ||
                  diagnostic.code == frontend::DiagnosticCode::UnusedImport ||
                  diagnostic.code == frontend::DiagnosticCode::UnreachableCode;
    if (unused && compilerMutation() != 1269) // mutation 1269: nothing is faded
        result["tags"] = json::Array{1};
    return result;
}

json::Value definitionJson(const Definition &definition, const UriOf &uriOf, bool links) {
    const Location &name = definition.name;
    if (!name.file)
        return nullptr;
    Indexes indexes;
    std::string uri = uriOf(*name.file, name.isStandard);
    json::Value selection = rangeJson(indexes.of(*name.file), name.span);
    if (!links)
        return json::Object{{"uri", jsonText(uri)}, {"range", std::move(selection)}};
    frontend::SourceSpan whole = name.span;
    if (definition.declaration.file == name.file) {
        whole.begin = std::min(whole.begin, definition.declaration.span.begin);
        whole.end = std::max(whole.end, definition.declaration.span.end);
    }
    return json::Array{json::Object{{"targetUri", jsonText(uri)},
                                    {"targetRange", rangeJson(indexes.of(*name.file), whole)},
                                    {"targetSelectionRange", std::move(selection)}}};
}

json::Value locationsJson(const std::vector<Location> &locations, const UriOf &uriOf) {
    Indexes indexes;
    json::Array array;
    for (const Location &location : locations) {
        if (!location.file)
            continue;
        array.push_back(
            json::Object{{"uri", jsonText(uriOf(*location.file, location.isStandard))},
                         {"range", rangeJson(indexes.of(*location.file), location.span)}});
    }
    return array;
}

json::Value hoverJson(const LineIndex &lines, const Hover &hover) {
    std::string markdown = "```saqut\n" + hover.signature + "\n```";
    if (!hover.body.empty())
        markdown += "\n\n```saqut\n" + hover.body + "\n```";
    if (!hover.documentation.empty())
        markdown += "\n\n" + withLineBreaks(hover.documentation);
    return json::Object{
        {"contents", json::Object{{"kind", "markdown"}, {"value", jsonText(markdown)}}},
        {"range", rangeJson(lines, hover.span)}};
}

json::Value symbolsJson(const LineIndex &lines, const std::vector<Symbol> &symbols) {
    json::Array array;
    for (const Symbol &symbol : symbols)
        array.push_back(symbolJson(lines, symbol));
    return array;
}

json::Value signatureHelpJson(const SignatureHelp &help) {
    json::Array signatures;
    for (const CallSignature &signature : help.signatures) {
        // the protocol counts UTF-16 units of the label
        LineIndex label(signature.label);
        json::Array parameters;
        for (const auto &[begin, end] : signature.parameters)
            parameters.push_back(json::Object{
                {"label", json::Array{static_cast<int64_t>(label.positionAt(begin).character),
                                      static_cast<int64_t>(label.positionAt(end).character)}}});
        json::Object object{{"label", jsonText(signature.label)},
                            {"parameters", std::move(parameters)}};
        if (!signature.documentation.empty())
            object["documentation"] = jsonText(signature.documentation);
        signatures.push_back(std::move(object));
    }
    return json::Object{{"signatures", std::move(signatures)},
                        {"activeSignature", static_cast<int64_t>(help.signature)},
                        {"activeParameter", static_cast<int64_t>(help.argument)}};
}

json::Value changesJson(const LineIndex &lines, const std::vector<TextChange> &changes) {
    json::Array array;
    for (const TextChange &change : changes)
        array.push_back(json::Object{{"range", rangeJson(lines, change.span)},
                                     {"newText", jsonText(change.text)}});
    return array;
}

json::Value completionsJson(const LineIndex &lines, const std::vector<Completion> &completions,
                            bool incomplete) {
    json::Array array;
    for (const Completion &completion : completions) {
        json::Object item{{"label", jsonText(completion.name)},
                          {"kind", completionNumber(completion.kind)}};
        if (!completion.detail.empty())
            item["detail"] = jsonText(completion.detail);
        if (!completion.documentation.empty())
            item["documentation"] = jsonText(completion.documentation);
        if (completion.replace)
            item["textEdit"] = json::Object{{"range", rangeJson(lines, *completion.replace)},
                                            {"newText", jsonText(completion.name)}};
        if (completion.retrigger)
            item["command"] =
                json::Object{{"title", "Suggest"}, {"command", "editor.action.triggerSuggest"}};
        if (!completion.origin.empty())
            item["labelDetails"] = json::Object{{"description", jsonText(completion.origin)}};
        if (!completion.sortText.empty())
            item["sortText"] = jsonText(completion.sortText);
        if (!completion.additionalEdits.empty())
            item["additionalTextEdits"] = changesJson(lines, completion.additionalEdits);
        array.push_back(std::move(item));
    }
    if (incomplete)
        return json::Object{{"isIncomplete", true}, {"items", std::move(array)}};
    return array;
}

} // namespace saqut::language
