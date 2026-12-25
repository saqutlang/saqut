// Step 2 tests: Lexer (numbers, comments, strings, operators, losslessness, recovery). Issue
// #311. Test names are C++ identifiers, hence ASCII (the issue's `artiartı` became `arti_arti`).
#include "LexerSupport.h"
#include "TestSupport.h"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace saqut::frontend;
using saqut::frontend::testing::lex;
using saqut::frontend::testing::Lexed;

namespace {

// ---- numbers ----

Token only(const Lexed &lexed) {
    std::vector<Token> tokens = lexed.significant();
    return tokens.size() == 1 ? tokens[0] : Token{};
}

} // namespace

TEST(number_0xFF_0xff) {
    Lexed lexed = lex("0xFF 0xff 0xfF 0x0");
    REQUIRE(lexed.significant().size() == 4u);
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
    CHECK_EQ(lexed.significant()[0].integerValue, 255u);
    CHECK_EQ(lexed.significant()[1].integerValue, 255u);
    CHECK_EQ(lexed.significant()[2].integerValue, 255u);
    CHECK_EQ(lexed.significant()[3].integerValue, 0u);
}

TEST(number_0x_no_digits) {
    Lexed lexed = lex("0x");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
}

TEST(number_0xG) {
    Lexed lexed = lex("0xG");
    CHECK_EQ(lexed.kinds(),
             std::string("Error")); // the trailing `G` is swallowed: one token, one diagnostic
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
    Lexed trailing = lex("0xFFg");
    CHECK_EQ(trailing.kinds(), std::string("Error"));
    Lexed upper = lex("0XFF");
    CHECK_EQ(upper.kinds(), std::string("Error"));
}

TEST(number_u64_does_not_fit) {
    // a whole number a `decimal` holds is a token; the type checker rejects it elsewhere
    Lexed decimal = lex("18446744073709551616");
    CHECK_EQ(decimal.kinds(), std::string("IntegerLiteral"));
    Lexed beyond = lex("170141183460469231732");
    CHECK_EQ(beyond.kinds(), std::string("Error"));
    CHECK_EQ(beyond.codes(), std::string("NumberTooLarge"));
    Lexed hex = lex("0x10000000000000000");
    CHECK_EQ(hex.kinds(), std::string("Error"));
    CHECK_EQ(hex.codes(), std::string("NumberTooLarge"));
    Lexed huge = lex("99999999999999999999999999999999");
    CHECK_EQ(huge.codes(), std::string("NumberTooLarge"));
}

TEST(number_u64_max_fits) {
    Lexed decimal = lex("18446744073709551615");
    CHECK_EQ(decimal.kinds(), std::string("IntegerLiteral"));
    CHECK_EQ(decimal.sink.diagnostics().size(), 0u);
    CHECK_EQ(only(decimal).integerValue, 18446744073709551615ull);
    Lexed hex = lex("0xFFFFFFFFFFFFFFFF");
    CHECK_EQ(only(hex).integerValue, 18446744073709551615ull);
    CHECK_EQ(hex.sink.diagnostics().size(), 0u);
}

TEST(number_007_error) {
    Lexed lexed = lex("007");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
    Lexed zero = lex("0");
    CHECK_EQ(zero.kinds(), std::string("IntegerLiteral"));
    CHECK_EQ(zero.sink.diagnostics().size(), 0u);
    Lexed doubleZero = lex("00");
    CHECK_EQ(doubleZero.kinds(), std::string("Error"));
    Lexed fraction = lex("0.5");
    CHECK_EQ(fraction.kinds(), std::string("DoubleLiteral"));
}

TEST(number_dot5_error) {
    Lexed lexed = lex(".5");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
    Lexed member = lex("a.b"); // without a digit after the point it is member access
    CHECK_EQ(member.kinds(), std::string("Identifier Dot Identifier"));
}

