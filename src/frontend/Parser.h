// Parser: builds the syntax tree from the lossless Lexer stream. It is error tolerant: it reports,
// leaves an ErrorExpression/ErrorStatement and goes on. Rules: issue #311 steps 3-6, #309 rounds
// 1-4. Files: ParserCore (helpers), ParserExpression/ParserPrimary (expressions), ParserType,
// ParserStatement, ParserDeclaration (declarations), ParserRecovery (recovery).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Lexer.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "frontend/Token.h"

#include <string>
#include <unordered_set>
#include <vector>

namespace saqut::frontend {

// ParserTypeArguments.cpp: the imported names and the generic functions a file declares.
std::unordered_set<std::string_view> readGenericNames(const std::vector<Token> &tokens);

// Parses a file (lexer included); the root is a SourceUnit. Diagnostics go to `sink`.
// `deferBodies`: the bodies of functions and methods are only skipped (the standard library, of
// which a program uses little); `SyntaxTree::parseBody` parses one when it is needed.
SyntaxTree parseSourceUnit(const SourceFile &file, DiagnosticSink &sink, bool deferBodies = false);
// Parses a single expression (tests, expression goldens, later the LSP); extra tokens are
// diagnosed.
SyntaxTree parseSingleExpression(const SourceFile &file, DiagnosticSink &sink);

// A script (`saqut exec`): declarations and statements in one text. The declarations are the items
// of the tree's root; the statements are listed beside it. The last `;` may be missing, and a last
// `if`, `for`, `while` or `switch` that yields is its value.
struct Script {
    SyntaxTree tree;
    std::vector<const SyntaxNode *> statements;
};
Script parseScript(const SourceFile &file, DiagnosticSink &sink);

constexpr size_t kMaxNestingDepth =
    256; // step 5: when exceeded, "nesting is too deep" is reported and parsing ends

struct ParserStatistics {
    size_t progressGuardTrips =
        0; // loop rounds that made no progress (must never happen; tests expect 0)
    size_t maxDepth = 0;
};

class Parser {
  public:
    Parser(const SourceFile &file, DiagnosticSink &sink, std::vector<Token> allTokens);

    const SyntaxNode *parseSourceUnit();
    const SyntaxNode *parseSingleExpression();
    void deferBodies() { deferBodies_ = true; }
    // Parses the skipped body `block` into its children.
    void parseDeferred(SyntaxNode &block);
    // ParserExtern.cpp: `extern "library" { ... }`
    bool looksLikeExternBlock() const;
    SyntaxNode *parseExternBlock();
    const SyntaxNode *rejectPointer(const std::string &written);
    const SyntaxNode *parseExternItem();
    const SyntaxNode *parseExternHandle();
    const SyntaxNode *parseExternStruct();
    void parseExternField(SyntaxNode &structure);
    void parseExternNumber(SyntaxNode &node, const std::string &what);
    const SyntaxNode *parseExternParameters();
    const SyntaxNode *rejectExternItem(const std::string &what, const std::string &hint);
    void skipExternRest();
    // ParserScript.cpp
    const SyntaxNode *parseScript(std::vector<const SyntaxNode *> &statements);
    void clampEmptyNodes(const SyntaxNode *root);
    SyntaxArena takeArena() { return std::move(arena_); }
    const ParserStatistics &statistics() const { return statistics_; }

  private:
    friend class DepthScope;

