// SourceFile: name, UTF-8 text and line table. Line/column are computed on demand by binary search;
// 1-based, the column counts bytes (the LSP's UTF-16 column is converted in its own layer).
// CRLF, LF and a lone CR are all line endings. Issue #311 step 1.
#pragma once

#include "frontend/SourceSpan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::frontend {

class DiagnosticSink;

struct LineColumn {
    size_t line = 1;
    size_t column = 1;
};

class SourceFile {
  public:
    // `text` must have no BOM; the line table is built immediately. Use `load` for raw bytes.
    SourceFile(std::string name, std::string text, uint32_t id = 0);

    // Drops the BOM; reports invalid UTF-8 and NUL bytes, and loading still completes.
    static SourceFile load(std::string name, std::string_view bytes, DiagnosticSink &sink,
                           uint32_t id = 0);

    const std::string &name() const { return name_; }
    std::string_view text() const { return text_; }
    uint32_t id() const { return id_; }
    size_t size() const { return text_.size(); }

    size_t lineCount() const { return lineStarts_.size(); }
    // Byte offset where the 1-based line starts.
    size_t lineStart(size_t line) const { return lineStarts_[line - 1]; }
    // The text of the line, without line-ending characters.
    std::string_view lineText(size_t line) const;
    // `offset` must be 0..size() (the EOF position included).
    LineColumn lineColumn(size_t offset) const;

    SourceSpan span(size_t begin, size_t end) const { return {id_, begin, end}; }

  private:
    void buildLineTable();

    std::string name_;
    std::string text_;
    uint32_t id_;
    std::vector<size_t> lineStarts_;
};

} // namespace saqut::frontend