TEST(number_5dot_error) {
    Lexed lexed = lex("5.;");
    CHECK_EQ(lexed.kinds(), std::string("Error Semicolon"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
}

TEST(number_1e5_double) {
    Lexed lexed = lex("1e5 2.5E-3 1E+2");
    REQUIRE(lexed.significant().size() == 3u);
    CHECK_EQ(lexed.kinds(), std::string("DoubleLiteral DoubleLiteral DoubleLiteral"));
    CHECK(lexed.significant()[0].doubleValue == 100000.0);
    CHECK(lexed.significant()[1].doubleValue == 2.5E-3);
    CHECK(lexed.significant()[2].doubleValue == 100.0);
}

TEST(number_1e_error) {
    Lexed lexed = lex("1e");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
    Lexed signOnly = lex("1e+;");
    CHECK_EQ(signOnly.kinds(), std::string("Error Semicolon"));
}

TEST(number_0_07e_plus_3) {
    Lexed lexed = lex("0.07e+3");
    CHECK_EQ(lexed.kinds(), std::string("DoubleLiteral"));
    CHECK(only(lexed).doubleValue == 0.07e+3);
}

TEST(number_underscore_error) {
    Lexed lexed = lex("1_000");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidNumber"));
    CHECK_EQ(lex("0b101").kinds(), std::string("Error"));
    CHECK_EQ(lex("0o17").kinds(), std::string("Error"));
    CHECK_EQ(lex("12abc").kinds(), std::string("Error"));
    CHECK_EQ(lex("0x1.8").kinds(), std::string("Error"));
}

TEST(number_sign_constant_part_not) {
    Lexed lexed = lex("-5");
    CHECK_EQ(lexed.kinds(), std::string("Minus IntegerLiteral"));
}

TEST(number_excessive_big_double) {
    Lexed lexed = lex("1e999");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("NumberTooLarge"));
}

// ---- comments ----

TEST(comment_nested_closes) {
    Lexed lexed = lex("/* a /* b */ c */ x");
    CHECK_EQ(lexed.kinds(true), std::string("BlockComment Whitespace Identifier"));
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
    Lexed deep = lex("/*/*/*/* d */*/*/*/ x");
    CHECK_EQ(deep.kinds(true), std::string("BlockComment Whitespace Identifier"));
}

TEST(comment_nested_does_not_close_error) {
    Lexed lexed = lex("/* a /* b */ x");
    CHECK_EQ(lexed.codes(), std::string("UnterminatedBlockComment"));
    REQUIRE(lexed.sink.diagnostics().size() == 1u);
    CHECK_EQ(lexed.sink.diagnostics()[0].span.begin, 0u);     // the start position
    CHECK_EQ(lexed.kinds(true), std::string("BlockComment")); // swallows up to the end of the file
    CHECK_EQ(lex("/*").codes(), std::string("UnterminatedBlockComment"));
    CHECK_EQ(lex("/*/").codes(), std::string("UnterminatedBlockComment"));
}

TEST(comment_doc_flag) {
    Lexed lexed = lex("/// doc\n// no\n//// four\n/** blok */ x");
    std::vector<bool> flags;
    for (const Token &token : lexed.tokens)
        if (token.kind == TokenKind::LineComment)
            flags.push_back(token.documentation);
    REQUIRE(flags.size() == 3u);
    CHECK(flags[0]);
    CHECK(!flags[1]);
    CHECK(!flags[2]);
    for (const Token &token : lexed.tokens)
        if (token.kind == TokenKind::BlockComment)
            CHECK(!token.documentation);
}

TEST(comment_line_end_included_not) {
    Lexed lexed = lex("a // c\nb");
    CHECK_EQ(lexed.kinds(true),
             std::string("Identifier Whitespace LineComment Whitespace Identifier"));
    CHECK(lexed.tokens[2].text == "// c");
}

// ---- strings ----

TEST(string_valid_escapes) {
    Lexed lexed = lex("\"a\\n\\t\\r\\\\\\\"\\x41\"");
    CHECK_EQ(lexed.kinds(), std::string("StringLiteral"));
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
    CHECK_EQ(decodeStringLiteral(lexed.tokens[0].text), std::string("a\n\t\r\\\"A"));
    CHECK_EQ(decodeStringLiteral("\"\""), std::string(""));
}

TEST(string_unclosed) {
    Lexed lexed = lex("\"abc");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("UnterminatedString"));
    Lexed afterEof = lex("\"abc\\");
    CHECK_EQ(afterEof.codes(), std::string("UnterminatedString"));
}

