// See ContextCompletion.h.
#include "language/ContextCompletion.h"

#include "compiler/ProgramInfo.h"
#include "frontend/Lexer.h"
#include "language/Completion.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;
using frontend::Token;
using frontend::TokenKind;

namespace {

constexpr std::string_view kModifiers[] = {"public", "private", "protected",
                                           "static", "virtual", "override"};
constexpr std::string_view kTypeWords[] = {"void", "bool",    "byte",   "int",     "uint",
                                           "long", "ulong",   "double", "decimal", "string",
                                           "opt",  "channel", "mutex",  "weak"};
constexpr std::string_view kExternTypes[] = {
    "bool", "byte", "int", "uint",   "long",    "ulong",  "double", "f32",
    "i8",   "i16",  "u16", "c_long", "c_ulong", "size_t", "string", "opt"};

bool isWordByte(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }

size_t wordBegin(std::string_view text, size_t offset) {
    while (offset > 0 && isWordByte(text[offset - 1]))
        --offset;
    return offset;
}

std::vector<Token> tokensBefore(const frontend::SourceFile &file, size_t limit) {
    frontend::DiagnosticSink sink;
    std::vector<Token> result;
    for (const Token &token : frontend::lexAll(file, sink))
        if (!token.isTrivia() && token.kind != TokenKind::EndOfFile && token.span.end <= limit)
            result.push_back(token);
    return result;
}

bool isModifier(std::string_view word) {
    return std::find(std::begin(kModifiers), std::end(kModifiers), word) != std::end(kModifiers);
}

// The `{` still open in front of token `end`; tokens.size() at file level.
size_t innermostBrace(const std::vector<Token> &tokens, size_t end) {
    int depth = 0;
    for (size_t i = end; i-- > 0;) {
        if (tokens[i].text == "}")
            ++depth;
        else if (tokens[i].text == "{" && depth-- == 0)
            return i;
    }
    return tokens.size();
}

enum class Body { Other, Class, Interface, Struct, Extern };

// What the `{` at token `brace` opens.
Body bodyOf(const std::vector<Token> &tokens, size_t brace) {
    // `public { ... }` groups members of the class around it
    if (brace > 0 && isModifier(tokens[brace - 1].text)) {
        size_t outer = innermostBrace(tokens, brace);
        return outer == tokens.size() ? Body::Other : bodyOf(tokens, outer);
    }
    for (size_t i = brace; i-- > 0;) {
        std::string_view word = tokens[i].text;
        if (word == ";" || word == "{" || word == "}" || word == ")" || word == "=")
            break;
        if (word == "class")
            return Body::Class;
        if (word == "interface")
            return Body::Interface;
        if (word == "struct")
            return Body::Struct;
        if (word == "extern")
            return Body::Extern;
    }
    return Body::Other;
}

void word(std::vector<Completion> &result, std::string_view text, const char *detail) {
    result.push_back({std::string(text), detail, {}, SymbolKind::Keyword});
}

// The types the file can name (also used for type arguments): its own and imported ones, and the
// built-in words.
void types(std::vector<Completion> &result, const compiler::CheckedProgram &checked,
           size_t module) {
    for (Completion &item : topLevelCompletions(checked, module))
        if (item.kind == SymbolKind::Struct || item.kind == SymbolKind::Class ||
            item.kind == SymbolKind::Interface || item.kind == SymbolKind::Enum)
            result.push_back(std::move(item));
    for (std::string_view type : kTypeWords)
        word(result, type, "type");
}

// `class A extends |`, `class A implements B, |`: the classes or interfaces the header may name.
std::optional<std::vector<Completion>> bases(const compiler::CheckedProgram &checked, size_t module,
                                             const std::vector<Token> &tokens) {
    for (size_t i = tokens.size(); i-- > 0;) {
        std::string_view text = tokens[i].text;
        if (text == "{" || text == ";" || text == "}" || text == "(")
            break;
        if (text != "extends" && text != "implements")
            continue;
        if (i + 1 != tokens.size() && tokens.back().text != ",")
            break;
        size_t head = i;
        while (head > 0 && tokens[head - 1].text != "class")
            --head;
        if (head == 0) // `<T : ...>` of a function has neither
            break;
        SymbolKind kind = text == "extends" ? SymbolKind::Class : SymbolKind::Interface;
        std::vector<Completion> result;
        for (Completion &item : topLevelCompletions(checked, module))
            if (item.kind == kind && item.name != tokens[head].text)
                result.push_back(std::move(item));
        return result;
    }
    return std::nullopt;
}

// `<T : |`: the built-in constraints and the interfaces.
std::optional<std::vector<Completion>> constraints(const compiler::CheckedProgram &checked,
                                                   size_t module,
                                                   const std::vector<Token> &tokens) {
    size_t count = tokens.size();
    if (count < 4 || tokens.back().text != ":")
        return std::nullopt;
    for (size_t i = count - 2; i-- > 1;) {
        std::string_view text = tokens[i].text;
        if (text == "(" || text == "{" || text == "}" || text == ";" || text == "=")
            return std::nullopt;
        if (text != "<")
            continue;
        std::vector<Completion> result;
        for (std::string_view name : {"Equatable", "Comparable", "Hashable", "Serializable"})
            word(result, name, "constraint");
        for (Completion &item : topLevelCompletions(checked, module))
            if (item.kind == SymbolKind::Interface)
                result.push_back(std::move(item));
        return result;
    }
    return std::nullopt;
}

const SyntaxNode *switchAround(const SyntaxNode &node, size_t offset) {
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            if (const SyntaxNode *found = switchAround(*child, offset))
                return found;
    bool isSwitch =
        node.kind == NodeKind::SwitchStatement || node.kind == NodeKind::SwitchExpression;
    return isSwitch && offset > node.span.begin && offset <= node.span.end ? &node : nullptr;
}

} // namespace

