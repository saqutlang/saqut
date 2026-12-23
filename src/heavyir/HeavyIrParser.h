// Internal class of the .hir parser (Parser.h is the public interface). A "dumb" parser: it
// reads what is written, does no type inference and only resolves names; it builds IR only through
// Builder calls (issue #310, DECISIONS.md K-44). Implementation files: Parser.cpp (top level),
// ParserDebug.cpp, ParserDeclarations.cpp, ParserFunctions.cpp, ParserInstructions.cpp,
// ParserDataInstructions.cpp, ParserCallInstructions.cpp.
#pragma once

#include "heavyir/Builder.h"
#include "heavyir/Lexer.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace saqut::hir::detail {

class HeavyIrParser {
  public:
    HeavyIrParser(std::vector<Token> tokens, Module &module)
        : tokens_(std::move(tokens)), module_(module), builder_(module) {}

    // Five passes: 1) files + type names 2) type fields 3) function signatures 4) bodies
    // 5) debug tags (after all definitions are ready)
    void run();

  private:
    // Line-by-line parsing state of a function body
    struct BodyState {
        bool inBlock = false;
        bool seenBlock = false;
        bool seenInstruction = false;
    };
    // A %temporary used before it is defined: its operand is filled in after the instruction is
    // produced
    struct Fixup {
        Instruction *instruction;
        size_t index;
        Token token;
    };

    std::vector<Token> tokens_;
    size_t position_ = 0;
    Module &module_;
    Builder builder_;
    std::unordered_map<unsigned, unsigned> fileIds_;

    Function *function_ = nullptr;
    std::unordered_map<std::string, Value *> locals_;
    std::unordered_map<std::string, Token> blockFirstUse_;
    std::vector<Fixup> fixups_;
    // Operands of the instruction being parsed (in text order) and %temporary references that
    // are not defined yet
    std::vector<Value *> operands_;
    std::vector<std::pair<size_t, Token>> pendingOperands_;

    // ---- token helpers (Parser.cpp)
    const Token &current() const { return tokens_[position_]; }
    const Token &peek(size_t distance = 1) const {
        return tokens_[std::min(position_ + distance, tokens_.size() - 1)];
    }
    bool at(TokenKind kind) const { return current().kind == kind; }
    bool atPunctuation(const char *text) const {
        return at(TokenKind::Punctuation) && current().text == text;
    }
    bool atIdentifier(const char *text) const {
        return at(TokenKind::Identifier) && current().text == text;
    }
    bool peekPunctuation(const char *text, size_t distance = 1) const {
        return peek(distance).kind == TokenKind::Punctuation && peek(distance).text == text;
    }
    Token next() { return tokens_[position_ < tokens_.size() - 1 ? position_++ : position_]; }
    void skipNewlines() {
        while (at(TokenKind::Newline))
            ++position_;
    }
    [[noreturn]] void fail(const Token &token, const std::string &message) {
        throw ParseError{token.line, token.column, message};
    }
    [[noreturn]] void fail(const std::string &message) { fail(current(), message); }
    static std::string describe(const Token &token);
    void expectPunctuation(const char *text);
    void expectIdentifier(const char *text);
    bool acceptPunctuation(const char *text) {
        return atPunctuation(text) ? (++position_, true) : false;
    }
    std::string expectIdentifierName();
    void expectEndOfLine();
    uint64_t expectUnsigned();
    void skipLine();
    void skipBraces();
    bool atLocation() const;
    SrcLoc parseLocation();

    // ---- top level (Parser.cpp)
    void parseTopLevel(int pass);
    void parseFileDirective(int pass);
    void parseTypeDirective(int pass);

    // ---- debug tags (ParserDebug.cpp)
    std::string debugText(const char *key);
    void parseDebug();
    void parseDebugType(const Token &typeToken, const std::string &typeName);
    void parseDebugField(const Token &typeToken, const std::string &qualifiedName);
    void parseDebugFunctionOrVariable(bool forVariable);
    void parseDebugVariable(Function *function, const Token &functionToken);
    void parseDebugFunction(Function *function, const Token &functionToken);
    void rejectDuplicateDebug(bool alreadyTagged, const Token &where, const std::string &name);

    // ---- types (ParserDeclarations.cpp), constants and functions (ParserFunctions.cpp)
    void parseFields();
    void parseTableDirective(int pass);
    void parseGlobalDirective(int pass);
    void parseShareableDirective(int pass);
    void parseTableImplementations();
    FnTable *tableReference();
    Instruction *buildTableOperation(Op op, const std::string &name);
    Type *parseType();
    bool atValue() const;
    Value *constant(const Token &token, Type *type);
    Value *decimalConstant(const Token &token);
    Value *integerConstant(const Token &token, Type *type);
    Var *variableReference(const Token &token);
    void operand(Type *type);
    void typedOperand() { operand(parseType()); }
    Function *parseFunctionHeader(bool create);
    Block *blockNamed(const Token &name);
    Block *blockReference();
    void parseVariable();
    Var *parseVariableInitializer(Type *type, const Token &nameToken);
    void parseFunction();
    void parseBlockHeader(const Token &name, Block *entry, BodyState &state);
    bool parseBodyItem(const Token &open, Block *entry, BodyState &state);
    void resolveForwardOperands();

    // ---- instructions (Parser*Instructions.cpp)
    static bool lookupOpcode(const std::string &text, Op &op);
    int fieldReference(TypeDef *definition);
    TypeDef *definitionOf(Type *type, const Token &where);
    void parseInstruction();
    Instruction *parseBody(Op op, const std::string &keyword, const Token &opToken,
                           const std::string &name);
    Instruction *buildInstruction(Op op, const std::string &keyword, const Token &opToken,
                                  const std::string &name);
    Instruction *buildWeak(Op op, const std::string &keyword, const Token &opToken,
                           const std::string &name);
    Instruction *buildRawReference(Op op, const std::string &name);
    Instruction *buildArithmetic(Op op, const std::string &name);
    Instruction *buildValueOperation(Op op, const std::string &name);
    Instruction *buildNew(Op op, const std::string &name);
    Instruction *buildFieldAccess(Op op, const std::string &name);
    Instruction *buildGlobalAccess(Op op, const std::string &name);
    Instruction *buildString(Op op, const std::string &name);
    Instruction *buildArray(Op op, const std::string &name);
    Instruction *buildOptional(Op op, const std::string &name);
    Instruction *buildReferenceCounting(Op op);
    Instruction *buildCallLike(Op op, const std::string &name);
    Instruction *buildStackReference(Op op, const std::string &name);
    Instruction *buildBranch();
    Instruction *buildReturn();
};

} // namespace saqut::hir::detail