TEST(string_line_end) {
    Lexed lexed = lex("\"ab\ncd\"");
    REQUIRE(lexed.sink.diagnostics().size() >= 1u);
    CHECK_EQ(lexed.tokens[0].kind, TokenKind::Error);
    CHECK(lexed.sink.diagnostics()[0].code == DiagnosticCode::UnterminatedString);
    CHECK(lexed.tokens[0].text ==
          "\"ab"); // the line break is not part of the string; the lexer goes on in the next line
    Lexed carriage = lex("\"ab\rx");
    CHECK_EQ(carriage.codes(), std::string("UnterminatedString"));
}

TEST(string_unknown_escape) {
    Lexed lexed = lex("\"a\\qb\"");
    CHECK_EQ(lexed.kinds(), std::string("Error"));
    CHECK_EQ(lexed.codes(), std::string("InvalidEscape"));
    CHECK_EQ(lex("\"\\0\"").codes(), std::string("InvalidEscape"));   // `\0` yok
    CHECK_EQ(lex("\"\\x00\"").codes(), std::string("InvalidEscape")); // NUL cannot enter a string
    CHECK_EQ(lex("\"\\x80\"").codes(), std::string("InvalidEscape")); // it breaks UTF-8
    CHECK_EQ(lex("\"\\x4\"").codes(), std::string("InvalidEscape"));
    CHECK_EQ(lex("\"\\xZZ\"").codes(), std::string("InvalidEscape"));
    CHECK_EQ(lex("\"\\\xC4\x9F\"").codes(), std::string("InvalidEscape")); // `\ğ`
}

TEST(string_hex_escape_hints) {
    Lexed nul = lex("\"a\\x00b\"");
    REQUIRE(nul.sink.diagnostics().size() == 1u);
    CHECK(nul.sink.diagnostics()[0].suggestion.starts_with("a NUL byte"));
    Lexed high = lex("\"a\\x80b\"");
    REQUIRE(high.sink.diagnostics().size() == 1u);
    CHECK_EQ(high.sink.diagnostics()[0].suggestion,
             std::string("write the non-ASCII character directly"));
}

TEST(string_braced_single_error) {
    Lexed open = lex("\"{x}\"");
    CHECK_EQ(open.kinds(), std::string("Error"));
    CHECK_EQ(open.codes(), std::string("UnsupportedSyntax UnsupportedSyntax"));
    Lexed closeOnly = lex("\"a}\"");
    CHECK_EQ(closeOnly.kinds(), std::string("Error"));
    Lexed triple = lex("\"{{{\""); // `{{` + tek `{`
    CHECK_EQ(triple.codes(), std::string("UnsupportedSyntax"));
}

TEST(string_braced_double_valid) {
    Lexed lexed = lex("\"{{x}}\"");
    CHECK_EQ(lexed.kinds(), std::string("StringLiteral"));
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
    CHECK_EQ(decodeStringLiteral(lexed.tokens[0].text), std::string("{x}"));
    Lexed four = lex("\"{{{{\"");
    CHECK_EQ(four.kinds(), std::string("StringLiteral"));
    CHECK_EQ(decodeStringLiteral(four.tokens[0].text), std::string("{{"));
}

TEST(string_utf8) {
    Lexed lexed = lex("\"merhaba \xC4\x9F\xC3\xBC \xE2\x82\xAC \xF0\x9F\x98\x80\"");
    CHECK_EQ(lexed.kinds(), std::string("StringLiteral"));
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
    CHECK_EQ(decodeStringLiteral(lexed.tokens[0].text),
             std::string("merhaba \xC4\x9F\xC3\xBC \xE2\x82\xAC \xF0\x9F\x98\x80"));
}

