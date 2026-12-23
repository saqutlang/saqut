// Step 1 tests: SourceFile loading, line table, column computation, diagnostic skeleton (issue
// #311).
#include "TestSupport.h"
#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"

using namespace saqut::frontend;

namespace {

SourceFile loadText(std::string_view bytes, DiagnosticSink &sink) {
    return SourceFile::load("a.sqt", bytes, sink);
}

} // namespace

TEST(source_empty_file_zero_diagnostic) {
    DiagnosticSink sink;
    SourceFile file = loadText("", sink);
    CHECK_EQ(sink.diagnostics().size(), 0u);
    CHECK_EQ(file.lineCount(), 1u);
    CHECK_EQ(file.size(), 0u);
    LineColumn eof = file.lineColumn(0);
    CHECK_EQ(eof.line, 1u);
    CHECK_EQ(eof.column, 1u);
}

TEST(source_only_comment_zero_diagnostic) {
    DiagnosticSink sink;
    SourceFile file = loadText("// comment only\n/* b */", sink);
    CHECK_EQ(sink.diagnostics().size(), 0u);
    CHECK_EQ(file.lineCount(), 2u);
}

TEST(source_bom_is_dropped) {
    DiagnosticSink sink;
    SourceFile file = loadText("\xEF\xBB\xBFlet", sink);
    CHECK_EQ(sink.diagnostics().size(), 0u);
    CHECK_EQ(std::string(file.text()), std::string("let"));
    CHECK_EQ(file.lineColumn(0).column, 1u);
}

TEST(source_bom_only_at_start) {
    // BOM bytes in the middle are valid UTF-8 (U+FEFF) and are not dropped.
    DiagnosticSink sink;
    SourceFile file = loadText("a\xEF\xBB\xBF", sink);
    CHECK_EQ(sink.diagnostics().size(), 0u);
    CHECK_EQ(file.size(), 4u);
}

TEST(source_line_end_lf) {
    DiagnosticSink sink;
    SourceFile file = loadText("a\nb\nc", sink);
    CHECK_EQ(file.lineCount(), 3u);
    CHECK_EQ(file.lineColumn(2).line, 2u);
    CHECK_EQ(file.lineColumn(4).line, 3u);
}

TEST(source_line_end_crlf_single_is_counted) {
    DiagnosticSink sink;
    SourceFile file = loadText("a\r\nb\r\nc", sink);
    CHECK_EQ(file.lineCount(), 3u);
    CHECK_EQ(file.lineColumn(3).line, 2u);
    CHECK_EQ(file.lineColumn(3).column, 1u);
    CHECK_EQ(std::string(file.lineText(1)), std::string("a"));
}

TEST(source_line_end_single_cr) {
    DiagnosticSink sink;
    SourceFile file = loadText("a\rb\rc", sink);
    CHECK_EQ(file.lineCount(), 3u);
    CHECK_EQ(file.lineColumn(2).line, 2u);
    CHECK_EQ(file.lineColumn(2).column, 1u);
}

TEST(source_line_end_mixed_equivalent) {
    DiagnosticSink sink;
    SourceFile lf = loadText("a\nb\nc\n", sink);
    SourceFile crlf = loadText("a\r\nb\r\nc\r\n", sink);
    SourceFile cr = loadText("a\rb\rc\r", sink);
    CHECK_EQ(lf.lineCount(), 4u);
    CHECK_EQ(crlf.lineCount(), lf.lineCount());
    CHECK_EQ(cr.lineCount(), lf.lineCount());
}

TEST(source_cr_after_lf_separate_double_cr) {
    // "\r\r\n" = a CR line break + a CRLF line break: two line breaks.
    DiagnosticSink sink;
    SourceFile file = loadText("a\r\r\nb", sink);
    CHECK_EQ(file.lineCount(), 3u);
}

TEST(source_last_in_line_lf_none) {
    DiagnosticSink sink;
    SourceFile file = loadText("ab", sink);
    CHECK_EQ(file.lineCount(), 1u);
    LineColumn eof = file.lineColumn(2);
    CHECK_EQ(eof.line, 1u);
    CHECK_EQ(eof.column, 3u);
    CHECK_EQ(std::string(file.lineText(1)), std::string("ab"));
}

