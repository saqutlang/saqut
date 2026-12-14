# HANDOFF — saQut v2 (2026-12-14)

Bu dosya yalnızca önceki oturumda bilinenlerden yazıldı; kod okunmadı, test koşturulmadı. Emin olunmayanlar "doğrulanmadı".

## 1. PROJE
saQut v2: GC'siz, modern referans sayımlı (RC) bir sistem programlama dili için derleyici; amaç dil + parser/derleyici
yazmayı öğrenmek ve çalışır bir zincir kurmak. Yerleşim: Frontend → HeavyIR (.hir, RC açık komut) → LightIR (.lir) → LLVM.
Backend (HeavyIR/LightIR/LLVM/runtime) kalıcıdır. `src/frontend0/` atılacak bir deneme frontend'idir (.sqt, katı C tarzı dil).

## 2. DOSYA HARİTASI
- `src/heavyir/` HIR.h/.cpp (tipler, komutlar, verifier + kesin atama analizi), Parser/Printer (.hir metni), Lower.cpp (HIR→LIR), RcOpt.{h,cpp} (rc-opt geçişi)
- `src/lightir/` LightIR (IR, Builder, Parser, Printer)
- `src/backend/` Lowering.cpp (LIR→LLVM, DWARF, `saqut` ad alanı), Jit.{h,cpp} (JitOptions: optLevel, rcOpt, asan, debugger)
- `src/runtime/` rt.{h,cpp}: rt_new/rt_release_dead/panic/string/array/print/args; libsaqutrt.a
- `src/driver/` HirDriver (run/build/test .hir, `applyRcOpt`), SqtDriver (.sqt CLI + tests/sqt koşucusu), DebugTests (lldb/DWARF)
- `src/frontend0/` Lexer, Parser, Sema, Gen (HIR üretimi + RC yerleştirme), Fe0.h — ATILACAK
- `main.cpp` CLI (run/build/fmt/lower/test/sqttest/hirtest)
- `tests/hir` çalışan .hir programları; `tests/neg-hir` verifier negatifleri; `tests/neg` LIR negatifleri; `tests/rcopt` rc-opt birim testleri; `tests/sqt` çalışan .sqt; `tests/sqt-neg` derleme hatası testleri
- `scripts/fe0_mutation.sh` RC mutasyon taraması (frontend0 MUT 1–12 + rc-opt RCOPT-MUT 1–5); `fe0_rc_stats.py`, `fe1_hir_stats.py` sayı tabloları; `fe1_bench.sh` sort süresi
- `bench/` sort5000.{sqt,hir}, sort_bench.hir
- `docs/heavyir-ownership.md` sahiplik sözleşmesi; `heavyir-lowering.md` indirgeme tablosu + rc-opt + uninit; `heavyir-debug.md` DWARF/debug; `frontend0.md` dil özeti; `reports/` tur raporları (frontend0.md, frontend1.md, open-questions.md)
- `PARKING.md` ertelenen işler; `build/`, `build-asan/` derleme dizinleri (normal ve ASan)

## 3. DEĞİŞMEZLER
- Sahiplik sözleşmesi: [docs/heavyir-ownership.md](heavyir-ownership.md); her HIR komutunun tabloda satırı olmalı (test zorlar).
- 12 RC kuralı (aynı dosya §b); her biri bir mutasyonla yakalanıyor; sızıntı sayacı tek başına use-after-free yakalamaz (ASan + "junk" yeniden kullanım testleri gerekir).
- Her program: doğru çıktı, sızıntı sayacı 0 (aksi halde çıkış 3), ASan temiz, AOT ve JIT.
- Hiçbir testi silme/gevşetme; değişmesi gerekirse nedenini rapora yaz.
- Her adım sonunda normal + ASan tüm paket ve `scripts/fe0_mutation.sh` (tüm mutasyonlar yakalanmalı).
- Null yalnızca `opt<T>`; null olamayan referans asla null; başlatılmamış alan yok (verifier).
- Panic'ler kapatılamaz (taşma, sınır, sıfıra bölme, unwrap, dönüşüm, kaydırma); alan/dizi erişimi çağrısız inline.
- Debug etiketleri semantikten ayrı: silinince davranış aynı (testli). DWARF tipleri `saqut` ad alanında.
- rc-opt yalnızca -O1+, aynı blok, iki tutucu kural; -O0 ve `--no-rc-opt` ile çalışmaz; açık/kapalı çıktı birebir aynı olmalı.
- `uninit` yalnızca referans tipleri/ref alanlı struct; `init` yalnızca KESİN-BAŞLATILMAMIŞ durumda.

## 4. NASIL ÇALIŞTIRILIR
```
cmake --build build            # normal
cmake --build build-asan       # ASan'lı (ayrı yapılandırılmış dizin)
./build/saqut test             # tüm paket (lir, hir, sqt, debug)
./build-asan/saqut test
./build/saqut hirtest          # yalnızca hir + rcopt
./build/saqut sqttest          # yalnızca sqt (SQT_FAST=1: yalnızca JIT)
scripts/fe0_mutation.sh        # ~2 dk; MUT 0..12 ve RCOPT-MUT 0..5
./build/saqut run X.sqt [arg...] [-O0..-O3] [--no-rc-opt] [--emit-hir | --emit-hir=after-rcopt] [--dump-llvm] [--time]
./build/saqut build X.sqt -o çıktı [-g]
./build/saqut run X.hir | fmt X.hir | lower X.hir | build X.hir
python3 scripts/fe1_hir_stats.py [saqut] [--emit-hir|--emit-hir=after-rcopt]
scripts/fe1_bench.sh
```
Not: test paketi 120 sn'yi aşabilir; arka planda koşturun. Mutasyon: `FE0_MUTATE=N`, `SAQUT_RCOPT_MUTATE=N`.