// ---- operators ----

TEST(operator_all_longest_match) {
    Lexed lexed = lex("+ - * / % & | ^ ~ << && || ! == != < <= > >= = += -= *= /= %= . , ; : "
                      "( ) { } [ ] ? ??");
    std::string expected =
        "Plus Minus Star Slash Percent Ampersand Pipe Caret Tilde ShiftLeft AmpersandAmpersand "
        "PipePipe Bang EqualEqual BangEqual Less LessEqual Greater GreaterEqual Equal PlusEqual "
        "MinusEqual StarEqual SlashEqual PercentEqual Dot Comma Semicolon Colon LeftParen "
        "RightParen LeftBrace RightBrace LeftBracket RightBracket Question QuestionQuestion";
    CHECK_EQ(lexed.kinds(), expected);
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u);
}

TEST(operator_triple_equals) {
    Lexed lexed = lex("a === b");
    CHECK_EQ(lexed.kinds(), std::string("Identifier Error Identifier"));
    CHECK_EQ(lexed.codes(), std::string("UnknownOperator"));
    CHECK(lexed.significant()[1].text == "===");
    CHECK_EQ(lex("====").kinds(), std::string("Error Equal")); // `===` + `=`
}

TEST(operator_plus_plus) {
    Lexed lexed = lex("i++ j--");
    CHECK_EQ(lexed.kinds(), std::string("Identifier Error Identifier Error"));
    CHECK_EQ(lexed.codes(), std::string("UnsupportedSyntax UnsupportedSyntax"));
    CHECK_EQ(lex("a + +b").kinds(), std::string("Identifier Plus Plus Identifier"));
    CHECK_EQ(lex("a += 1").kinds(), std::string("Identifier PlusEqual IntegerLiteral"));
}

TEST(operator_arrow) {
    Lexed arrow = lex("a -> b");
    CHECK_EQ(arrow.kinds(), std::string("Identifier Error Identifier"));
    CHECK_EQ(arrow.codes(), std::string("UnknownOperator"));
    Lexed fat = lex("a => b");
    CHECK_EQ(fat.codes(), std::string("UnknownOperator"));
    CHECK_EQ(lex("a >= b").kinds(), std::string("Identifier GreaterEqual Identifier"));
}

TEST(operator_gt_gt_compound_flag) {
    Lexed lexed = lex(">>");
    std::vector<Token> tokens = lexed.significant();
    REQUIRE(tokens.size() == 2u);
    CHECK_EQ(lexed.kinds(), std::string("Greater Greater"));
    CHECK(tokens[0].joinedGreater);
    CHECK(!tokens[1].joinedGreater);
    Lexed triple = lex(">>>");
    REQUIRE(triple.significant().size() == 3u);
    CHECK(triple.significant()[0].joinedGreater);
    CHECK(triple.significant()[1].joinedGreater);
    CHECK(!triple.significant()[2].joinedGreater);
    Lexed generic = lex("List<List<int>>");
    CHECK_EQ(generic.kinds(), std::string("Identifier Less Identifier Less Int Greater Greater"));
    Lexed shiftLeft = lex("a << b");
    CHECK_EQ(shiftLeft.kinds(), std::string("Identifier ShiftLeft Identifier"));
}

TEST(operator_gt_whitespace_gt) {
    Lexed lexed = lex("> >");
    std::vector<Token> tokens = lexed.significant();
    REQUIRE(tokens.size() == 2u);
    CHECK(!tokens[0].joinedGreater);
    CHECK(!tokens[1].joinedGreater);
    Lexed comment = lex(">/**/>");
    REQUIRE(comment.significant().size() == 2u);
    CHECK(
        !comment.significant()[0].joinedGreater); // with a comment in between they are not adjacent
}