TEST(source_last_in_line_lf_var_empty_last_line) {
    DiagnosticSink sink;
    SourceFile file = loadText("ab\n", sink);
    CHECK_EQ(file.lineCount(), 2u);
    CHECK_EQ(file.lineColumn(3).line, 2u);
    CHECK_EQ(std::string(file.lineText(2)), std::string(""));
}

TEST(source_tab_column_one_byte) {
    DiagnosticSink sink;
    SourceFile file = loadText("\t\tx", sink);
    CHECK_EQ(file.lineColumn(2).column, 3u);
}

TEST(source_many_byte_wise_character_column_byte) {
    // "ğ" is 2 bytes, "€" 3 bytes, "😀" 4 bytes: the column counts bytes.
    DiagnosticSink sink;
    SourceFile file = loadText("\xC4\x9F\xE2\x82\xAC\xF0\x9F\x98\x80x", sink);
    CHECK_EQ(sink.diagnostics().size(), 0u);
    CHECK_EQ(file.lineColumn(9).column, 10u);
    CHECK_EQ(file.lineColumn(2).column, 3u);
}

TEST(source_invalid_utf8_diagnostic) {
    DiagnosticSink sink;
    SourceFile file = loadText("a\xFF"
                               "b",
                               sink);
    REQUIRE(sink.diagnostics().size() == 1u);
    CHECK(sink.diagnostics()[0].code == DiagnosticCode::InvalidUtf8);
    CHECK_EQ(sink.diagnostics()[0].span.begin, 1u);
    CHECK_EQ(file.size(), 3u); // loading goes on, the byte is kept
}

TEST(source_invalid_utf8_excessive_long_and_surrogate) {
    DiagnosticSink overlong;
    loadText("\xC0\x80", overlong); // overlong NUL
    CHECK_EQ(overlong.diagnostics().size(), 1u);
    DiagnosticSink surrogate;
    loadText("\xED\xA0\x80", surrogate); // U+D800
    CHECK_EQ(surrogate.diagnostics().size(), 1u);
    DiagnosticSink beyond;
    loadText("\xF4\x90\x80\x80", beyond); // U+110000
    CHECK_EQ(beyond.diagnostics().size(), 1u);
    DiagnosticSink maximum;
    loadText("\xF4\x8F\xBF\xBF", maximum); // U+10FFFF is valid
    CHECK_EQ(maximum.diagnostics().size(), 0u);
}

TEST(source_invalid_utf8_truncated_array_file_end) {
    DiagnosticSink sink;
    loadText("a\xE2\x82", sink);
    REQUIRE(sink.diagnostics().size() == 1u);
    CHECK_EQ(sink.diagnostics()[0].span.begin, 1u);
}

TEST(source_invalid_utf8_continue_bytes_single_diagnostic) {
    DiagnosticSink sink;
    loadText("\xFF\x80\x80\x80 x", sink);
    REQUIRE(sink.diagnostics().size() == 1u);
    CHECK_EQ(sink.diagnostics()[0].span.end, 4u);
}

TEST(source_nul_bytes_diagnostic_and_continue) {
    DiagnosticSink sink;
    std::string bytes("a\0b\0", 4);
    SourceFile file = loadText(bytes, sink);
    REQUIRE(sink.diagnostics().size() == 2u);
    CHECK(sink.diagnostics()[0].code == DiagnosticCode::NullByte);
    CHECK_EQ(sink.diagnostics()[1].span.begin, 3u);
    CHECK_EQ(file.size(), 4u);
}

TEST(source_line_table_first_and_last_byte) {
    DiagnosticSink sink;
    SourceFile file = loadText("ab\ncd\nef", sink);
    CHECK_EQ(file.lineColumn(0).line, 1u);
    CHECK_EQ(file.lineColumn(0).column, 1u);
    CHECK_EQ(file.lineColumn(2).line, 1u); // the "\n" byte is the end of line 1
    CHECK_EQ(file.lineColumn(2).column, 3u);
    CHECK_EQ(file.lineColumn(3).line, 2u); // exactly the start of a line
    CHECK_EQ(file.lineColumn(3).column, 1u);
    CHECK_EQ(file.lineColumn(7).line, 3u); // last byte
    CHECK_EQ(file.lineColumn(8).line, 3u); // EOF position
    CHECK_EQ(file.lineColumn(8).column, 3u);
    CHECK_EQ(file.lineColumn(999).line, 3u); // an offset past the end is clamped to the end
}

