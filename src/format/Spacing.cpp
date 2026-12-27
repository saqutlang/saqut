// The blank between two items: one space unless a rule says none.
#include "format/Spacing.h"
#include "support/CompilerMutation.h"

namespace saqut::format {

using frontend::TokenKind;

namespace {

bool isKeywordText(const Item &item) {
    unsigned char first = item.text.empty() ? 0 : item.text.front();
    return first >= 'a' && first <= 'z';
}

// A name, or what a `(` or `[` can follow without a space: `f(`, `a[`, `int(`, `x.from(`.
bool endsOperand(const Item *before, const Item &item) {
    // `share [1, 2]`, `defer (f)`: a word in front of an operand is not one (mutation 1343)
    if (item.has(kPrefixWord) && compilerMutation() != 1343)
        return false;
    if (item.is(TokenKind::Identifier) || item.is(TokenKind::RightParen) ||
        item.is(TokenKind::RightBracket) || item.is(TokenKind::This) || item.is(TokenKind::Super) ||
        item.is(TokenKind::Void) || item.is(TokenKind::Weak) || item.is(TokenKind::StringLiteral) ||
        frontend::isTypeKeyword(item.token.kind) ||
        // `set.union(...)`; `in` is the one reserved word of the syntax: `in [1, 2]`
        (frontend::isReservedKeyword(item.token.kind) &&
         (!item.is(TokenKind::In) || compilerMutation() == 1243) && // 1243: `in[`
         !item.is(TokenKind::Defer)))
        return true;
    if (item.has(kGeneric) && item.is(TokenKind::Greater))
        return true;
    return before && before->is(TokenKind::Dot) && isKeywordText(item);
}

bool noSpaceAfter(const Item &previous) {
    return previous.is(TokenKind::LeftParen) || previous.is(TokenKind::LeftBracket) ||
           previous.is(TokenKind::Dot) || previous.is(TokenKind::Ellipsis) ||
           previous.has(kLiteralOpen);
}

bool noSpaceBefore(const Item &current) {
    return current.is(TokenKind::Comma) || current.is(TokenKind::Semicolon) ||
           current.is(TokenKind::RightParen) || current.is(TokenKind::RightBracket);
}

} // namespace

bool spaceBetween(const Item *before, const Item &previous, const Item &current,
                  bool closesLiteral) {
    if (noSpaceAfter(previous) || noSpaceBefore(current))
        return false;
    if (previous.isComment() || current.isComment())
        return true;
    if (previous.is(TokenKind::LeftBrace) && current.is(TokenKind::RightBrace))
        return false;
    if (current.is(TokenKind::RightBrace) && closesLiteral)
        return false;
    if (current.is(TokenKind::Dot))
        return previous.is(TokenKind::IntegerLiteral) &&
               current.token.span.begin != previous.token.span.end;
    if (previous.has(kPrefix)) // `- -x` must not become one token
        return current.is(TokenKind::Minus) && previous.is(TokenKind::Minus);
    if (current.is(TokenKind::Question) || current.has(kCaseColon) || current.has(kShiftSecond))
        return false;
    if (current.has(kGeneric) || (previous.has(kGeneric) && previous.is(TokenKind::Less)))
        return false;
    if (previous.has(kGeneric) && previous.is(TokenKind::Greater))
        return !(current.is(TokenKind::LeftParen) || current.is(TokenKind::LeftBracket) ||
                 current.is(TokenKind::Dot) || current.is(TokenKind::Question));
    if (current.is(TokenKind::LeftParen) && !previous.has(kBinary))
        return current.has(kSpacedParen) || !endsOperand(before, previous);
    if (current.is(TokenKind::LeftBracket) && !previous.has(kBinary))
        return !endsOperand(before, previous);
    // mutation 1232: no space before `:` of a type annotation
    if (compilerMutation() == 1232 && current.is(TokenKind::Colon))
        return false;
    return true;
}

} // namespace saqut::format
