// Number literals: decimal, hexadecimal (0x), fractional, exponent. Rules from issue #311 step 2
// (DECIDED): digits are required on both sides of the point, a leading zero (007) is an error, `_`
// `0b` `0o` and hex fractions are errors, u64 overflow is an error. A bad number gives one
// diagnostic and one Error token (no diagnostic flood).
#include "frontend/FrontendMutation.h"
#include "frontend/Lexer.h"

#include <charconv>
#include <limits>

namespace saqut::frontend {

namespace {

bool isDigit(int c) { return c >= '0' && c <= '9'; }
bool isHexDigit(int c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool isWordCharacter(int c) {
    return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
unsigned hexValue(int c) {
    if (isDigit(c))
        return static_cast<unsigned>(c - '0');
    return static_cast<unsigned>((c | 0x20) - 'a' + 10);
}

// The first error in a number lexeme (if any). One diagnostic is written at the end of the lexeme.
struct NumberError {
    bool failed = false;
    DiagnosticCode code = DiagnosticCode::InvalidNumber;
    std::string message;
    std::string suggestion;

    void fail(DiagnosticCode failureCode, std::string failureMessage,
              std::string failureSuggestion = {}) {
        if (failed)
            return;
        failed = true;
        code = failureCode;
        message = std::move(failureMessage);
        suggestion = std::move(failureSuggestion);
    }
};

// The largest whole number a `decimal` holds (K-138): 2^127 - 1 over 10^18.
bool fitsDecimal(std::string_view digits) {
    constexpr std::string_view largest = "170141183460469231731";
    return digits.size() < largest.size() || (digits.size() == largest.size() && digits <= largest);
}

// Letters/digits/`_` glued to a number join the same bad lexeme (`1_000`, `0b1`, `12abc`).
std::string trailingMessage(int first) {
    if (first == '_')
        return "underscores are not allowed in numbers";
    return "a letter directly follows the number";
}

// The hint of `1.toString()`: the point after a number belongs to the number.
std::string methodOfNumberHint(const std::string &number, std::string_view method) {
    return "to call a method of a number write `(" + number + ")." + std::string(method) + "()`";
}

} // namespace

// The name of `name(` standing here, behind the point of a number; empty otherwise.
std::string_view Lexer::methodAfterPoint() const {
    size_t length = 0;
    while (isWordCharacter(peek(length)))
        ++length;
    if (length == 0 || isDigit(peek()) || peek(length) != '(')
        return {};
    return text_.substr(position_, length);
}

Token Lexer::lexNumber() {
    size_t begin = position_;
    NumberError error;
    bool isDouble = false;
    uint64_t value = 0;
    bool overflow = false;

    if (peek() == '.') {
        // `.5`: no digit before the point.
        ++position_;
        while (isDigit(peek()))
            ++position_;
        error.fail(DiagnosticCode::InvalidNumber, "a decimal number needs a digit before the point",
                   "write `0.5`");
        if (frontendMutation() == 19) {
            // Mutation 19: `.5` is accepted.
            Token token = make(TokenKind::DoubleLiteral, begin);
            token.doubleValue = 0.5;
            return token;
        }
    } else if (peek() == '0' && peek(1) == 'x') {
        position_ += 2;
        size_t digitsBegin = position_;
        while (isHexDigit(peek())) {
            unsigned digit = hexValue(peek());
            if (value > (std::numeric_limits<uint64_t>::max() - digit) / 16)
                overflow = true;
            value = value * 16 + digit;
            ++position_;
        }
        if (position_ == digitsBegin && frontendMutation() != 18)
            error.fail(DiagnosticCode::InvalidNumber,
                       "at least one hexadecimal digit is required after `0x`",
                       "write it as `0xFF`");
        if (peek() == '.' && isWordCharacter(peek(1))) {
            std::string number(text_.substr(begin, position_ - begin));
            ++position_;
            error.fail(DiagnosticCode::InvalidNumber, "hexadecimal numbers cannot have a fraction",
                       methodAfterPoint().empty()
                           ? std::string()
                           : methodOfNumberHint(number, methodAfterPoint()));
        }
    } else if (peek() == '0' && (peek(1) == 'X' || peek(1) == 'b' || peek(1) == 'B' ||
                                 peek(1) == 'o' || peek(1) == 'O')) {
        ++position_;
        error.fail(DiagnosticCode::InvalidNumber,
                   std::string("`0") + static_cast<char>(peek()) +
                       "` prefixed numbers do not exist",
                   "only decimal and `0x` hexadecimal numbers exist");
    } else {
        size_t integerBegin = position_;
        while (isDigit(peek())) {
            unsigned digit = static_cast<unsigned>(peek() - '0');
            if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10)
                overflow = true;
            value = value * 10 + digit;
            ++position_;
        }
        if (text_[integerBegin] == '0' && position_ - integerBegin > 1 && frontendMutation() != 11)
            error.fail(DiagnosticCode::InvalidNumber, "a number cannot start with zero (`007`)",
                       "remove the leading zeros");
        if (peek() == '.' && peek(1) == '.') {
            // `0..10`, the range of other languages: one diagnostic for the whole of it
            std::string first(text_.substr(integerBegin, position_ - integerBegin));
            position_ += 2;
            bool inclusive = peek() == '=';
            if (inclusive)
                ++position_;
            size_t endBegin = position_;
            while (isWordCharacter(peek()))
                ++position_;
            std::string last(text_.substr(endBegin, position_ - endBegin));
            error.fail(DiagnosticCode::InvalidNumber, "there is no `..` range",
                       "count with `for (let i : int = " + first + "; i " + (inclusive ? "<= " : "< ") +
                           (last.empty() ? std::string("end") : last) + "; i += 1)`");
        } else if (peek() == '.') {
            if (isDigit(peek(1))) {
                ++position_;
                while (isDigit(peek()))
                    ++position_;
                isDouble = true;
            } else {
                std::string number(text_.substr(integerBegin, position_ - integerBegin));
                ++position_;
                error.fail(DiagnosticCode::InvalidNumber,
                           "a decimal number needs a digit after the point",
                           methodAfterPoint().empty()
                               ? "write `5.0`"
                               : methodOfNumberHint(number, methodAfterPoint()));
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            size_t afterSign = peek(1) == '+' || peek(1) == '-' ? 2 : 1;
            bool hasDigits = isDigit(peek(afterSign));
            position_ += afterSign;
            while (isDigit(peek()))
                ++position_;
            isDouble = true;
            if (!hasDigits)
                error.fail(DiagnosticCode::InvalidNumber, "the exponent has no digits",
                           "write it as `1e5`");
        }
    }
    if (isWordCharacter(peek())) {
        error.fail(DiagnosticCode::InvalidNumber, trailingMessage(peek()));
        while (isWordCharacter(peek()))
            ++position_;
    }
    std::string_view lexeme = std::string_view(text_).substr(begin, position_ - begin);
    bool wide =
        !error.failed && !isDouble && overflow && !lexeme.starts_with("0x") && fitsDecimal(lexeme);
    if (!error.failed && !isDouble && overflow && !wide && frontendMutation() != 10)
        error.fail(DiagnosticCode::NumberTooLarge,
                   "number too large (maximum 18446744073709551615)");
    Token token = make(isDouble ? TokenKind::DoubleLiteral : TokenKind::IntegerLiteral, begin);
    if (!error.failed && isDouble) {
        double parsed = 0;
        auto result =
            std::from_chars(token.text.data(), token.text.data() + token.text.size(), parsed);
        if (result.ec != std::errc())
            error.fail(DiagnosticCode::NumberTooLarge,
                       "decimal number is outside the double-precision range");
        token.doubleValue = parsed;
    }
    token.integerValue = wide ? std::numeric_limits<uint64_t>::max() : value;
    token.wide = wide;
    if (error.failed) {
        report(error.code, begin, position_, std::move(error.message), std::move(error.suggestion));
        token.kind = TokenKind::Error;
        token.integerValue = 0;
        token.doubleValue = 0;
    }
    return token;
}

} // namespace saqut::frontend
