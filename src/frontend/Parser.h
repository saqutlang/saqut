// Ayrıştırıcı: kayıpsız Lexer akışından sözdizimi ağacı kurar. Hata toleranslıdır: tanı yazar,
// ErrorExpression/ErrorStatement bırakır ve sürer. Kurallar issue #311 adım 3–6, #309 tur 1–4.
// Dosyalar: ParserCore (araçlar), ParserExpression/ParserPrimary (ifade), ParserType,
// ParserStatement, ParserDeclaration (bildirimler), ParserRecovery (kurtarma).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Lexer.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "frontend/Token.h"

#include <string>
#include <vector>

namespace saqut::frontend {

// Dosyayı (lexer dahil) ayrıştırır; kök SourceUnit. Tanılar `sink`'e gider.
SyntaxTree parseSourceUnit(const SourceFile &file, DiagnosticSink &sink);
// Tek ifade ayrıştırır (testler, ifade golden'ları, ileride LSP); fazlalık token'lar tanıdır.
SyntaxTree parseSingleExpression(const SourceFile &file, DiagnosticSink &sink);

constexpr size_t kMaxNestingDepth = 256; // adım 5: aşılırsa "çok derin iç içe" ve ayrıştırma biter

struct ParserStatistics {
    size_t progressGuardTrips =
        0; // hiç ilerlemeyen döngü turu (olmaması gerekir; testler 0 bekler)
    size_t maxDepth = 0;
};

class Parser {
  public:
    Parser(const SourceFile &file, DiagnosticSink &sink, const std::vector<Token> &allTokens);

    const SyntaxNode *parseSourceUnit();
    const SyntaxNode *parseSingleExpression();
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
    // Beklenen token yoksa tanı yazar (tüketmez) ve false döner.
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
               std::string suggestion = {});
    void warning(DiagnosticCode code, SourceSpan span, std::string message);
    std::string describe(const Token &token) const;
    bool enterDepth();
    void leaveDepth() { --depth_; }
    void jumpToEnd() { position_ = tokens_.size() - 1; }
    // Döngü koruması: tur başında konum al, sonunda ilerlemediyse zorla ilerle ve say.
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
    const SyntaxNode *parseQuestionSuffix(const SyntaxNode *operand);
    const SyntaxNode *parseHandlerSuffix(const SyntaxNode *operand);
    bool questionStartsTernary() const;

    // ---- ParserPrimary.cpp ----
    const SyntaxNode *parsePrimary();
    const SyntaxNode *parseLiteral(NodeKind kind);
    const SyntaxNode *parseNew();
    const SyntaxNode *parseLambda();
    const SyntaxNode *parseStructLiteral();
    const SyntaxNode *parseMoveCopyMisplaced();
    const SyntaxNode *parsePrimaryError();
    bool isLambdaStart() const;
    const SyntaxNode *parseParameterList();

    // ---- ParserType.cpp ----
    const SyntaxNode *parseType(bool allowFunctionType = true);
    const SyntaxNode *parseTypeArguments(SyntaxNode *named);

    // ---- ParserStatement.cpp ----
    const SyntaxNode *parseStatement();
    const SyntaxNode *parseBlock();
    const SyntaxNode *parseBlockOrRecover();
    SyntaxNode *parseLetOrConst(bool requireSemicolon);
    const SyntaxNode *parseDeclarator(bool isConst);
    const SyntaxNode *parseSimpleStatement(bool requireSemicolon);
    const SyntaxNode *parseReturnOrYield();
    const SyntaxNode *parseIf(bool isExpression);
    const SyntaxNode *parseWhile(bool isExpression);
    const SyntaxNode *parseFor(bool isExpression);
    void expectSemicolon();
    void skipToStatementBoundary();
    // Step 6: reports `UnsupportedSyntax` for the construct starting at the current token, skips it
    // (to a `;` or the end of its first balanced `{ }`) and returns an ErrorStatement.
    // `what` is the subject of "... not supported yet" (e.g. "`switch` is reserved and").
    SyntaxNode *parseUnsupported(const std::string &what, const std::string &suggestion = {});
    // True for `Type name<...>(`: a generic function declaration (unsupported).
    bool looksLikeGenericFunction() const;

    // ---- ParserDeclaration.cpp ----
    const SyntaxNode *parseTopLevelItem();
    // Bildirim başlangıcındaysa ayrıştırır, değilse nullptr (hiçbir şey tüketmez). `topLevel` false
    // ise blok içindedir: fonksiyon/tip/import için konum tanısı verilir, ağaç yine kurulur.
    SyntaxNode *parseDeclaration(bool topLevel);
    SyntaxNode *parseExport(bool topLevel);
    SyntaxNode *parseFunction(size_t begin, bool legacy);
    SyntaxNode *parseStruct();
    SyntaxNode *parseClass();
    SyntaxNode *parseClassMember(bool insideGroup);
    SyntaxNode *parseMemberGroup();
    SyntaxNode *parseField(size_t begin, std::string_view access, bool allowInitializer);
    SyntaxNode *parseMethod(size_t begin, std::string_view access);
    SyntaxNode *parseEnum();
    SyntaxNode *parseImport();
    // `Tip isim (` örüntüsü: sözcük taraması, düğüm üretmez ve tanı yazmaz (deneme-ayrıştırma
    // yerine).
    bool looksLikeFunction() const;
    bool skipTypeTokens(size_t &index) const;

    const SourceFile &file_;
    DiagnosticSink &sink_;
    std::vector<Token> tokens_; // trivia'sız, sonda EndOfFile
    size_t position_ = 0;
    size_t previousEnd_ = 0;
    size_t depth_ = 0;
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
