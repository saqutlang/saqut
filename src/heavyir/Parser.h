// .hir ayrıştırıcısı. "Aptal" parser: yazılanı okur, tip çıkarımı yapmaz.
// Sadece isim çözümler (tip, alan adı -> indeks, fonksiyon, blok, $değişken).
// Anlamsal kontroller verify()'ın işidir.
#pragma once

#include "heavyir/HIR.h"

#include <memory>
#include <string>

namespace saqut::hir {

struct ParseOptions {
    std::string moduleName = "module";
};

// Başarısızsa nullptr; error = "satır:sütun: mesaj"
std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts, std::string &error);

} // namespace saqut::hir
