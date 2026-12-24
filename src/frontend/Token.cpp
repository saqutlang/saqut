// Token kind names, spellings and the keyword table (issue #311 step 2).
#include "frontend/Token.h"
#include "support/CompilerMutation.h"

#include <string>
#include <unordered_map>

namespace saqut::frontend {

std::string_view tokenKindName(TokenKind kind) {
    switch (kind) {
#define TOKEN(name)                                                                                \
    case TokenKind::name:                                                                          \
        return #name;
#define KEYWORD(name, text)                                                                        \
    case TokenKind::name:                                                                          \
        return #name;
#define RESERVED(name, text)                                                                       \
    case TokenKind::name:                                                                          \
        return #name;
#define PUNCT(name, text)                                                                          \
    case TokenKind::name:                                                                          \
        return #name;
#include "frontend/TokenKinds.def"
    }
    return "Unknown";
}

std::string_view tokenKindSpelling(TokenKind kind) {
    switch (kind) {
#define KEYWORD(name, text)                                                                        \
    case TokenKind::name:                                                                          \
        return text;
#define RESERVED(name, text)                                                                       \
    case TokenKind::name:                                                                          \
        return text;
#define PUNCT(name, text)                                                                          \
    case TokenKind::name:                                                                          \
        return text;
#include "frontend/TokenKinds.def"
    case TokenKind::EndOfFile:
        return "end of file";
    case TokenKind::Identifier:
        return "identifier";
    case TokenKind::IntegerLiteral:
        return "integer";
    case TokenKind::DoubleLiteral:
        return "decimal number";
    case TokenKind::StringLiteral:
        return "string";
    default:
        return "invalid token";
    }
}

bool isTypeKeyword(TokenKind kind) {
    switch (kind) {
    case TokenKind::Bool:
    case TokenKind::Byte:
    case TokenKind::Int:
    case TokenKind::Uint:
    case TokenKind::Long:
    case TokenKind::Ulong:
    case TokenKind::Double:
    case TokenKind::Decimal:
    case TokenKind::String:
        return true;
    default:
        return false;
    }
}

bool isReservedKeyword(TokenKind kind) {
    switch (kind) {
#define RESERVED(name, text) case TokenKind::name:
#include "frontend/TokenKinds.def"
        return true;
    default:
        return false;
    }
}

TokenKind keywordKind(std::string_view text) {
    static const std::unordered_map<std::string_view, TokenKind> table = {
#define KEYWORD(name, spelling) {spelling, TokenKind::name},
#define RESERVED(name, spelling) {spelling, TokenKind::name},
#include "frontend/TokenKinds.def"
    };
    auto it = table.find(text);
    if (compilerMutation() == 880 && text == "defer") // mutation 880: one word stays a name
        return TokenKind::Identifier;
    return it == table.end() ? TokenKind::Identifier : it->second;
}

} // namespace saqut::frontend
