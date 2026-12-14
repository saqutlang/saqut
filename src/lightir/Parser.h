// .lir metin formatı ayrıştırıcısı. "Aptal" parser: yazılanı okur, tip çıkarımı yapmaz.
// Format = print(Module) çıktısı; print -> parse -> print aynı metni verir (testte doğrulanıyor).
// Anlamsal kontroller (kapsam, tip uyumu, terminator) verify()'ın işidir.
#pragma once

#include "lightir/IR.h"

#include <memory>
#include <string>

namespace saqut::lir {

struct ParseOptions {
    std::string moduleName = "module";
    // true ise: konumu (@dosya:satır:sütun) verilmemiş her komuta .lir dosyasındaki
    // kendi yeri yazılır ve .lir dosyası tabloya eklenir -> gdb .lir'de adım atar.
    bool lirLinesAsDebug = false;
    std::string filePath; // lirLinesAsDebug için
};

// Başarısızsa nullptr; `error` "satır:sütun: mesaj" biçiminde.
std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts, std::string &error);

} // namespace saqut::lir
