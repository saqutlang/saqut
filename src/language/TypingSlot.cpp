// See TypingSlot.h.
#include "language/TypingSlot.h"

#include "frontend/Lexer.h"
#include "language/CallSite.h"

#include <cctype>
#include <string_view>
#include <vector>

namespace saqut::language {

using frontend::Token;
using frontend::TokenKind;

namespace {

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

// Whether the `<` at token `less` opens type arguments: it follows the name of a generic type, and
// that name stands where a type does (`a < MAX` does not).
bool opensArguments(const std::vector<Token> &tokens, size_t less) {
    if (less == 0)
        return false;
    std::string_view name = tokens[less - 1].text;
    if (name == "opt" || name == "channel" || name == "mutex" || name == "atomic" ||
        name == "shared" || name == "weak" || name == "Result")
        return true;
    if (name.empty() || std::isupper(static_cast<unsigned char>(name.front())) == 0)
        return false;
    if (less == 1)
        return true;
    std::string_view before = tokens[less - 2].text;
    for (std::string_view place :
         {":", "new", "<", "{", "}", ";", "export", "public", "private", "protected", "static"})
        if (before == place)
            return true;
    return false;
}

bool isWithinType(const Token &token) {
    if (token.kind == TokenKind::Comma || token.kind == TokenKind::LeftBracket ||
        token.kind == TokenKind::RightBracket)
        return true;
    return !token.text.empty() && isWordByte(token.text.front()) &&
           std::isdigit(static_cast<unsigned char>(token.text.front())) == 0;
}

} // namespace

bool opensTypeArguments(const frontend::SourceFile &file, size_t offset) {
    std::vector<Token> before = tokensBefore(file, wordBegin(file.text(), offset));
    size_t closed = 0;
    for (size_t i = before.size(); i-- > 0;) {
        const Token &token = before[i];
        if (token.kind == TokenKind::Greater) {
            ++closed;
        } else if (token.text == ">>") {
            closed += 2;
        } else if (token.kind == TokenKind::Less) {
            if (closed == 0)
                return opensArguments(before, i);
            --closed;
        } else if (!isWithinType(token)) {
            break;
        }
    }
    return false;
}

bool beginsArgument(const frontend::SourceFile &file, size_t offset) {
    size_t begin = wordBegin(file.text(), offset);
    std::vector<Token> before = tokensBefore(file, begin);
    if (before.empty())
        return false;
    TokenKind last = before.back().kind;
    if (last != TokenKind::LeftParen && last != TokenKind::Comma)
        return false;
    std::vector<CallSite> calls = callsAround(file, begin);
    if (calls.empty())
        return false;
    if (last == TokenKind::Comma)
        return calls.front().argument > 0;
    // the `(` in front of the cursor is that of the call, not of a lambda header inside it
    std::string_view between =
        file.text().substr(calls.front().nameEnd, before.back().span.begin - calls.front().nameEnd);
    return between.find('(') == std::string_view::npos;
}

} // namespace saqut::language