TEST(source_line_table_empty_lines) {
    DiagnosticSink sink;
    SourceFile file = loadText("\n\n\nx", sink);
    CHECK_EQ(file.lineCount(), 4u);
    CHECK_EQ(file.lineColumn(1).line, 2u);
    CHECK_EQ(file.lineColumn(3).line, 4u);
}

TEST(diagnostic_text_form) {
    DiagnosticSink sink;
    SourceFile file = loadText("ab\ncd", sink);
    Diagnostic diagnostic{Severity::Error, DiagnosticCode::InvalidUtf8, file.span(4, 5),
                          "something is wrong", ""};
    CHECK_EQ(formatDiagnostic(diagnostic, file),
             std::string("a.sqt:2:2: error: something is wrong [InvalidUtf8]"));
    diagnostic.severity = Severity::Warning;
    diagnostic.suggestion = "write this";
    CHECK_EQ(
        formatDiagnostic(diagnostic, file),
        std::string("a.sqt:2:2: warning: something is wrong [InvalidUtf8]\n  hint: write this"));
}

TEST(diagnostic_limit_when_exceeded_not_and_stops) {
    DiagnosticSink sink(3);
    SourceSpan span{0, 0, 1};
    for (int i = 0; i < 10; ++i)
        sink.error(DiagnosticCode::InvalidUtf8, span, "x");
    REQUIRE(sink.diagnostics().size() == 4u); // 3 errors + 1 note
    CHECK(sink.diagnostics()[3].code == DiagnosticCode::TooManyErrors);
    CHECK(sink.diagnostics()[3].severity == Severity::Note);
    CHECK(sink.full());
    CHECK_EQ(sink.errorCount(), 10u); // the errors that are not shown count too
}

TEST(diagnostic_limit_warnings_give_way_to_errors) {
    DiagnosticSink sink(3);
    SourceSpan span{0, 0, 1};
    for (int i = 0; i < 10; ++i)
        sink.warning(DiagnosticCode::RedundantSemicolon, span, "w");
    CHECK_EQ(sink.diagnostics().size(), 3u); // no note: no error was lost
    CHECK(!sink.full());
    CHECK_EQ(sink.errorCount(), 0u);
    sink.error(DiagnosticCode::InvalidUtf8, span, "first");
    sink.warning(DiagnosticCode::RedundantSemicolon, span, "late");
    sink.error(DiagnosticCode::InvalidUtf8, span, "second");
    REQUIRE(sink.diagnostics().size() == 3u);
    CHECK(sink.diagnostics()[0].severity == Severity::Warning);
    CHECK_EQ(sink.diagnostics()[1].message, std::string("first"));
    CHECK_EQ(sink.diagnostics()[2].message, std::string("second"));
    sink.error(DiagnosticCode::InvalidUtf8, span, "third");
    sink.error(DiagnosticCode::InvalidUtf8, span, "fourth");
    REQUIRE(sink.diagnostics().size() == 4u); // 3 errors + 1 note
    CHECK(sink.diagnostics()[3].code == DiagnosticCode::TooManyErrors);
    CHECK(sink.full());
    CHECK_EQ(sink.errorCount(), 4u);
}

TEST(diagnostic_limit_exact_at_limit_not_none) {
    DiagnosticSink sink(3);
    SourceSpan span{0, 0, 1};
    for (int i = 0; i < 3; ++i)
        sink.error(DiagnosticCode::InvalidUtf8, span, "x");
    CHECK_EQ(sink.diagnostics().size(), 3u);
    CHECK(!sink.full());
}

TEST(diagnostic_default_limit_100) {
    DiagnosticSink sink;
    SourceSpan span{0, 0, 1};
    for (int i = 0; i < 150; ++i)
        sink.error(DiagnosticCode::InvalidUtf8, span, "x");
    CHECK_EQ(sink.diagnostics().size(), 101u);
}
