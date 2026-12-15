// Sayı sabitleri: ondalık, onaltılık (0x), ondalıklı, üslü. Kurallar issue #311 adım 2 (KARAR):
// noktanın iki yanında hane şart, baştaki sıfır (007) hata, `_` `0b` `0o` onaltılık kesir hata, u64
// taşması hata. Hatalı sayı tek tanı ve tek Error token olur (art arda tanı yağmuru yok).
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

// Sayı sözcüğündeki ilk hata (varsa). Sözcük sonunda tek tanı yazılır.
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

// Sayıya bitişik harf/rakam/`_` artığı tek hatalı sözcüğe katılır (`1_000`, `0b1`, `12abc`).
std::string trailingMessage(int first) {
    if (first == '_')
        return "sayılarda alt çizgi yok";
    return "sayının hemen ardından harf geldi";
}

} // namespace

Token Lexer::lexNumber() {
    size_t begin = position_;
    NumberError error;
    bool isDouble = false;
    uint64_t value = 0;
    bool overflow = false;

    if (peek() == '.') {
        // `.5`: noktadan önce hane yok.
        ++position_;
        while (isDigit(peek()))
            ++position_;
        error.fail(DiagnosticCode::InvalidNumber, "ondalık sayıda noktadan önce hane gerekir",
                   "`0.5` yaz");
        if (frontendMutation() == 19) {
            // Mutasyon 19: `.5` kabul edilir.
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
                       "`0x` sonrasında en az bir onaltılık hane gerekir", "`0xFF` biçiminde yaz");
        if (peek() == '.' && isWordCharacter(peek(1))) {
            ++position_;
            error.fail(DiagnosticCode::InvalidNumber, "onaltılık sayıda kesir yok");
        }
    } else if (peek() == '0' && (peek(1) == 'X' || peek(1) == 'b' || peek(1) == 'B' ||
                                 peek(1) == 'o' || peek(1) == 'O')) {
        ++position_;
        error.fail(DiagnosticCode::InvalidNumber,
                   std::string("`0") + static_cast<char>(peek()) + "` önekli sayı yok",
                   "yalnız ondalık ve `0x` onaltılık sayılar var");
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
            error.fail(DiagnosticCode::InvalidNumber, "sayı sıfırla başlayamaz (`007`)",
                       "baştaki sıfırları sil");
        if (peek() == '.') {
            if (isDigit(peek(1))) {
                ++position_;
                while (isDigit(peek()))
                    ++position_;
                isDouble = true;
            } else {
                ++position_;
                error.fail(DiagnosticCode::InvalidNumber,
                           "ondalık sayıda noktadan sonra hane gerekir", "`5.0` yaz");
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
                error.fail(DiagnosticCode::InvalidNumber, "üs kısmında hane yok",
                           "`1e5` biçiminde yaz");
        }
    }
    if (isWordCharacter(peek())) {
        error.fail(DiagnosticCode::InvalidNumber, trailingMessage(peek()));
        while (isWordCharacter(peek()))
            ++position_;
    }
    if (!error.failed && !isDouble && overflow && frontendMutation() != 10)
        error.fail(DiagnosticCode::NumberTooLarge,
                   "sayı çok büyük (en fazla 18446744073709551615)");
    Token token = make(isDouble ? TokenKind::DoubleLiteral : TokenKind::IntegerLiteral, begin);
    if (!error.failed && isDouble) {
        double parsed = 0;
        auto result =
            std::from_chars(token.text.data(), token.text.data() + token.text.size(), parsed);
        if (result.ec != std::errc())
            error.fail(DiagnosticCode::NumberTooLarge,
                       "ondalık sayı çift duyarlıklı aralığın dışında");
        token.doubleValue = parsed;
    }
    token.integerValue = value;
    if (error.failed) {
        report(error.code, begin, position_, std::move(error.message), std::move(error.suggestion));
        token.kind = TokenKind::Error;
        token.integerValue = 0;
        token.doubleValue = 0;
    }
    return token;
}

} // namespace saqut::frontend
