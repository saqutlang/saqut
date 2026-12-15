// SourceFile: ad, UTF-8 metin ve satır tablosu. Satır/sütun gerektiğinde ikili aramayla hesaplanır;
// 1 tabanlı, sütun bayt sayısıyla (LSP'nin UTF-16 sütunu kendi katmanında dönüştürülür).
// CRLF, LF ve tek başına CR satır sonudur. Issue #311 adım 1.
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
    // `text` BOM'suz olmalı ve satır tablosu hemen kurulur. Ham baytlar için `load` kullan.
    SourceFile(std::string name, std::string text, uint32_t id = 0);

    // BOM'u atar; geçersiz UTF-8 ve NUL baytı için tanı üretir, yükleme yine de tamamlanır.
    static SourceFile load(std::string name, std::string_view bytes, DiagnosticSink &sink,
                           uint32_t id = 0);

    const std::string &name() const { return name_; }
    std::string_view text() const { return text_; }
    uint32_t id() const { return id_; }
    size_t size() const { return text_.size(); }

    size_t lineCount() const { return lineStarts_.size(); }
    // 1 tabanlı satırın başlangıç bayt konumu.
    size_t lineStart(size_t line) const { return lineStarts_[line - 1]; }
    // Satırın metni, satır sonu karakterleri olmadan.
    std::string_view lineText(size_t line) const;
    // `offset` 0..size() (EOF konumu dahil) olmalı.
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
