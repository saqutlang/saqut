# saQut v2 Kod Stili (ajanlar için zorunlu)

Amaç: okunaklılık. Kısaltma yok, küçük dosyalar, tek sorumluluk.

## İsimlendirme
- Fonksiyon, tip, opcode, dosya isimleri **tam kelime**: `lowerRetainInstruction`, `HeavyIrVerifier`, `call_runtime`.
  Yasak: `lwr`, `hir`, `rt`, `inst`, `ctx`, `fn`, `tmp` gibi kısaltmalar (fonksiyon/tip/dosya/opcode adlarında).
- Yerel değişkenler serbest (`i`, `it`, `block` olabilir).
- Yerleşik kısaltmalar istisna: `LLVM`, `IR`, `SSA`, `RC`, `DWARF`, `FFI`, `UTF8`.
- HIR opcode'ları: `call_intrinsic`, `call_runtime`, `call_foreign` (callrt/callc değil).
- C++: tipler `PascalCase`, fonksiyon/metot `camelCase`, sabitler `kPascalCase`, dosyalar `PascalCase.cpp/.h`.
  HIR/LIR opcode'ları ve runtime sembolleri `snake_case` (`saqut_runtime_string_concat`).

## Dosya ve fonksiyon boyutu
- Bir dosya tek kavram. Hedef ≤ 400 satır; aşarsa böl. Bol dosya sorun değil.
- Fonksiyon hedefi ≤ 60 satır. Büyük `switch` opcode başına ayrı fonksiyona dağıtılır.
- Bir dizin bir katman: `src/heavyir/`, `src/lightir/`, `src/backend/`, `src/runtime/`.

## Biçim
- `clang-format` (repo kökünde `.clang-format`, LLVM tabanlı, 4 boşluk, 100 sütun). Commit öncesi zorunlu.
- `clang-tidy` readability kontrolleri CI'da.

## Dil
- Kodda kullanıcıya görünen tüm metinler (runtime panic, derleyici tanıları, CLI çıktısı) ve tüm kod yorumları İngilizce yazılır. Sohbet ve issue açıklamaları Türkçe olabilir; `docs/` Türkçe kalabilir.
- Hata mesajı biçimi: `<konum>: <mesaj>`; "expected X, found 'Y'", "undefined <tür> 'ad'", "<ad> defined twice" gibi kalıplar kullanılır.

## Yorumlar
- Her dosyanın başında 2–5 satır: ne yapar, hangi belgeye bağlı (ör. `docs/heavyir-ownership.md`).
- "Ne" değil "neden" yorumu. Kapanmış karara dayanan kod karar numarasını anar (`// DECISIONS.md K-13`).

## Yeniden düzenleme kuralı
- Dokunulan dosya bu kurallara getirilir (izci kuralı). Toplu yeniden yazım ayrı issue olarak açılır.
- Davranış değiştiren ve stil değiştiren değişiklik aynı commit'te olmaz.