TEST(operator_question_question_question) {
    CHECK_EQ(lex("???").kinds(), std::string("QuestionQuestion Question"));
    CHECK_EQ(lex("a ?? b").kinds(), std::string("Identifier QuestionQuestion Identifier"));
    CHECK_EQ(lex("? ?").kinds(), std::string("Question Question"));
}

TEST(quote_char_error) {
    Lexed lexed = lex("'a'");
    CHECK_EQ(lexed.kinds(), std::string("Error Identifier Error"));
    CHECK_EQ(lexed.codes(), std::string("UnsupportedSyntax UnsupportedSyntax"));
}

// ---- identifiers and keywords ----

TEST(identifier_ascii_outside_error) {
    Lexed lexed = lex("de\xC4\x9F"
                      "er = 1");
    CHECK_EQ(lexed.kinds(), std::string("Identifier Error Identifier Equal IntegerLiteral"));
    CHECK_EQ(lexed.codes(), std::string("UnexpectedCharacter"));
    REQUIRE(lexed.significant().size() == 5u);
    CHECK_EQ(lexed.significant()[1].text.size(), 2u); // a whole UTF-8 character is one Error token
    Lexed inside = lex("// \xC4\x9F\n\"\xC4\x9F\" /* \xC4\x9F */");
    CHECK_EQ(inside.sink.diagnostics().size(), 0u); // free inside comments and strings
}

TEST(identifier_key_words) {
    Lexed lexed =
        lex("let const new class struct enum export import from as if else while for yield "
            "return break continue catch move copy public private void true false null this "
            "bool byte int uint long ulong double string");
    for (const Token &token : lexed.significant()) {
        CHECK(token.kind != TokenKind::Identifier);
        CHECK(token.text == tokenKindSpelling(token.kind));
    }
    CHECK(isTypeKeyword(TokenKind::Int));
    CHECK(!isTypeKeyword(TokenKind::Let));
    Lexed ordinary = lex("opt Result Error Let int_ _int int2 intx");
    CHECK_EQ(ordinary.kinds(), std::string("Identifier Identifier Identifier Identifier Identifier "
                                           "Identifier Identifier Identifier"));
}

TEST(identifier_reserved_words) {
    Lexed lexed = lex("interface virtual override extends implements weak static in unsafe");
    for (const Token &token : lexed.significant())
        CHECK(isReservedKeyword(token.kind));
    CHECK_EQ(lexed.significant().size(), 9u);
    // switch / case / default are keywords since DECISIONS.md L-6.6
    Lexed keywords = lex("switch case default");
    CHECK_EQ(keywords.kinds(), std::string("Switch Case Default"));
    CHECK_EQ(lexed.sink.diagnostics().size(), 0u); // the parser reports it (step 6)
}

// ---- trivia, position, recovery ----

TEST(trivia_line_end_flag) {
    Lexed lexed = lex("a b\n c /* x\n */ d // y\ne");
    std::vector<Token> tokens = lexed.significant();
    REQUIRE(tokens.size() == 5u);
    CHECK(!tokens[0].newlineBefore);
    CHECK(!tokens[1].newlineBefore);
    CHECK(tokens[2].newlineBefore);
    CHECK(tokens[3].newlineBefore); // the line break is inside the block comment
    CHECK(tokens[4].newlineBefore);
}

TEST(token_positions) {
    Lexed lexed = lex("ab\n  cd");
    std::vector<Token> tokens = lexed.significant();
    REQUIRE(tokens.size() == 2u);
    CHECK_EQ(tokens[1].span.begin, 5u);
    CHECK_EQ(tokens[1].span.end, 7u);
    LineColumn position = lexed.file->lineColumn(tokens[1].span.begin);
    CHECK_EQ(position.line, 2u);
    CHECK_EQ(position.column, 3u);
    CHECK_EQ(lexed.tokens.back().kind, TokenKind::EndOfFile);
    CHECK_EQ(lexed.tokens.back().span.begin, 7u);
}

