// HeavyIR RC optimizasyon geçişi (rc-opt). LLVM sayaç işlemlerini sıradan load/store olarak görür ve sahiplik anlamını
// bilmez; bu yüzden retain/release çiftleri HeavyIR'da, anlam hâlâ bilinirken elenir (Swift'in SIL'deki ARC opt'u gibi).
//
// TUTUCU: yalnızca iki kural, yalnızca aynı blok içinde, yalnızca fonksiyon içinde:
//  A) bitişik çift:  retain T x ; release T x                       -> ikisi de silinir
//  B) güvenli aralık: retain T x ; <güvenli komutlar> ; release T x  -> ikisi de silinir
//     güvenli komutlar: aritmetik (add/sub/mul/div/rem/neg + *_wrap), karşılaştırma (eq..ge), field_get, array_get,
//     array_len, string_len, string_get, copy, opt_is. x bir $değişkense aralıkta ona yazan (dest) komut güvenli sayılmaz.
//     Aralıkta call, call_indirect, release (herhangi bir değere), retain, field_set, array_set, array_push, init,
//     terminator veya başka herhangi bir komut varsa çift SİLİNMEZ.
// Bloklar arası ve fonksiyonlar arası optimizasyon YOK. Ayrıntı: docs/heavyir-lowering.md "rc-opt".
#pragma once

#include "heavyir/HIR.h"

namespace saqut::hir {

struct RcOptStats {
    unsigned adjacent = 0; // kural A ile silinen çift sayısı
    unsigned interval = 0; // kural B ile silinen çift sayısı
    unsigned pairs() const { return adjacent + interval; }
};

// Modülü yerinde değiştirir (retain/release komutlarını siler). Modül doğrulanmış olmalı; çıktı da doğrulanır kalır.
RcOptStats rcOpt(Module &m);

} // namespace saqut::hir
