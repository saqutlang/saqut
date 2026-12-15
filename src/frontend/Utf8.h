// Katı UTF-8 doğrulama: aşırı uzun kodlama, vekil (surrogate) ve U+10FFFF üstü geçersizdir.
// SourceFile yükleme ve Lexer ortak kullanır (issue #311 adım 1).
#pragma once

#include <cstddef>
#include <string_view>

namespace saqut::frontend {

// `position`'daki geçerli UTF-8 karakterin bayt uzunluğu (1..4); geçersizse 0.
size_t utf8SequenceLength(std::string_view text, size_t position);

} // namespace saqut::frontend
