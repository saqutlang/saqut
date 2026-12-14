// HeavyIR -> LightIR indirgemesi. Komut komut, yerinde açılım; kontrol akışı
// yeniden yapılandırılmaz. Bir HeavyIR komutundan çıkan tüm LightIR komutları
// onun kaynak konumunu miras alır. Tablo: docs/heavyir-lowering.md
#pragma once

#include "heavyir/HIR.h"
#include "lightir/IR.h"

#include <memory>
#include <string>

namespace saqut::hir {

struct LowerOptions {
    // Debug bilgisi: kaynak konumları, DWARF tip modeli, debug etiketleri, .saqut_debug.
    // Kapalıyken LightIR'a hiçbiri gitmez. Tip tanımlayıcıları her durumda üretilir.
    bool debug = false;
};

// Modül doğrulanmış (verify boş) olmalı.
std::unique_ptr<lir::Module> lower(const Module &m, const LowerOptions &opts = {});

} // namespace saqut::hir
