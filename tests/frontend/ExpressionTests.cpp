// Step 3 tests: the expression parser (precedence, associativity, ambiguity rules). Issue #311.
// Every precedence/ambiguity rule has at least one positive and one negative test.
#include "ParserSupport.h"
#include "TestSupport.h"

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseExpressionText;
using saqut::frontend::testing::parseUnit;

TEST(precedence_multiplication_addition) {
    Parsed parsed = parseExpressionText("a + b * c");
    CHECK_EQ(parsed.shape(),
             std::string("(Binary \"+\" (Name \"a\") (Binary \"*\" (Name \"b\") (Name \"c\")))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    // negative: the reverse does not produce a wrong tree
    Parsed reversed = parseExpressionText("a * b + c");
    CHECK_EQ(reversed.shape(),
             std::string("(Binary \"+\" (Binary \"*\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(precedence_left_combination) {
    CHECK_EQ(parseExpressionText("a - b - c").shape(),
             std::string("(Binary \"-\" (Binary \"-\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a / b % c").shape(),
             std::string("(Binary \"%\" (Binary \"/\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(precedence_all_levels) {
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

TEST(precedence_as_unary_minus) {
    Parsed parsed = parseExpressionText("-x as byte");
    CHECK_EQ(parsed.shape(), std::string("(Cast (Unary \"-\" (Name \"x\")) (NamedType \"byte\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parseExpressionText("!a as bool").shape(),
             std::string("(Cast (Unary \"!\" (Name \"a\")) (NamedType \"bool\"))"));
}

TEST(precedence_as_than_multiplication_tight) {
    CHECK_EQ(parseExpressionText("a * b as int").shape(),
             std::string("(Binary \"*\" (Name \"a\") (Cast (Name \"b\") (NamedType \"int\")))"));
    CHECK_EQ(parseExpressionText("x as int as byte").shape(),
             std::string("(Cast (Cast (Name \"x\") (NamedType \"int\")) (NamedType \"byte\"))"));
}

TEST(precedence_bitwise_comparison) {
    CHECK_EQ(parseExpressionText("a & b == c").shape(),
             std::string("(Binary \"==\" (Binary \"&\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a | b != c").shape(),
             std::string("(Binary \"!=\" (Binary \"|\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(precedence_question_question_right) {
    CHECK_EQ(parseExpressionText("a ?? b ?? c").shape(),
             std::string("(Binary \"??\" (Name \"a\") (Binary \"??\" (Name \"b\") (Name \"c\")))"));
    // negative: a left-associative operator gives the opposite shape
    CHECK_EQ(parseExpressionText("a + b + c").shape(),
             std::string("(Binary \"+\" (Binary \"+\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
}

TEST(comparison_chain_diagnostic) {
    Parsed parsed = parseExpressionText("a < b < c");
    CHECK_EQ(parsed.codes(), std::string("ComparisonChain"));
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(Binary \"<\" (Binary \"<\" (Name \"a\") (Name \"b\")) (Name \"c\"))")); // the tree is
                                                                                      // still built
    CHECK_EQ(parseExpressionText("a == b == c").codes(), std::string("ComparisonChain"));
    CHECK_EQ(parseExpressionText("a <= b >= c").codes(), std::string("ComparisonChain"));
    // negative: different levels are not a chain; a parenthesized chain is not a chain
    CHECK_EQ(parseExpressionText("a < b == c").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("(a < b) < c").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("a < b && b < c").codes(), std::string(""));
}

TEST(generic_vs_comparison) {
    Parsed parsed = parseExpressionText("a < b > c");
    CHECK_EQ(parsed.codes(), std::string("ComparisonChain"));
    CHECK_EQ(parsed.count(NodeKind::NamedType), 0u); // never type arguments in an expression
    CHECK_EQ(parsed.count(NodeKind::Binary), 2u);
}

TEST(generic_closing_double) {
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

TEST(shift_adjacent) {
    Parsed parsed = parseExpressionText("a >> b");
    CHECK_EQ(parsed.shape(), std::string("(Binary \">>\" (Name \"a\") (Name \"b\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parseExpressionText("a << b >> c").shape(),
             std::string("(Binary \">>\" (Binary \"<<\" (Name \"a\") (Name \"b\")) (Name \"c\"))"));
    CHECK_EQ(parseExpressionText("a > b").shape(),
             std::string("(Binary \">\" (Name \"a\") (Name \"b\"))"));
}

TEST(shift_spaced_error) {
    Parsed parsed = parseExpressionText("a > > b");
    CHECK(parsed.sink.errorCount() >= 1u);
    CHECK_EQ(parsed.codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("a >>> b").codes().substr(0, 18),
             std::string("ExpectedExpression"));
}

TEST(as_mode_valid) {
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

TEST(as_mode_unknown) {
    Parsed parsed = parseExpressionText("x as<promotion> int");
    CHECK_EQ(parsed.codes(), std::string("InvalidCastMode"));
    CHECK_EQ(parseExpressionText("x as<Wrap> int").codes(),
             std::string("InvalidCastMode")); // upper case
    CHECK_EQ(parseExpressionText("x as<> int").codes().substr(0, 15),
             std::string("InvalidCastMode"));
}

TEST(as_after_less_than) {
    Parsed parsed = parseExpressionText("x as <");
    CHECK(parsed.codes().find("InvalidCastMode") != std::string::npos);
    CHECK(parseExpressionText("x as < 5").codes().find("InvalidCastMode") != std::string::npos);
}

TEST(as_enum_comparison) {
    Parsed parsed = parseExpressionText("a as Color < b");
    CHECK_EQ(parsed.shape(),
             std::string("(Binary \"<\" (Cast (Name \"a\") (NamedType \"Color\")) (Name \"b\"))"));
    CHECK_EQ(parsed.codes(), std::string(""));
}

TEST(as_target_missing) {
    Parsed parsed = parseExpressionText("x as ;");
    CHECK_EQ(parsed.codes().substr(0, 12), std::string("ExpectedType"));
}

TEST(lambda_vs_call_position) {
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

TEST(lambda_empty_parameter) {
    Parsed lambda = parseExpressionText("bool() { }");
    CHECK_EQ(lambda.shape(), std::string("(Lambda (NamedType \"bool\") (ParameterList) (Block))"));
    CHECK_EQ(lambda.codes(), std::string(""));
    Parsed call = parseExpressionText("bool()");
    CHECK_EQ(call.codes(), std::string("TypeKeywordCall"));
    CHECK_EQ(parseExpressionText("bool(1)").codes(), std::string("TypeKeywordCall"));
    CHECK_EQ(parseExpressionText("Item() { }").count(NodeKind::Lambda), 1u);
}

TEST(lambda_parameter_untyped) {
    Parsed parsed = parseExpressionText("bool(a : int, b) { return true; }");
    CHECK_EQ(parsed.codes(), std::string("MissingTypeAnnotation"));
    CHECK_EQ(parsed.count(NodeKind::Lambda), 1u);
}

TEST(function_type_many_parameter) {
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

TEST(struct_constant_vs_block) {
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

TEST(empty_braced_in_expression) {
    CHECK_EQ(parseExpressionText("{}").shape(), std::string("(StructLiteral)"));
    CHECK_EQ(parseUnit("let a : P = {};").count(NodeKind::StructLiteral), 1u);
    CHECK_EQ(parseUnit("{}").shape(),
             std::string("(SourceUnit (Block))")); // a block at statement start
}

TEST(struct_constant_faulty_field) {
    CHECK_EQ(parseExpressionText("{1, 2}").codes().substr(0, 18),
             std::string("ExpectedIdentifier"));
    CHECK(parseExpressionText("{a 1}").sink.errorCount() >= 1u);
}

TEST(ternary_diagnostic) {
    Parsed parsed = parseExpressionText("a ? b : c");
    CHECK_EQ(parsed.codes(), std::string("TernaryNotSupported")); // a single diagnostic
    CHECK_EQ(parsed.shape(),
             std::string("(ErrorExpression (Name \"a\") (Name \"b\") (Name \"c\"))"));
    Parsed ternaryInLet = parseUnit("let a : int = x < 20 ? 3 : 4;");
    CHECK_EQ(ternaryInLet.codes(), std::string("TernaryNotSupported"));
    CHECK_EQ(parseExpressionText("a ? 1 : 2").codes(), std::string("TernaryNotSupported"));
}

TEST(question_suffix_valid) {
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

TEST(question_suffix_ternary_heuristic) {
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

TEST(catch_else_chain) {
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

TEST(catch_precedence) {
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

TEST(move_only_in_argument) {
    Parsed good = parseExpressionText("c.send(move a, copy b)");
    CHECK_EQ(good.codes(), std::string(""));
    CHECK_EQ(good.shape(),
             std::string(
                 "(Call (Member \"send\" (Name \"c\")) (MoveArgument (Name \"a\")) (CopyArgument "
                 "(Name \"b\")))"));
    Parsed bad = parseUnit("let b : T = move a;");
    CHECK_EQ(bad.codes(), std::string("MoveCopyOutsideArgument"));
    CHECK_EQ(parseUnit("move a;").codes(), std::string("MoveCopyOutsideArgument"));
}

// `copy x` is a deep copy expression (K-105): valid wherever a value stands, binds like a unary
// operator.
TEST(copy_is_an_expression) {
    CHECK_EQ(parseUnit("let b : T = copy a.c;").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("copy a + 1").codes(), std::string(""));
    CHECK_EQ(parseExpressionText("copy a + 1").shape(),
             std::string("(Binary \"+\" (CopyArgument (Name \"a\")) (Integer \"1\"))"));
    CHECK_EQ(parseExpressionText("f(copy a.b[0])").codes(), std::string(""));
}

TEST(assignment_chain_error) {
    CHECK_EQ(parseUnit("a = b = c;").codes(), std::string("ChainedAssignment"));
    CHECK_EQ(parseUnit("a = b;").codes(), std::string(""));
    CHECK_EQ(parseUnit("a += 1; a -= 1; a *= 2; a /= 2; a %= 2;").codes(), std::string(""));
    CHECK_EQ(parseUnit("a += b -= c;").codes(), std::string("ChainedAssignment"));
    CHECK_EQ(parseUnit("1 = 2;").codes(), std::string("InvalidAssignmentTarget"));
    CHECK_EQ(parseUnit("a.b[1].c = 3;").codes(), std::string(""));
    CHECK_EQ(parseUnit("f() = 3;").codes(), std::string("InvalidAssignmentTarget"));
}

TEST(assignment_expression_not) {
    // assignment is not an expression: it cannot appear in an argument or a condition
    CHECK(parseExpressionText("f(a = 1)").sink.errorCount() >= 1u);
    CHECK(parseUnit("if (a = 1) { }").sink.errorCount() >= 1u);
}

// DECISIONS.md L-6.3 (round 8): a value `if` without `else` is valid syntax (its type is opt).
TEST(if_expression_else_optional) {
    Parsed parsed = parseUnit("let a : opt<int> = if (c) { yield 1; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::IfExpression), 1u);
    CHECK_EQ(parseUnit("if (c) { f(); }").codes(), std::string(""));
    Parsed withElse = parseUnit("let a : int = if (c) { yield 1; } else { yield 2; };");
    CHECK_EQ(withElse.tree.root->children[0]->children[0]->children[1]->children.size(), 3u);
}

TEST(if_expression_else_if) {
    Parsed parsed =
        parseUnit("let a : int = if (c) { yield 1; } else if (d) { yield 2; } else { yield 3; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::IfExpression), 2u);
    // no else at the end of the chain: valid (the value is opt)
    Parsed missing = parseUnit("let a : opt<int> = if (c) { yield 1; } else if (d) { yield 2; };");
    CHECK_EQ(missing.codes(), std::string(""));
    CHECK_EQ(missing.count(NodeKind::IfExpression), 2u);
    Parsed statementChain = parseUnit("if (a) { } else if (b) { } else { }");
    CHECK_EQ(statementChain.codes(), std::string(""));
    CHECK_EQ(statementChain.count(NodeKind::IfStatement), 2u);
}

TEST(if_body_braces_required) {
    Parsed parsed = parseUnit("if (a) x = 1;");
    CHECK_EQ(parsed.codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parsed.count(NodeKind::Assignment), 1u); // the statement is kept
    CHECK_EQ(parseUnit("while (a) f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("for (;;) f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("if (a) { } else f();").codes(), std::string("ExpectedBlock"));
    CHECK_EQ(parseUnit("if (a) { }").codes(), std::string(""));
}

TEST(if_without_parentheses_error) {
    Parsed parsed = parseUnit("if x < 20 { }");
    CHECK_EQ(parsed.codes(),
             std::string("ExpectedToken")); // a single diagnostic; the body is still a block
    CHECK_EQ(parsed.count(NodeKind::IfStatement), 1u);
    CHECK_EQ(parseUnit("while x { }").codes(), std::string("ExpectedToken"));
}

TEST(nested_for_yield) {
    Parsed parsed = parseUnit("let a : int[] = for (let i : int = 0; i < 3; i += 1) {"
                              " let b : int[] = for (let j : int = 0; j < i; j += 1) { yield j; };"
                              " yield i; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::ForExpression), 2u);
    CHECK_EQ(parsed.count(NodeKind::Yield), 2u);
}

TEST(for_parts_empty_may_be) {
    Parsed parsed = parseUnit("for (;;) { break; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(
        parsed.shape(),
        std::string("(SourceUnit (ForStatement (Missing) (Missing) (Missing) (Block (Break))))"));
    CHECK_EQ(parseUnit("for (let i : int = 0; i < 3; i += 1) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (i = 0; i < 3; i += 1) { }").codes(), std::string(""));
}

TEST(suffix_chain) {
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

TEST(new_expression) {
    Parsed parsed = parseExpressionText("new List<int>(1)");
    CHECK_EQ(parsed.shape(),
             std::string("(New (NamedType \"List\" (NamedType \"int\")) (Integer \"1\"))"));
    CHECK_EQ(parseExpressionText("new Point(1, 2)").count(NodeKind::New), 1u);
    CHECK_EQ(parseExpressionText("new Box()").codes(), std::string(""));
    CHECK(parseExpressionText("new").sink.errorCount() >= 1u);
}

TEST(constants_and_unary) {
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

TEST(expression_expected_single_diagnostic) {
    Parsed parsed = parseExpressionText("a + ;");
    CHECK_EQ(parsed.codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText(")").codes().substr(0, 18), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("").codes(), std::string("ExpectedExpression"));
    CHECK_EQ(parseExpressionText("a b").codes(), std::string("UnexpectedToken"));
}

TEST(depth_limit_expression) {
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

// #333: array literals (DECISIONS.md L-9.2) and members of a type keyword (10.2).
TEST(array_literal_shapes) {
    CHECK_EQ(parseExpressionText("[1, 2, [3]]").shape(),
             std::string(
                 "(ArrayLiteral (Integer \"1\") (Integer \"2\") (ArrayLiteral (Integer \"3\")))"));
    CHECK_EQ(parseExpressionText("[]").shape(), std::string("(ArrayLiteral)"));
    CHECK_EQ(
        parseExpressionText("[a + 1][0]").shape(),
        std::string(
            "(Index (ArrayLiteral (Binary \"+\" (Name \"a\") (Integer \"1\"))) (Integer \"0\"))"));
}

// DECISIONS.md K-165: one comma may follow the last element of an array literal.
TEST(array_literal_trailing_comma) {
    CHECK_EQ(parseExpressionText("[1, 2,]").shape(),
             std::string("(ArrayLiteral (Integer \"1\") (Integer \"2\"))"));
    CHECK_EQ(parseExpressionText("[[1,], [],]").shape(),
             std::string("(ArrayLiteral (ArrayLiteral (Integer \"1\")) (ArrayLiteral))"));
    CHECK_EQ(parseUnit("let a : int[] = [\n    1,\n    2, // last\n];").codes(), std::string(""));
    CHECK_EQ(parseUnit("let a : int[] = [1 /* one */, /* none */ ];").codes(), std::string(""));
    // a lone or doubled comma stays an error, one for each run of commas
    for (const char *wrong :
         {"let a : int[] = [,];", "let a : int[] = [, 1];", "let a : int[] = [1,,2];",
          "let a : int[] = [1, 2,,];", "let a : int[] = [,,,];"}) {
        Parsed parsed = parseUnit(wrong);
        CHECK_EQ(parsed.codes(), std::string("ExpectedExpression"));
    }
    // other lists keep their rule
    CHECK(parseUnit("int main() { f(1,); }").sink.errorCount() >= 1u);
    CHECK(parseUnit("void f(a : int,) { }").sink.errorCount() >= 1u);
    CHECK(parseUnit("let p : P = {x = 1,};").sink.errorCount() >= 1u);
    CHECK(parseUnit("let m : Map<int, int,> = null;").sink.errorCount() >= 1u);
    Parsed unclosed = parseUnit("let a : int[] = [1, 2;");
    CHECK(unclosed.sink.errorCount() >= 1u);
}

TEST(type_keyword_member) {
    CHECK_EQ(parseExpressionText("int.max").shape(),
             std::string("(Member \"max\" (Name \"int\"))"));
    CHECK_EQ(parseExpressionText("string.create(3)").shape(),
             std::string("(Call (Member \"create\" (Name \"string\")) (Integer \"3\"))"));
    Parsed call = parseUnit("let n : int = int(5);");
    CHECK(call.sink.errorCount() >= 1u); // a type keyword is still not a function
}

// DECISIONS.md L-6.6: switch, statement and value form; no fallthrough.
TEST(switch_shapes) {
    Parsed statement = parseUnit("switch (a) { case 1, 2: f(); g(); default: h(); }");
    CHECK_EQ(statement.codes(), std::string(""));
    CHECK_EQ(statement.count(NodeKind::SwitchStatement), 1u);
    CHECK_EQ(statement.count(NodeKind::SwitchCase), 2u);
    CHECK_EQ(statement.count(NodeKind::Call), 3u);
    CHECK_EQ(statement.count(NodeKind::Integer), 2u); // both values of `case 1, 2`
    Parsed value = parseUnit("let x : int = switch (n) { case 1: yield 10; default: yield 0; };");
    CHECK_EQ(value.codes(), std::string(""));
    CHECK_EQ(value.count(NodeKind::SwitchExpression), 1u);
    CHECK_EQ(value.count(NodeKind::Yield), 2u);
    CHECK(parseUnit("switch (a) { f(); }").sink.errorCount() >= 1u);
    CHECK(parseUnit("switch (a) { case 1 f(); }").sink.errorCount() >= 1u);
    CHECK(parseUnit("case 1: f();").sink.errorCount() >= 1u);
    CHECK_EQ(parseUnit("switch (a) { case 1: switch (b) { default: f(); } }")
                 .count(NodeKind::SwitchStatement),
             2u);
}

TEST(member_named_from) {
    CHECK_EQ(parseExpressionText("Color.from(3)").shape(),
             std::string("(Call (Member \"from\" (Name \"Color\")) (Integer \"3\"))"));
}

// DECISIONS.md L-5.1: a lambda takes any return type, also one of several words.
TEST(lambda_return_type_of_several_words) {
    const std::pair<const char *, const char *> lambdas[] = {
        {"Result<void>() { return; }", "Result<void>"},
        {"Result<int>(a : int) { return a; }", "Result<int>"},
        {"opt<int>() { return null; }", "opt<int>"},
        {"weak<Node>(n : Node) { return weak(n); }", "weak<Node>"},
        {"Box<Pair<int, string>>(s : string) { return b; }", "Pair<int, string>>"},
        {"Box<Box<Box<int>>>() { return b; }", "Box<Box<Box<int>>>"},
        {"Box<bool(int)>() { return b; }", "Box<bool(int)>"},
        {"int[]() { return a; }", "int[]"},
        {"int[][](a : int) { return b; }", "int[][]"},
        {"Point[]() { return a; }", "Point[]"},
        {"Result<int[]>() { return a; }", "Result<int[]>"},
        {"channel<int>() { return c; }", "channel<int>"},
        {"channel<int>(a : int) { return c; }", "channel<int>"},
        {"Result<int>(a) { return a; }", ""}, // untyped parameter: reported, still a lambda
        {"Result<int>(...a : int) { return 1; }", ""},
    };
    for (const auto &[source, type] : lambdas) {
        Parsed parsed = parseExpressionText(std::string("f(") + source + ")");
        CHECK_EQ(parsed.count(NodeKind::Lambda), 1u);
        if (*type != '\0')
            CHECK_EQ(parsed.codes(), std::string(""));
        else
            CHECK(parsed.sink.errorCount() >= 1u);
    }
}

// What was an expression before stays the same expression.
TEST(lambda_return_type_does_not_steal_expressions) {
    const char *expressions[] = {
        "a < b > (c)",      "f(a < b, c > (d))",    "f(a < b, c > d)",       "f(a < b, c >> (d))",
        "xs[0](a)",         "xs[i](a, b)",          "f(xs[0], ys[1])",       "f(a < b, (c) > d)",
        "a < b && c > (d)", "f(a < g(x), y > (z))", "f(i < n, xs[0] > (k))", "channel<int>(n)",
        "mutex<Point>(p)",  "atomic<int>(a, b)",
    };
    for (const char *source : expressions) {
        Parsed parsed = parseExpressionText(source);
        CHECK_EQ(parsed.count(NodeKind::Lambda), 0u);
    }
    CHECK_EQ(parseExpressionText("f(a < b, c > (d))").shape(),
             std::string("(Call (Name \"f\") (Binary \"<\" (Name \"a\") (Name \"b\")) (Binary "
                         "\">\" (Name \"c\") (Paren (Name \"d\"))))"));
    const char *statements[] = {
        "if (a < b > (c)) { g(); }",
        "if (i < n) { g(); }",
        "while (i < n && j > (m)) { g(); }",
        "switch (g(a < b)) { default: { } }",
        "for (let i : int = 0; i < n; i += 1) { g(); }",
        "lock (m as v) { g(); }",
        "for (const x : int in channel<int>(n)) { g(); }",
        "let c : channel<int> = channel<int>(n);",
        "if (ready(xs[0])) { g(); }",
    };
    for (const char *source : statements) {
        Parsed parsed = parseUnit(std::string("void main() { ") + source + " }");
        CHECK_EQ(parsed.count(NodeKind::Lambda), 0u);
    }
    // a block right after a creation does not make it a lambda without typed parameters
    CHECK_EQ(parseExpressionText("channel<int>(n) { }").count(NodeKind::Lambda), 0u);
    CHECK_EQ(parseExpressionText("f<int>(x)").count(NodeKind::Lambda), 0u);
}

// DECISIONS.md K-157: `name<types>(`, and what stays two comparisons.
TEST(explicit_type_arguments_of_a_call) {
    const char *generic[] = {"pick<int>(items)",        "f<string, int[]>(a, b)",
                             "f<Box<int>>(x)",          "f<Box<Box<int>>>(x)",
                             "f<int(int)>(g)",          "g(f<Box<a>, b>(x))",
                             "deserialize<Node>(data)?"};
    for (const char *source : generic) {
        Parsed parsed = parseExpressionText(source);
        CHECK_EQ(parsed.codes(), std::string(""));
        CHECK(parsed.count(NodeKind::NamedType) >= 1u);
    }
    const char *comparisons[] = {"a < b",
                                 "a < (b)",
                                 "f(a < b, c > (d))",
                                 "f(a < b<c, c > (d))",
                                 "f(a < b, b < c, c > (d), a > (b))",
                                 "f(a < b, c >> (d))",
                                 "f(a < g(x), y > (z))",
                                 "f(x.a < b, c > (d))"};
    for (const char *source : comparisons) {
        Parsed parsed = parseExpressionText(source);
        CHECK_EQ(parsed.count(NodeKind::NamedType), 0u);
    }
    // two user types are read as types when the file declares or imports the name
    CHECK_EQ(
        parseUnit("int f<K, V>(k : K, v : V) { return 0; } void main() { f<A, B>(a, b); }").codes(),
        std::string(""));
    CHECK_EQ(parseUnit("import { f } from \"x\"; void main() { f<A, B>(a, b); }").codes(),
             std::string(""));
}