    // ---- ParserCore.cpp ----
    const Token &current() const { return tokens_[position_]; }
    const Token &lookahead(size_t distance) const;
    bool at(TokenKind kind) const { return current().kind == kind; }
    bool atEnd() const { return at(TokenKind::EndOfFile); }
    Token advance();
    bool accept(TokenKind kind);
    // Makes the current `>=` two tokens, `>` and `=`.
    void splitGreaterEqual();
    // If the expected token is missing: reports (consumes nothing) and returns false.
    bool expect(TokenKind kind, const char *context);
    SyntaxNode *makeNode(NodeKind kind, size_t begin, std::string_view text = {});
    SyntaxNode *makeNodeSpan(NodeKind kind, SourceSpan span, std::string_view text = {});
    SyntaxNode *makeMissing();
    SyntaxNode *makeError(NodeKind kind, size_t begin);
    SourceSpan spanOf(const Token &token) const { return token.span; }
    SourceSpan point(size_t offset) const { return file_.span(offset, offset); }
    // Span from `begin` to the end of the last consumed token (never inverted when nothing was
    // consumed).
    SourceSpan spanFrom(size_t begin) const {
        return file_.span(begin,
                          previousEnd_ < begin && frontendMutation() != 56 ? begin : previousEnd_);
    }
    void error(DiagnosticCode code, SourceSpan span, std::string message,
               std::string suggestion = {}, SourceSpan fixSpan = {}, std::string_view fixText = {});
    bool isForeignOperator(size_t index) const;
    void warning(DiagnosticCode code, SourceSpan span, std::string message);
    std::string describe(const Token &token) const;
    // The hint of the reserved word at the current token.
    std::string hintOfCurrent() const;
    bool enterDepth();
    void leaveDepth() { --depth_; }
    size_t elseIfDepth_ = 0;      // the `else if`s the current position is inside
    bool stoppedByDepth_ = false; // the limit was reported: nothing after it is an error of its own
    void jumpToEnd() { position_ = tokens_.size() - 1; }
    // Loop guard: take the position at the start of a round; if it did not advance, force progress
    // and count it.
    size_t progressMark() const { return position_; }
    void ensureProgress(size_t mark);

    // ---- ParserExpression.cpp ----
    const SyntaxNode *parseExpression();
    const SyntaxNode *parseBinary(int minimumPrecedence);
    const SyntaxNode *parseCast();
    const SyntaxNode *parseUnary();
    const SyntaxNode *parsePostfix();
    const SyntaxNode *parseCastSuffix(const SyntaxNode *operand);
    const SyntaxNode *parseCallArguments(const SyntaxNode *callee);
    // `out` followed by a name, a literal or `this`; `out(x)` and `out - 1` stay what they were
    bool startsOutOperand() const;
    // ParserTypeArguments.cpp: `name<int, string>(`
    bool atExplicitTypeArguments(std::string_view name) const;
    const SyntaxNode *parseExplicitTypeArguments(const SyntaxNode *name);
    const SyntaxNode *parseQuestionSuffix(const SyntaxNode *operand);
    const SyntaxNode *parseHandlerSuffix(const SyntaxNode *operand);
    bool questionStartsTernary() const;

    // ---- ParserPrimary.cpp ----
    const SyntaxNode *parsePrimary();
    const SyntaxNode *parseLiteral(NodeKind kind);
    const SyntaxNode *parseNew();
    const SyntaxNode *parseChannelCreation();
    const SyntaxNode *parseLambda();
    const SyntaxNode *parseStructLiteral();
    const SyntaxNode *parseArrayLiteral();
    void rejectExtraComma(DiagnosticCode code, const char *expected);
    const SyntaxNode *parseMoveCopyMisplaced();
    const SyntaxNode *parseSpreadMisplaced();
    void checkVariadicPlacement(const SyntaxNode &list);
    const SyntaxNode *parsePrimaryError();
    // ParserLaterWords.cpp: the words of DECISIONS.md K-150 inside an expression
    const SyntaxNode *parseLaterWord();
    const SyntaxNode *parseTypeTest(const SyntaxNode *operand);
    bool atTypeTest() const;
    void skipGroup(); // from a `(` or `{` to the bracket that closes it
    size_t lambdaParenthesis(bool &generic) const;
    bool isLambdaStart() const;
    const SyntaxNode *parseDefer();
    const SyntaxNode *parseParameterList(bool isLambda = false);

    // ---- ParserType.cpp ----
    const SyntaxNode *parseType(bool allowFunctionType = true);
    const SyntaxNode *parseTypeArguments(SyntaxNode *named);

