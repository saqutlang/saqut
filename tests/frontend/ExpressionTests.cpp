// Step 3 tests: the expression parser (precedence, associativity, ambiguity rules). Issue #311.
// Every precedence/ambiguity rule has at least one positive and one negative test.
#include "ParserSupport.h"
#include "TestSupport.h"

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseExpressionText;
using saqut::frontend::testing::parseUnit;

TEST(oncelik_carpma_toplama) {
    Parsed parsed = parseExpressionText("a + b * c");
    CHECK_EQ(parsed.shape(),
             std::string("(Binary \"+\" (Name \"a\") (Binary \"*\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    // negative: the reverse does not produce a wrong tree
    Parsed reversed = parseExpressionText("a * b + c");
    CHECK_EQ(reversed.shape(),
             std::string("(Binary \"+\" (Binary \"*\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(oncelik_sol_birlesim) {
    CHECK_EQ(parseExpressionText("a - b - c").shape(),
             std::string("(Binary \"-\" (Binary \"-\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a / b % c").shape(),
             std::string("(Binary \"%\" (Binary \"/\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(oncelik_tum_duzeyler) {
    // Low to high: ?? || && == < | ^ & << + *
    CHECK_EQ(parseExpressionText("a ?? b || c").shape(),
             std::string("(Binary \"??\" (Name \"a\") (Binary \"||\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a || b && c").shape(),
             std::string("(Binary \"||\" (Name \"a\") (Binary \"&&\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a && b == c").shape(),
             std::string("(Binary \"&&\" (Name \"a\") (Binary \"==\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a == b < c").shape(),
             std::string("(Binary \"==\" (Name \"a\") (Binary \"<\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a < b | c").shape(),
             std::string("(Binary \"<\" (Name \"a\") (Binary \"|\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a | b ^ c").shape(),
             std::string("(Binary \"|\" (Name \"a\") (Binary \"^\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a ^ b & c").shape(),
             std::string("(Binary \"^\" (Name \"a\") (Binary \"&\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a & b << c").shape(),
             std::string("(Binary \"&\" (Name \"a\") (Binary \"<<\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parseExpressionText("a << b + c").shape(),
             std::string("(Binary \"<<\" (Name \"a\") (Binary \"+\" (Name \"b\") (Name \"c\")))"));
}

TEST(oncelik_as_tekli_eksi) {
    Parsed parsed = parseExpressionText("-x as byte");
    CHECK_EQ(parsed.shape(), std::string("(Cast (Unary \"-\" (Name \"x\")) (NamedType \"byte\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parseExpressionText("!a as bool").shape(),
             std::string("(Cast (Unary \"!\" (Name \"a\")) (NamedType \"bool\"))"));
}

TEST(oncelik_as_carpmadan_siki) {
    CHECK_EQ(parseExpressionText("a * b as int").shape(),
             std::string("(Binary \"*\" (Name \"a\") (Cast (Name \"b\") (NamedType \"int\")))"));
    CHECK_EQ(parseExpressionText("x as int as byte").shape(),
             std::string("(Cast (Cast (Name \"x\") (NamedType \"int\")) (NamedType \"byte\"))"));
}

TEST(oncelik_bitsel_karsilastirma) {
    CHECK_EQ(parseExpressionText("a & b == c").shape(),
             std::string("(Binary \"==\" (Binary \"&\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a | b != c").shape(),
             std::string("(Binary \"!=\" (Binary \"|\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(oncelik_soru_soru_sag) {
    CHECK_EQ(parseExpressionText("a ?? b ?? c").shape(),
             std::string("(Binary \"??\" (Name \"a\") (Binary \"??\" (Name \"b\") (Name \"c\")))"));
    // negative: a left-associative operator gives the opposite shape
    CHECK_EQ(parseExpressionText("a + b + c").shape(),
             std::string("(Binary \"+\" (Binary \"+\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(karsilastirma_zincir_tani) {
    Parsed parsed = parseExpressionText("a < b < c");
    CHECK_EQ(parsed.codes(), std::string("ComparisonChain"));
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(Binary \"<\" (Binary \"<\" (Name \"a\") (Name \"b\")) (Name \"c\"))")); // the tree is
                                                                                      // still
                                                                                      // kurulur
    CHECK_EQ(parseExpressionText("a == b == c").codes(), std::string("ComparisonChain"));
    CHECK_EQ(parseExpressionText("a <= b >= c").codes(), std::string("ComparisonChain"));
    // negative: different levels are not a chain; a parenthesized chain is not a chain
    CHECK_EQ(parseExpressionText("a < b == c").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("(a < b) < c").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("a < b && b < c").codes(), std::string(""));
}

TEST(jenerik_vs_karsilastirma) {
    Parsed parsed = parseExpressionText("a < b > c");
    CHECK_EQ(parsed.codes(), std::string("ComparisonChain"));
    CHECK_EQ(parsed.count(NodeKind::NamedType), 0u); // never type arguments in an expression
    CHECK_EQ(parsed.count(NodeKind::Binary), 2u);
}

TEST(jenerik_kapanis_cift) {
    Parsed parsed = parseUnit("let a : List<List<int>> = b;");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(
        parsed.shape(),
        std::string("(SourceUnit (Let (Declarator \"a\" (NamedType \"List\" (NamedType \"List\" "
                    "(NamedType \"int\"))) (Name \"b\"))))"));
    Parsed triple = parseUnit("let a : Result<opt<List<int>>> = b;");
    CHECK_EQ(triple.codes(), std::string(""));
    Parsed spaced = parseUnit("let a : List<List<int> > = b;");
    CHECK_EQ(spaced.codes(), std::string(""));
}

TEST(kaydirma_bitisik) {
    Parsed parsed = parseExpressionText("a >> b");
    CHECK_EQ(parsed.shape(), std::string("(Binary \">>\" (Name \"a\") (Name \"b\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parseExpressionText("a << b >> c").shape(),
             std::string("(Binary \">>\" (Binary \"<<\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a > b").shape(),
             std::string("(Binary \">\" (Name \"a\") (Name \"b\"))"));
}

TEST(kaydirma_bosluklu_hata) {
    Parsed parsed = parseExpressionText("a > > b");
    CHECK(parsed.sink.errorCount() >= 1u);
    CHECK_EQ(parsed.codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("a >>> b").codes().substr(0, 18),
             std::string("ExpectedExpression"));
}

TEST(as_kip_gecerli) {
    Parsed parsed = parseExpressionText("x as<wrap> byte < 3");
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(Binary \"<\" (Cast \"wrap\" (Name \"x\") (NamedType \"byte\")) (Integer \"3\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    for (const char *mode : {"wrap", "clamp", "truncate", "round", "floor", "ceil"}) {
        Parsed each = parseExpressionText(std::string("x as<") + mode + "> int");
        CHECK_EQ(each.codes(), std::string(""));
        CHECK_EQ(each.shape(),
                 "(Cast \"" + std::string(mode) + "\" (Name \"x\") (NamedType \"int\"))");
    }
}

TEST(as_kip_bilinmeyen) {
    Parsed parsed = parseExpressionText("x as<promotion> int");
    CHECK_EQ(parsed.codes(), std::string("InvalidCastMode"));
    CHECK_EQ(parseExpressionText("x as<Wrap> int").codes(),
             std::string("InvalidCastMode")); // upper case
    CHECK_EQ(parseExpressionText("x as<> int").codes().substr(0, 15),
             std::string("InvalidCastMode"));
}

TEST(as_sonra_kucuktur) {
    Parsed parsed = parseExpressionText("x as <");
    CHECK(parsed.codes().find("InvalidCastMode") != std::string::npos);
    CHECK(parseExpressionText("x as < 5").codes().find("InvalidCastMode") != std::string::npos);
}

TEST(as_enum_karsilastirma) {
    Parsed parsed = parseExpressionText("a as Color < b");
    CHECK_EQ(parsed.shape(),
             std::string("(Binary \"<\" (Cast (Name \"a\") (NamedType \"Color\")) (Name \"b\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
}

TEST(as_hedef_eksik) {
    Parsed parsed = parseExpressionText("x as ;");
    CHECK_EQ(parsed.codes().substr(0, 12), std::string("ExpectedType"));
}

TEST(lambda_vs_cagri_pozisyon) {
    Parsed call = parseExpressionText("Position(1, 2)");
    CHECK_EQ(call.shape(),
             std::string("(Call (Name \"Position\") (Integer \"1\") (Integer \"2\"))"));
    Parsed lambda = parseExpressionText("Position(x : int, y : int) { return x; }");
    CHECK_EQ(lambda.codes(), std::string(""));
    CHECK_EQ(
        lambda.shape(),
        std::string(
            "(Lambda (NamedType \"Position\") (ParameterList (Parameter \"x\" (NamedType \"int\")) "
            "(Parameter \"y\" (NamedType \"int\"))) (Block (Return (Name \"x\"))))"));
    // negative: without `name :` it is a call (the first argument is an expression)
    CHECK_EQ(parseExpressionText("f(a, b)").count(NodeKind::Lambda), 0u);
    CHECK_EQ(parseExpressionText("f()").shape(), std::string("(Call (Name \"f\"))"));
}

TEST(lambda_bos_parametre) {
    Parsed lambda = parseExpressionText("bool() { }");
    CHECK_EQ(lambda.shape(), std::string("(Lambda (NamedType \"bool\") (ParameterList) (Block))"));
    CHECK_EQ(lambda.codes(), std::string(""));
    Parsed call = parseExpressionText("bool()");
    CHECK_EQ(call.codes(), std::string("TypeKeywordCall"));
    CHECK_EQ(parseExpressionText("bool(1)").codes(), std::string("TypeKeywordCall"));
    CHECK_EQ(parseExpressionText("Item() { }").count(NodeKind::Lambda), 1u);
}

TEST(lambda_parametre_tipsiz) {
    Parsed parsed = parseExpressionText("bool(a : int, b) { return true; }");
    CHECK_EQ(parsed.codes(), std::string("MissingTypeAnnotation"));
    CHECK_EQ(parsed.count(NodeKind::Lambda), 1u);
}

TEST(fonksiyon_tipi_cok_parametre) {
    Parsed parsed = parseUnit("let f : bool(int, string) = g;");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(),
             std::string(
                 "(SourceUnit (Let (Declarator \"f\" (FunctionType (NamedType \"bool\") (NamedType "
                 "\"int\") (NamedType \"string\")) (Name \"g\"))))"));
    CHECK_EQ(parseUnit("let f : bool() = g;").count(NodeKind::FunctionType), 1u);
    CHECK_EQ(parseUnit("let a : int[][] = g;").count(NodeKind::ArrayType), 2u);
    CHECK_EQ(parseUnit("let a : bool(int)[] = g;").count(NodeKind::ArrayType), 1u);
}

TEST(struct_sabiti_vs_blok) {
    Parsed literal = parseExpressionText("{a = 1}");
    CHECK_EQ(literal.shape(),
             std::string("(StructLiteral (FieldInitializer \"a\" (Integer \"1\")))"));
    Parsed two = parseExpressionText("{a = 1, b = \"x\"}");
    CHECK_EQ(two.count(NodeKind::FieldInitializer), 2u);
    // `{` at statement start is a block
    Parsed block = parseUnit("{ a = 1; }");
    CHECK_EQ(block.shape(),
             std::string("(SourceUnit (Block (Assignment \"=\" (Name \"a\") (Integer \"1\"))))"));
    // in expression position (right of an assignment, return) it is a literal
    Parsed assigned = parseUnit("let p : P = {a = 1}; q = {b = 2}; r = f({c = 3});");
    CHECK_EQ(assigned.codes(), std::string(""));
    CHECK_EQ(assigned.count(NodeKind::StructLiteral), 3u);
    CHECK_EQ(parseUnit("void f() { return {left = 1}; }").count(NodeKind::StructLiteral), 1u);
}

TEST(bos_suslu_ifadede) {
    CHECK_EQ(parseExpressionText("{}").shape(), std::string("(StructLiteral)"));
    CHECK_EQ(parseUnit("let a : P = {};").count(NodeKind::StructLiteral), 1u);
    CHECK_EQ(parseUnit("{}").shape(),
             std::string("(SourceUnit (Block))")); // a block at statement start
}

TEST(struct_sabiti_hatali_alan) {
    CHECK_EQ(parseExpressionText("{1, 2}").codes().substr(0, 18),
             std::string("ExpectedIdentifier"));
    CHECK(parseExpressionText("{a 1}").sink.errorCount() >= 1u);
}

TEST(ternary_tani) {
    Parsed parsed = parseExpressionText("a ? b : c");
    CHECK_EQ(parsed.codes(), std::string("TernaryNotSupported")); // a single diagnostic
    CHECK_EQ(parsed.shape(),
             std::string("(ErrorExpression (Name \"a\") (Name \"b\") (Name \"c\"))"));
    Parsed ternaryInLet = parseUnit("let a : int = x < 20 ? 3 : 4;");
    CHECK_EQ(ternaryInLet.codes(), std::string("TernaryNotSupported"));
    CHECK_EQ(parseExpressionText("a ? 1 : 2").codes(), std::string("TernaryNotSupported"));
}

TEST(soru_sonek_gecerli) {
    Parsed parsed = parseExpressionText("f()? + 1");
    CHECK_EQ(parsed.shape(),
             std::string("(Binary \"+\" (Propagate (Call (Name \"f\"))) (Integer \"1\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parseExpressionText("f()?.x").shape(),
             std::string("(Member \"x\" (Propagate (Call (Name \"f\"))))"));
    CHECK_EQ(parseExpressionText("readFile(p)?").shape(),
             std::string("(Propagate (Call (Name \"readFile\") (Name \"p\")))"));
    CHECK_EQ(parseExpressionText("f()?? 1").codes(),
             std::string("")); // `??` is a separate operator
    CHECK_EQ(parseExpressionText("f()?;").count(NodeKind::Propagate), 1u);
}

TEST(soru_sonek_ternary_sezgisi) {
    CHECK_EQ(parseExpressionText("f()? x").codes().substr(0, 19),
             std::string("TernaryNotSupported"));
    CHECK_EQ(parseExpressionText("f()? 1").codes().substr(0, 19),
             std::string("TernaryNotSupported"));
    CHECK_EQ(parseExpressionText("f()? (1)").codes().substr(0, 19),
             std::string("TernaryNotSupported"));
    CHECK_EQ(parseExpressionText("f()? \"s\"").codes().substr(0, 19),
             std::string("TernaryNotSupported"));
    // negative: an expression on the next line is not a ternary
    Parsed nextLine = parseUnit("let a : int = f()?\n;");
    CHECK_EQ(nextLine.codes(), std::string(""));
    Parsed newline = parseUnit("f()?\ng();");
    CHECK_EQ(newline.codes(), std::string("ExpectedSemicolon"));
}

TEST(catch_else_zincir) {
    Parsed parsed = parseExpressionText("f() catch e { yield 1; } else { yield 2; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(),
             std::string(
                 "(Else (Catch \"e\" (Call (Name \"f\")) (Block (Yield (Integer \"1\")))) (Block "
                 "(Yield (Integer \"2\"))))"));
    CHECK_EQ(
        parseExpressionText("g() else { yield 1; } catch e { yield 2; }").count(NodeKind::Catch),
        1u);
    CHECK_EQ(parseExpressionText("a.b() else { return; }").shape(),
             std::string("(Else (Call (Member \"b\" (Name \"a\"))) (Block (Return)))"));
}

TEST(catch_oncelik) {
    Parsed parsed = parseExpressionText("a + f() catch e { yield 1; }");
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(Binary \"+\" (Name \"a\") (Catch \"e\" (Call (Name \"f\")) (Block (Yield (Integer "
            "\"1\")))))"));
    // negative: a diagnostic if the binding name is missing
    CHECK_EQ(parseExpressionText("f() catch { yield 1; }").codes(),
             std::string("ExpectedIdentifier"));
}

TEST(move_yalniz_argumanda) {
    Parsed good = parseExpressionText("c.send(move a, copy b)");
    CHECK_EQ(good.codes(), std::string(""));
    CHECK_EQ(good.shape(),
             std::string(
                 "(Call (Member \"send\" (Name \"c\")) (MoveArgument (Name \"a\")) (CopyArgument "
                 "(Name \"b\")))"));
    Parsed bad = parseUnit("let b : T = move a;");
    CHECK_EQ(bad.codes(), std::string("MoveCopyOutsideArgument"));
    CHECK_EQ(parseExpressionText("copy a + 1").codes(), std::string("MoveCopyOutsideArgument"));
    CHECK_EQ(parseUnit("move a;").codes(), std::string("MoveCopyOutsideArgument"));
}

TEST(atama_zinciri_hata) {
    CHECK_EQ(parseUnit("a = b = c;").codes(), std::string("ChainedAssignment"));
    CHECK_EQ(parseUnit("a = b;").codes(), std::string(""));
    CHECK_EQ(parseUnit("a += 1; a -= 1; a *= 2; a /= 2; a %= 2;").codes(), std::string(""));
    CHECK_EQ(parseUnit("a += b -= c;").codes(), std::string("ChainedAssignment"));
    CHECK_EQ(parseUnit("1 = 2;").codes(), std::string("InvalidAssignmentTarget"));
    CHECK_EQ(parseUnit("a.b[1].c = 3;").codes(), std::string(""));
    CHECK_EQ(parseUnit("f() = 3;").codes(), std::string("InvalidAssignmentTarget"));
}

TEST(atama_ifade_degil) {
    // assignment is not an expression: it cannot appear in an argument or a condition
    CHECK(parseExpressionText("f(a = 1)").sink.errorCount() >= 1u);
    CHECK(parseUnit("if (a = 1) { }").sink.errorCount() >= 1u);
}

TEST(if_ifade_else_yok_tani) {
    Parsed parsed = parseUnit("let a : int = if (c) { yield 1; };");
    CHECK_EQ(parsed.codes(), std::string("ExpressionIfMissingElse"));
    // negative: in statement position else is not required
    CHECK_EQ(parseUnit("if (c) { f(); }").codes(), std::string(""));
}

TEST(if_ifade_else_if) {
    Parsed parsed =
        parseUnit("let a : int = if (c) { yield 1; } else if (d) { yield 2; } else { yield 3; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::IfExpression), 2u);
    // no else at the end of the chain: a single diagnostic (on the inner if)
    Parsed missing = parseUnit("let a : int = if (c) { yield 1; } else if (d) { yield 2; };");
    CHECK_EQ(missing.codes(), std::string("ExpressionIfMissingElse"));
    Parsed statementChain = parseUnit("if (a) { } else if (b) { } else { }");
    CHECK_EQ(statementChain.codes(), std::string(""));
    CHECK_EQ(statementChain.count(NodeKind::IfStatement), 2u);
}

TEST(if_body_braces_required) {
    Parsed parsed = parseUnit("if (a) x = 1;");
    CHECK_EQ(parsed.codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parsed.count(NodeKind::Assignment), 1u); // komut korunur
    CHECK_EQ(parseUnit("while (a) f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("for (;;) f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("if (a) { } else f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("if (a) { }").codes(), std::string(""));
}

TEST(if_parantezsiz_hata) {
    Parsed parsed = parseUnit("if x < 20 { }");
    CHECK_EQ(parsed.codes(),
             std::string("ExpectedToken")); // a single diagnostic; the body is still a block
    CHECK_EQ(parsed.count(NodeKind::IfStatement), 1u);
    CHECK_EQ(parseUnit("while x { }").codes(), std::string("ExpectedToken"));
}

TEST(ic_ice_for_yield) {
    Parsed parsed = parseUnit("let a : int[] = for (let i : int = 0; i < 3; i += 1) {"
                              " let b : int[] = for (let j : int = 0; j < i; j += 1) { yield j; };"
                              " yield i; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::ForExpression), 2u);
    CHECK_EQ(parsed.count(NodeKind::Yield), 2u);
}

TEST(for_parcalari_bos_olabilir) {
    Parsed parsed = parseUnit("for (;;) { break; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(
        parsed.shape(),
        std::string("(SourceUnit (ForStatement (Missing) (Missing) (Missing) (Block (Break))))"));
    CHECK_EQ(parseUnit("for (let i : int = 0; i < 3; i += 1) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (i = 0; i < 3; i += 1) { }").codes(), std::string(""));
}

TEST(sonek_zincir) {
    CHECK_EQ(parseExpressionText("a.b.c").shape(),
             std::string("(Member \"c\" (Member \"b\" (Name \"a\")))"));
    CHECK_EQ(parseExpressionText("a[1][2]").shape(),
             std::string("(Index (Index (Name \"a\") (Integer \"1\")) (Integer \"2\"))"));
    CHECK_EQ(parseExpressionText("f(1)(2)").shape(),
             std::string("(Call (Call (Name \"f\") (Integer \"1\")) (Integer \"2\"))"));
    CHECK_EQ(parseExpressionText("-a.b").shape(),
             std::string("(Unary \"-\" (Member \"b\" (Name \"a\")))"));
    CHECK(parseExpressionText("a.").sink.errorCount() >= 1u);
    CHECK(parseExpressionText("a[1").sink.errorCount() >= 1u);
}

TEST(new_ifadesi) {
    Parsed parsed = parseExpressionText("new List<int>(1)");
    CHECK_EQ(parsed.shape(),
             std::string("(New (NamedType \"List\" (NamedType \"int\")) (Integer \"1\"))"));
    CHECK_EQ(parseExpressionText("new Point(1, 2)").count(NodeKind::New), 1u);
    CHECK_EQ(parseExpressionText("new Box()").codes(), std::string(""));
    CHECK(parseExpressionText("new").sink.errorCount() >= 1u);
}

TEST(sabitler_ve_tekli) {
    CHECK_EQ(parseExpressionText("true").shape(), std::string("(Bool \"true\")"));
    CHECK_EQ(parseExpressionText("null").shape(), std::string("(Null \"null\")"));
    CHECK_EQ(parseExpressionText("this.x").shape(), std::string("(Member \"x\" (This \"this\"))"));
    CHECK_EQ(parseExpressionText("\"s\"").shape(), std::string("(String \"\\\"s\\\"\")"));
    CHECK_EQ(parseExpressionText("--x").sink.errorCount() >= 1u,
             true); // there is no `--`: a lexer diagnostic
    CHECK_EQ(parseExpressionText("- -x").shape(),
             std::string("(Unary \"-\" (Unary \"-\" (Name \"x\")))"));
    CHECK_EQ(parseExpressionText("!~-x").count(NodeKind::Unary), 3u);
    CHECK_EQ(parseExpressionText("(a + b) * c").shape(),
             std::string(
                 "(Binary \"*\" (Paren (Binary \"+\" (Name \"a\") (Name \"b\"))) (Name \"c\"))"));
}

TEST(ifade_bekleniyor_tek_tani) {
    Parsed parsed = parseExpressionText("a + ;");
    CHECK_EQ(parsed.codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText(")").codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("").codes(), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("a b").codes(), std::string("UnexpectedToken"));
}

TEST(derinlik_siniri_ifade) {
    std::string source(1000, '(');
    Parsed parsed = parseExpressionText(source);
    CHECK(parsed.codes().find("NestingTooDeep") != std::string::npos);
    CHECK_EQ(parsed.sink.diagnostics().size() <= 3u, true);
    // below the limit it is fine
    std::string shallow = std::string(200, '(') + "a" + std::string(200, ')');
    CHECK_EQ(parseExpressionText(shallow).codes(), std::string(""));
}

// ---- untyped lambda parameters: `bool(a) { }` gets a dedicated diagnostic ----

TEST(lambda_untyped_parameter_diagnostic) {
    Parsed parsed = parseExpressionText("bool(a) { return true; }");
    CHECK_EQ(parsed.codes(), std::string("MissingTypeAnnotation"));
    REQUIRE(parsed.sink.diagnostics().size() == 1u);
    CHECK_EQ(parsed.sink.diagnostics()[0].message,
             std::string("lambda parameter needs a type: a : int"));
    CHECK_EQ(parsed.count(NodeKind::Lambda), 1u); // the lambda node is still built
    CHECK_EQ(parsed.count(NodeKind::Call), 0u);
    CHECK_EQ(parsed.count(NodeKind::Parameter), 1u);
}

TEST(lambda_untyped_parameter_variants) {
    // several untyped parameters: one diagnostic each, all parameters kept
    Parsed several = parseExpressionText("Position(x, y) { return x; }");
    CHECK_EQ(several.codes(), std::string("MissingTypeAnnotation MissingTypeAnnotation"));
    CHECK_EQ(several.count(NodeKind::Parameter), 2u);
    // mixed typed and untyped: only the untyped one is reported, with the lambda wording
    Parsed mixed = parseExpressionText("bool(a : int, b) { return true; }");
    REQUIRE(mixed.sink.diagnostics().size() == 1u);
    CHECK_EQ(mixed.sink.diagnostics()[0].message,
             std::string("lambda parameter needs a type: b : int"));
    // as a call argument, followed by more statements: siblings survive
    Parsed inCall = parseUnit("apply(values, bool(a) { return a > 1; });\nlet after : int = 2;");
    CHECK_EQ(inCall.codes(), std::string("MissingTypeAnnotation"));
    CHECK_EQ(inCall.count(NodeKind::Lambda), 1u);
    CHECK_EQ(inCall.count(NodeKind::Let), 1u);
    CHECK_EQ(inCall.tree.progressGuardTrips, 0u);
}

TEST(lambda_untyped_parameter_does_not_steal_calls) {
    // calls without a block right after the parentheses stay calls
    CHECK_EQ(parseExpressionText("f(a)").shape(), std::string("(Call (Name \"f\") (Name \"a\"))"));
    CHECK_EQ(parseExpressionText("f(a, b)").count(NodeKind::Lambda), 0u);
    CHECK_EQ(parseUnit("if (check(a)) { f(); }").codes(), std::string(""));
    CHECK_EQ(parseUnit("while (more(a, b)) { f(); }").codes(), std::string(""));
    // an expression argument is not a bare name: `f(a + 1) {` is not a lambda
    CHECK_EQ(parseExpressionText("f(a + 1)").count(NodeKind::Lambda), 0u);
    // typed lambdas stay free of diagnostics
    CHECK_EQ(parseExpressionText("bool(a : int) { return true; }").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("bool() { return true; }").codes(), std::string(""));
}
