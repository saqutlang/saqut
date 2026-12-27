// Turns the lossless token stream into items with their source places and bracket partners.
#include "format/Items.h"

namespace saqut::format {

using frontend::TokenKind;

size_t characterCount(std::string_view text) {
    size_t count = 0;
    for (unsigned char c : text)
        count += (c & 0xC0) != 0x80;
    return count;
}

namespace {

std::string commentText(std::string_view raw) {
    std::string text;
    for (char c : raw) {
        if (c == '\n')
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
                text.pop_back();
        text += c;
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.pop_back();
    return text;
}

bool isOpener(TokenKind kind) {
    return kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
           kind == TokenKind::LeftBrace;
}

bool isCloser(TokenKind kind) {
    return kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
           kind == TokenKind::RightBrace;
}

void matchBrackets(std::vector<Item> &items) {
    std::vector<int> open;
    for (size_t i = 0; i < items.size(); ++i) {
        if (isOpener(items[i].token.kind)) {
            open.push_back(static_cast<int>(i));
        } else if (isCloser(items[i].token.kind) && !open.empty()) {
            items[i].partner = open.back();
            items[open.back()].partner = static_cast<int>(i);
            open.pop_back();
        }
    }
}

} // namespace

std::vector<Item> makeItems(const std::vector<frontend::Token> &tokens, std::string_view source) {
    std::vector<Item> items;
    size_t line = 1, column = 0, indent = 0, lastLine = 0, offset = 0;
    auto advanceTo = [&](size_t end) {
        for (; offset < end; ++offset) {
            unsigned char c = source[offset];
            if (c == '\n') {
                ++line;
                column = 0;
            } else if ((c & 0xC0) != 0x80) {
                ++column;
            }
        }
    };
    for (const frontend::Token &token : tokens) {
        if (token.kind == TokenKind::Whitespace || token.kind == TokenKind::EndOfFile)
            continue;
        advanceTo(token.span.begin);
        Item item;
        item.token = token;
        item.text = item.isComment() ? commentText(token.text) : std::string(token.text);
        item.line = line;
        item.column = column;
        if (line != lastLine)
            indent = column;
        item.indent = indent;
        advanceTo(token.span.end);
        item.endLine = line;
        item.endColumn = column;
        lastLine = line;
        items.push_back(std::move(item));
    }
    matchBrackets(items);
    return items;
}

} // namespace saqut::format