TEST(token_eof_empty_and_repeat) {
    Lexed empty = lex("");
    CHECK_EQ(empty.tokens.size(), 1u);
    CHECK_EQ(empty.tokens[0].kind, TokenKind::EndOfFile);
    SourceFile file("x.sqt", "a");
    DiagnosticSink sink;
    Lexer lexer(file, sink);
    lexer.next();
    CHECK_EQ(lexer.next().kind, TokenKind::EndOfFile);
    CHECK_EQ(lexer.next().kind, TokenKind::EndOfFile);
}

TEST(recovery_every_byte_single_per) {
    // Every byte value: the stream ends, stays lossless, no token fails to advance, guard counter
    // is 0.
    for (int byte = 0; byte < 256; ++byte) {
        std::string source = std::string("a") + static_cast<char>(byte) + "b";
        Lexed lexed = lex(source);
        CHECK_EQ(lexed.joined(), source);
        for (const Token &token : lexed.tokens)
            CHECK(token.kind == TokenKind::EndOfFile || token.span.length() > 0);
    }
}

TEST(recovery_progress_guard_not_triggered) {
    std::string garbage = "@#$`\\ \xFF\xC3 \x01 ''' \"{ } 0x 1e +++ --- === 5. .5 /* ";
    SourceFile file("x.sqt", garbage);
    DiagnosticSink sink;
    Lexer lexer(file, sink);
    size_t guard = 0;
    while (lexer.next().kind != TokenKind::EndOfFile && ++guard < garbage.size() + 2) {
    }
    CHECK(guard <= garbage.size());
    CHECK_EQ(lexer.guardTrips(), 0u);
}

TEST(recovery_error_after_lexer_lasts) {
    Lexed lexed = lex("let a @ = 5;");
    CHECK_EQ(lexed.kinds(), std::string("Let Identifier Error Equal IntegerLiteral Semicolon"));
    CHECK_EQ(lexed.codes(), std::string("UnexpectedCharacter"));
}

// ---- losslessness ----

namespace {

const char *kSamples[] = {
    "",
    "let a : int = 5;\n",
    "// comment\n/// docs\n/* outer /* nested */ comment */\nlet x : string = \"{{a}}\\n\\x41\";",
    "export int add(a : int, b : int) { return a + b; }\r\nvoid main() {\r}\n",
    "a >> b > c >= d ?? e? f() catch e { yield 1; } else { }",
    "0xFF 0.07e+3 1e5 007 5. .5 1_000 0b1 18446744073709551616 'c' === ++ -> =>",
    "\"unterminated\n/* unterminated",
    "\xEF\xBB\xBF"
    "x",
    "variable ğ €",
};

void collectSources(const std::filesystem::path &directory, std::vector<std::string> &out) {
    std::error_code error;
    if (!std::filesystem::exists(directory, error))
        return;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(directory, error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".sqt")
            continue;
        std::ifstream stream(entry.path(), std::ios::binary);
        std::stringstream buffer;
        buffer << stream.rdbuf();
        out.push_back(buffer.str());
    }
}

} // namespace

TEST(lossless_all_examples) {
    std::vector<std::string> sources(std::begin(kSamples), std::end(kSamples));
    collectSources("tests/frontend", sources);
    collectSources("examples", sources);
    for (const std::string &source : sources) {
        DiagnosticSink sink;
        SourceFile file = SourceFile::load("t.sqt", source, sink);
        std::vector<Token> tokens = lexAll(file, sink);
        std::string joined;
        for (const Token &token : tokens)
            joined += token.text;
        CHECK_EQ(joined, std::string(file.text()));
        // Token ranges are adjacent and ordered: no gaps, no overlaps.
        size_t expectedBegin = 0;
        for (const Token &token : tokens) {
            CHECK_EQ(token.span.begin, expectedBegin);
            expectedBegin = token.span.end;
        }
        CHECK_EQ(expectedBegin, file.size());
    }
}
