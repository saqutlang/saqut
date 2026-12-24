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

## saQut ile yazılan kütüphaneler (`std/*.sqt`, `examples/`; DECISIONS.md K-149)
1. **Dışarıdan gelen veri panic ettirmez.** Bozuk metin, eksik alan, olmayan dosya `Result` hatasıdır. Panic yalnız kütüphanenin kendi hatasıdır.
2. **Yokluk ile hata ayrıdır.** Olmaması olağansa `opt<T>` (`attribute(ad)`), istenen şeyin olmaması ya da yanlış olması hataysa `Result<T>` (`getInt(ad)`). `-1`, `""`, `0` gibi gizli işaret değeri dönmez; runtime'dan gelen böyle değer ilk saQut fonksiyonunda çevrilir.
3. **Hata yukarı `?` ile gider.** `catch` yalnız bir iş yapıyorsa yazılır: iletiye yer ya da ad eklemek, kaynağı kapatmak, belgede yazan bir varsayılanı vermek. Boş `catch` ve hatayı sessizce varsayılana çeviren `catch` ya da `??` yasaktır. Örnek programda hatayı `main` yakalar ve yazar.
4. **İleti kendi başına anlaşılır:** ne beklendi, ne bulundu, nerede. Metin ayrıştıranlar `line L, column C: expected X, found Y` yazar (satır ve sütun 1'den başlar, sütun harf sayar).
5. **Adlar:** `parseX(text) : Result<X>`, boş değer `newX()`, metne çevirme `toString()`, varlık sorusu `has(ad)`, evet/hayır sorusu `isX()`. Dışa açılan ad en azdır; gerisi `export`'suzdur ve modül adıyla başlar.
6. **Katı başla:** standardın izin vermediği girdi reddedilir, gevşek kip yoktur. İç içelik sınırı 512'dir ve hatadır.
7. **Doğrusal süre ve bellek.** Uzun metin döngüde `+` ile kurulmaz.
8. **Dil izin vermiyorsa dolanma:** tuhaf yardımcı yazmak yerine en küçük dürüst yol seçilir ve eksik raporda yazılır.
9. **Bir std modülü tek dosyadır**, 400 satırı aşsa da: bölününce iç adlar `export` edilir ve kullanıcının tamamlama listesine düşer. Bölümler `// ======== başlık` ile ayrılır.
10. **Yazma tarafı:** kapsayıcının türü yanlışsa (dizi olmayana `push`) panic, dizin aşımı gibi programcı hatasıdır; değerin yazılamaması (UTF-8 değil, NaN, çok derin) `toString()?` hatasıdır (K-151: hata veren `toString` yalnız kütüphanede ve sınıfta olur, dilin kendisininkinde olmaz).

## Yeniden düzenleme kuralı
- Dokunulan dosya bu kurallara getirilir (izci kuralı). Toplu yeniden yazım ayrı issue olarak açılır.
- Davranış değiştiren ve stil değiştiren değişiklik aynı commit'te olmaz.
