// String literal: single line, escapes `\n \t \r \\ \" \xHH`, `{{`/`}}` are literal braces, a
// single `{`/`}` is reserved for interpolation (an error). Rules from issue #311 step 2 (DECIDED).
// `\x`: only 01..7F, because strings are UTF-8 and NUL-terminated (DECISIONS.md K-5); strict
// choice, confirmed in the report.
#include "frontend/FrontendMutation.h"
#include "frontend/Lexer.h"
#include "frontend/Utf8.h"

namespace saqut::frontend {

namespace {

bool isHexDigit(int c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
unsigned hexValue(int c) {
    if (c >= '0' && c <= '9')
        return static_cast<unsigned>(c - '0');
    return static_cast<unsigned>((c | 0x20) - 'a' + 10);
}

} // namespace

// `position_` is on the backslash. Returns true for a valid escape; otherwise reports, consumes the
// escape and returns false.
bool Lexer::scanEscape() {
    size_t begin = position_;
    int kind = peek(1);
    if (kind < 0 || kind == '\n' || kind == '\r') {
        ++position_; // end of line / end of file is left to the unterminated path
        return true;
    }
    if (kind == 'n' || kind == 't' || kind == 'r' || kind == '\\' || kind == '"') {
        position_ += 2;
        return true;
    }
    if (kind == 'x') {
        position_ += 2;
        if (isHexDigit(peek()) && isHexDigit(peek(1))) {
            unsigned value = hexValue(peek()) * 16 + hexValue(peek(1));
            position_ += 2;
            if (value == 0 || value > 0x7F) {
                report(DiagnosticCode::InvalidEscape, begin, position_,
                       "the `\\x` value must be in 01..7F (strings are UTF-8 and NUL-terminated)",
                       // mutation 1113: a NUL byte gets the hint of a byte above 7F
                       value == 0 && frontendMutation() != 1113
                           ? "a NUL byte cannot be put into a string; keep such bytes in a `byte[]`"
                           : "write the non-ASCII character directly");
                return false;
            }
            return true;
        }
        report(DiagnosticCode::InvalidEscape, begin, position_,
               "exactly two hexadecimal digits are required after `\\x`", "write it as `\\x41`");
        return false;
    }
    size_t length = utf8SequenceLength(text_, begin + 1);
    position_ += 1 + (length == 0 ? 1 : length);
    if (frontendMutation() == 15)
        return true; // mutation 15: unknown escapes are accepted
    std::string shown(text_.substr(begin, position_ - begin));
    report(DiagnosticCode::InvalidEscape, begin, position_,
           "unknown escape `" + shown + "`; valid escapes: \\n \\t \\r \\\\ \\\" \\xHH",
           kind == '0' ? "a NUL byte cannot be put into a string" : "");
    return false;
}

// `{{` / `}}` are literal braces; a single brace is an error (reserved for interpolation).
bool Lexer::scanBrace(char brace) {
    size_t begin = position_;
    if (peek(1) == brace && frontendMutation() != 14) {
        position_ += 2;
        return true;
    }
    ++position_;
    report(DiagnosticCode::UnsupportedSyntax, begin, position_,
           std::string("a single `") + brace + "` inside a string is reserved for interpolation",
           std::string("write `") + brace + brace + "` for the literal character");
    return false;
}

Token Lexer::lexString() {
    size_t begin = position_;
    ++position_;
    bool failed = false;
    for (;;) {
        int c = peek();
        if (c < 0 || ((c == '\n' || c == '\r') && frontendMutation() != 21)) {
            report(DiagnosticCode::UnterminatedString, begin, position_,
                   "unterminated string: closing `\"` expected before the line ends "
                   "(multi-line strings are not supported)",
                   "strings are single-line; add the closing `\"` or join lines with +");
            failed = true;
            break;
        }
        if (c == '"') {
            ++position_;
            break;
        }
        bool ok = true;
        if (c == '\\')
            ok = scanEscape();
        else if (c == '{' || c == '}')
            ok = scanBrace(static_cast<char>(c));
        else
            ++position_;
        failed = failed || !ok;
    }
    return make(failed ? TokenKind::Error : TokenKind::StringLiteral, begin);
}

std::string decodeStringLiteral(std::string_view raw) {
    std::string decoded;
    if (raw.size() < 2)
        return decoded;
    raw = raw.substr(1, raw.size() - 2);
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if ((c == '{' || c == '}') && i + 1 < raw.size() && raw[i + 1] == c) {
            decoded += c;
            ++i;
        } else if (c != '\\' || i + 1 >= raw.size()) {
            decoded += c;
        } else {
            char escape = raw[++i];
            if (escape == 'n')
                decoded += '\n';
            else if (escape == 't')
                decoded += '\t';
            else if (escape == 'r')
                decoded += '\r';
            else if (escape == 'x' && i + 2 < raw.size() && isHexDigit(raw[i + 1]) &&
                     isHexDigit(raw[i + 2])) {
                decoded += static_cast<char>(hexValue(raw[i + 1]) * 16 + hexValue(raw[i + 2]));
                i += 2;
            } else
                decoded += escape; // `\\` and `\"`
        }
    }
    return decoded;
}

} // namespace saqut::frontend