std::vector<Completion> typeCompletions(const compiler::CheckedProgram &checked, size_t module) {
    std::vector<Completion> result;
    types(result, checked, module);
    for (std::string_view type : {"Result", "atomic", "shared"})
        word(result, type, "type");
    return result;
}

std::optional<std::vector<Completion>> contextCompletions(const compiler::CheckedProgram &checked,
                                                          const frontend::SourceFile &file,
                                                          size_t offset) {
    std::vector<Token> tokens = tokensBefore(file, wordBegin(file.text(), offset));
    size_t module = file.id();
    if (tokens.empty() || module >= checked.program().modules.size())
        return std::nullopt;
    if (auto listed = bases(checked, module, tokens))
        return listed;
    if (auto listed = constraints(checked, module, tokens))
        return listed;
    size_t brace = innermostBrace(tokens, tokens.size());
    if (brace == tokens.size())
        return std::nullopt;
    Body body = bodyOf(tokens, brace);
    std::string_view last = tokens.back().text;
    bool memberStart = last == "{" || last == "}" || last == ";" || isModifier(last);
    bool parameterStart = last == "(" || last == ",";
    bool typeStart = last == ":";
    std::vector<Completion> result;
    if (body == Body::Class && memberStart) {
        for (std::string_view modifier : kModifiers)
            if (modifier != last)
                word(result, modifier, "keyword");
        types(result, checked, module);
    } else if (body == Body::Interface && memberStart) {
        types(result, checked, module);
    } else if (body == Body::Struct && memberStart) {
        return result; // a field begins with its new name
    } else if (body == Body::Extern &&
               (memberStart || parameterStart || typeStart || last == "borrowed")) {
        if (parameterStart) {
            word(result, "out", "keyword"); // a parameter begins with its name otherwise
            return result;
        }
        for (std::string_view type : kExternTypes)
            word(result, type, "C type");
        if (!typeStart) {
            word(result, "void", "C type");
            for (std::string_view item : {"handle", "struct", "borrowed"})
                word(result, item, "keyword");
        }
    } else {
        return std::nullopt;
    }
    return result;
}

void addEnumValues(std::vector<Completion> &result, const compiler::CheckedProgram &patched,
                   const frontend::SourceFile &file, size_t offset) {
    size_t begin = wordBegin(file.text(), offset);
    std::vector<Token> tokens = tokensBefore(file, begin);
    if (tokens.empty() || file.id() >= patched.sources().modules.size())
        return;
    Ty wanted = patched.program().record.probe.expected;
    if (tokens.back().text == "case") {
        const SyntaxNode *found = switchAround(*patched.sources().modules[file.id()].unit, begin);
        if (found == nullptr || found->children.empty())
            return;
        auto type = patched.program().types.find(found->children[0]);
        wanted = type == patched.program().types.end() ? Ty::Error : type->second;
    }
    while (wanted.is(TyKind::Optional) || wanted.is(TyKind::Result))
        wanted = wanted.element();
    if (!wanted.is(TyKind::Enum))
        return;
    const compiler::EnumInfo &info = *wanted.enumInfo();
    std::vector<Completion> values;
    for (const compiler::EnumMember &member : info.members) {
        Completion value{info.name + "." + member.name, info.name, {}, SymbolKind::EnumMember};
        std::string place = std::to_string(values.size());
        value.sortText = "!" + std::string(5 - std::min<size_t>(place.size(), 5), '0') + place;
        values.push_back(std::move(value));
    }
    result.insert(result.begin(), values.begin(), values.end());
}

} // namespace saqut::language