    // ---- ParserStatement.cpp ----
    const SyntaxNode *parseStatement();
    bool isLockStart() const;
    const SyntaxNode *parseLock();
    const SyntaxNode *parseBlock();
    const SyntaxNode *parseBlockOrRecover();
    const SyntaxNode *parseBody(); // of a function or method: may be skipped
    SyntaxNode *parseLetOrConst(bool requireSemicolon);
    const SyntaxNode *parseDeclarator(bool isConst);
    const SyntaxNode *parseSimpleStatement(bool requireSemicolon);
    const SyntaxNode *parseReturnOrYield();
    const SyntaxNode *parseIf(bool isExpression);
    const SyntaxNode *parseSwitch(bool isExpression);
    const SyntaxNode *parseWhile(bool isExpression);
    const SyntaxNode *parseFor(bool isExpression);
    // For-each (`for (const|let name : Type in sequence) { }`), issue #311 step 10.
    bool isForEachHeader() const;
    const SyntaxNode *parseForEachValue(bool isConst);
    const SyntaxNode *parseForEach(const Token &keyword, bool isExpression, bool hasParen);
    void expectSemicolon(const std::string &hint = {}, SourceSpan fixSpan = {},
                         std::string_view fixText = {});
    // `var x` and its like, where the `;` behind the word is missing: true when reported.
    bool reportForeignDeclaration(const SyntaxNode &expression, DiagnosticCode code,
                                  const char *context);
    void checkForeignFunctionHeader();
    // ParserScript.cpp
    bool startsDeclaration() const;
    const SyntaxNode *parseScriptStatement();
    bool onlySemicolonsLeft() const;
    void skipToStatementBoundary();
    // Step 6: reports `UnsupportedSyntax` for the construct starting at the current token, skips it
    // (to a `;` or the end of its first balanced `{ }`) and returns an ErrorStatement.
    // `what` is the subject of "... not supported yet" (e.g. "`switch` is reserved and").
    SyntaxNode *parseUnsupported(const std::string &what, const std::string &suggestion = {});
    void skipConstruct();
    // True for `Type name<...>(`: a generic function declaration (unsupported).
    bool looksLikeGenericFunction() const;

    // ---- ParserForeignForms.cpp ----
    // `for (... 0..3 ...)`: the lexer has reported the range, the rest of the header is skipped
    bool headerHasRange() const;
    const SyntaxNode *parseRangeLoop(const Token &keyword, bool isExpression);
    bool looksLikeTypedVariable() const;
    std::string letWrittenFor() const;
    SyntaxNode *parseTypedVariable(bool requireSemicolon);
    bool looksLikeFunctionWithoutType() const;
    SyntaxNode *parseFunctionWithoutType();

    // ---- ParserDeclaration.cpp ----
    const SyntaxNode *parseTopLevelItem();
    // Parses if at the start of a declaration, otherwise returns nullptr (consumes nothing).
    // `topLevel` false means we are inside a block: a placement diagnostic is reported for
    // function/type/import, the tree is still built.
    SyntaxNode *parseDeclaration(bool topLevel);
    SyntaxNode *parseExport(bool topLevel);
    const SyntaxNode *parseForeignBody();
    SyntaxNode *parseFunction(size_t begin, bool legacy);
    SyntaxNode *parseStruct();
    SyntaxNode *parseClass();
    SyntaxNode *parseInterface();
    const SyntaxNode *parseTypeParameters();
    void parseClassHeader(SyntaxNode *node);
    SyntaxNode *parseClassMember(bool insideGroup);
    SyntaxNode *parseMemberGroup();
    SyntaxNode *parseStaticMember(size_t begin, std::string_view access);
    void rejectStaticDispatch(SourceSpan span);
    SyntaxNode *parseField(size_t begin, std::string_view access, bool allowInitializer);
    SyntaxNode *parseMethod(size_t begin, std::string_view access);
    SyntaxNode *parseEnum();
    SyntaxNode *parseImport();
    // The `Type name (` pattern: a token scan that creates no nodes and reports nothing (instead of
    // a trial parse instead of).
    bool looksLikeFunction() const;
    bool skipTypeTokens(size_t &index) const;

    const SourceFile &file_;
    DiagnosticSink *sink_;      // parseDeferred reports into its own
    std::vector<Token> tokens_; // without trivia, EndOfFile at the end
    size_t position_ = 0;
    size_t previousEnd_ = 0;
    size_t depth_ = 0;
    std::unordered_set<TokenKind> memberWords_; // words of K-150 the file has as members
    // names that are generic functions here: declared in this file or imported
    std::unordered_set<std::string_view> genericNames_;
    bool script_ = false; // the last statement needs no `;`
    bool deferBodies_ = false;
    size_t lastDiagnosticOffset_ = static_cast<size_t>(-1);
    SyntaxArena arena_;
    ParserStatistics statistics_;
};

class DepthScope {
  public:
    explicit DepthScope(Parser &parser) : parser_(parser), ok_(parser.enterDepth()) {}
    ~DepthScope() { parser_.leaveDepth(); }
    DepthScope(const DepthScope &) = delete;
    DepthScope &operator=(const DepthScope &) = delete;
    bool ok() const { return ok_; }

  private:
    Parser &parser_;
    bool ok_;
};

} // namespace saqut::frontend