## 5. SON DURUM
frontend1 turunun 6 adımı bitti. Normal ve ASan: LightIR 15, HeavyIR 331, sqt 140, debug 93 geçti; mutasyonların hepsi yakalanıyor.
Eklenenler: ownership belgesi + değişmezlik testi, `uninit`/`init` + kesin atama analizi, `array_new_zero`, frontend0'ın bunlara geçişi, rc-opt.
Ayrıntı: [reports/frontend1.md](reports/frontend1.md). Dizin git deposu değil (doğrulandı: `git rev-parse` hata verdi).

## 6. AÇIK SORUNLAR
a) `uninit` yalnızca fonksiyon gövdesinin en dış kapsamında; döngü/if içi yereller BELKİ'ye düşüp `opt<T>`'de kaldı (`release` durum değiştirmiyor). Öneri: `kill $x` komutu (sözleşme değişikliği).
b) rc-opt sort farkını kapatmadı: açık ~43,7 ms, kapalı ~43,8 ms, elle HeavyIR ~22,5 ms. Takas RC çiftlerinin arasında `array_set` ve başka `release` var. Üçüncü kural veya frontend'de ödünç yerel gerekir.
c) frontend0'da "struct alanı referans içeremez" kısıtı sürüyor (HeavyIR tarafı hazır: tests/hir/uninit_struct.hir).
d) [reports/open-questions.md](reports/open-questions.md):
 1. HIR için ortak Builder açılsın mı (öneri: evet, kalıcı frontend öncesi).
 2. Kalıcı dilde struct alanları referans içerebilsin mi (önce dil tasarımı kararı).
 3. ownership belgesi ayrı yazılsın mı (Adım 1'de yazıldı; onay bekliyor).
 4. AOT için ASan (libsaqutrt ASan'lı + AOT nesnesine asan; kalıcı frontend sonrası olabilir).
 5. Mutasyon taraması CI'a taşınsın mı (öneri: evet, anahtarlar derleme zamanı bayrağıyla).
 6. Parametreler değişmez mi kalsın (öneri: evet).
e) PARKING.md:
 - lld'yi derleyip saqut'a gömmek (GNU ld / `-Wl,-O0` çözümünü kaldırmak için).
 - lldb Python biçimlendirici betiği (dizi elemanları `frame variable`'da).
 - HeavyIR için resmi Builder API'si (kalıcı frontend'den önce).
 - AOT çıktısının ASan ile derlenebilmesi.
 - rc-opt'un bloklar arası ve fonksiyonlar arası sürümü.

## 7. VERİLMİŞ KARARLAR (yeniden açma)
- RC optimizasyonu HeavyIR'da yapılır, LLVM'de değil: LLVM sayacı sıradan load/store görür, sahiplik anlamını bilmez.
- rc-opt bloklar arası/fonksiyonlar arası şimdilik yok: tutucu başlandı; sonrası PARKING'de.
- frontend0 atılacak; kalıcı frontend'den önce Builder yapılacak.
- RC açık komuttur, backend örtük retain/release eklemez: maliyet IR'da görünsün.
- Sahiplik: parametre ödünç, `field_get/array_get/opt_unwrap` ödünç, `obj_new/field_set/array_set/array_push/opt_some` taşır, eski değeri bırakmak frontend'in işi.
- "Release sonrası slotu null'la" kuralı kaldırıldı: bayat slot hiç bırakılmıyor (gereksiz store).
- `opt<T>` yalnızca kaynakta `T?` yazılmışsa; null olamayan referans yerel `uninit`+`init`.
- `new T[n]` yalnızca sıfırın geçerli olduğu tiplerde (sayı/bool/byte/struct/T?); `new T[0]` her tipte; null olamayan ref için derleme hatası.
- Döngüsel referanslar sızar, `weak<T>` kapsam dışı; RC atomik değil (isolate'e yerel).
- DWARF tipleri `saqut` ad alanı altında; ön ek/ayrılmış ad listesi yok.
- Dil Türkçe konuşulur; hata biçimi `dosya:satır:sütun: mesaj`.

## 8. ÇALIŞMA TARZI
- Adımlar sırayla; bir adımın kabul kriterleri tamam olmadan sonrakine geçme.
- Test atlama, geçici stub, "şimdilik" kısayolu yok.
- Prompt'ta yazmayan küçük kararda katı olanı seç ve raporda listele; büyük kararda (yeni komut/tip/sözleşme değişikliği) yapma, soru olarak yaz.
- Her adım sonunda `docs/reports/<tur>.md` sonuna tek satır: `SON DURUM: Adım N bitti, sıradaki Adım N+1`; oturum başında o dosya varsa önce onu oku.
- Her adım sonunda normal + ASan paket ve mutasyon betiği.
- Uydurma yok: doğrulanmayanı "doğrulanmadı" diye işaretle. Sorular en sonda toplanır.
