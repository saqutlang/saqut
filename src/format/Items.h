// The tokens the formatter lays out: every token and comment of a file without the blanks, plus
// what the syntax tree says about each of them (ItemRoles.cpp).
#pragma once

#include "frontend/SyntaxTree.h"
#include "frontend/Token.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace saqut::format {

enum Role : uint32_t {
    kBlockOpen = 1u << 0,     // `{` of a body or a declaration: opens to the next line
    kLiteralOpen = 1u << 1,   // `{` of a struct value
    kImportOpen = 1u << 2,    // `{` of an import list
    kMayStayInline = 1u << 3, // a block `{` that may keep its one line
    kItemStart = 1u << 4,     // first token of a statement, member or case
    kCaseBodyItem = 1u << 5,  // a statement under a `case` label: one level deeper
    kMayFollowCase = 1u << 6, // `yield` or `{` that may stay on the line of its `case`
    kGeneric = 1u << 7,       // `<` or `>` that is not a comparison
    kPrefix = 1u << 8,        // unary `-` `!` `~`
    kBinary = 1u << 9,        // operator between two operands
    kCaseColon = 1u << 10,
    kShiftSecond = 1u << 11, // the second `>` of `>>`
    kSpacedParen = 1u << 12, // `lock (`
    kCaseLabel = 1u << 13,   // `case` or `default`
    kPrefixWord = 1u << 14,  // `share`: a space follows
};

struct Item {
    frontend::Token token;
    std::string text;     // as written; a comment without its trailing blanks
    size_t line = 1;      // source line of the first character
    size_t endLine = 1;   // source line of the last character
    size_t column = 0;    // source column in characters
    size_t indent = 0;    // source column of the first item on its line
    size_t endColumn = 0; // source column behind the last character
    uint32_t roles = 0;
    int partner = -1; // bracket: the index of the other one
    int anchor = -1;  // block `{`: the item whose line the block is indented from

    bool is(frontend::TokenKind kind) const { return token.kind == kind; }
    bool has(uint32_t role) const { return (roles & role) != 0; }
    bool isComment() const {
        return token.kind == frontend::TokenKind::LineComment ||
               token.kind == frontend::TokenKind::BlockComment;
    }
};

// The number of characters (code points) of UTF-8 text.
size_t characterCount(std::string_view text);

std::vector<Item> makeItems(const std::vector<frontend::Token> &tokens, std::string_view source);
void assignRoles(std::vector<Item> &items, const frontend::SyntaxNode &root);
// `Box<int>= v`: the lexer reads `>=`, the parser takes it apart. It becomes `>` and `=` here, so
// that it is written `> =`. Call after assignRoles; true when a token was split (roles are then to
// be assigned again).
bool splitTypeClosers(const std::vector<Item> &items, std::vector<frontend::Token> &tokens);

} // namespace saqut::format
