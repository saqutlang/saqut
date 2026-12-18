# saQut v2: plan

> Planlar, durum ve açık soruların **tek doğruluk kaynağı** bu dosyadır. Kararlar `DECISIONS.md`'de (K-n, L-x.y).
> Kaynaklar (2026-12-18): v2 issue'ları #306–#333, eski `docs/open-questions.md`, `PARKING.md`, `CONFLICTS.md`,
> `INCONSISTENCIES.md` (silindi, git geçmişinde), git geçmişi (`v2` = `ecdf44b`).
> İşaret: **SORU** = karar bekliyor. Karar verilince madde buradan silinir, karar `DECISIONS.md`'ye yazılır.

## 1. Durum (2026-12-18)

**Backend (bitti):** LightIR, HeavyIR (verifier, parser/printer, indirgeme, Builder API #310), TypeDesc v2, iteratif drop,
rc-opt (blok içi), DWARF (JIT + AOT), lldb testleri, yığın referansları (`stackref`, `bound`), fonksiyon tabloları
(`fntable`, `anyobj`, `call_table`). Deney: runtime bitcode inline (`SAQUT_RUNTIME_BITCODE`, varsayılan kapalı).

**Kalıcı frontend (kod var):** lexer + Pratt ayrıştırıcı + hata toleranslı tanılama (#311), fonksiyon/değişken/aritmetik (#312),
parametreye atama + gölgeleme + `as` kipleri (#332), diziler + `length`/`push`/`T.create`/for-each (#333 kodu, 93a626e),
struct (#315 adım 1–2, 7dbf42e), `opt<T>`, değerli `if`/döngü + `yield`, geç başlatma, `Result`/`?`/`catch`, aşırı yükleme,
switch + enum, modüller (kısmi), değişken sayıda parametre, lambda, class + interface, generics. Pseudo 01–14 geçiyor
(13'teki `Stack.pop()` hariç).

**Son yerel sayılar (yalnız normal derleme):** HIR 387/387, sqt 537/537 (111 program), frontend 206/206 (fuzz 46 500 varyant,
0 ihlal), debug 100/100, Builder 159/159, LIR 15/15. Derleyici mutasyonları 67–95 ve frontend 63–66 tek tek yakalandı.
**Tam mutasyon taraması, ASan ve fuzz bu tur için henüz koşulmadı.**

**Kapalı v2 issue'ları:** #307, #308, #310, #311, #312, #328, #329, #331, #332. #319 (weak) silindi.

## 2. Sıradaki iş

1. **#309 kapanışı:** normal + ASan tüm takım; mutasyon taramaları (`compiler_mutation.sh` 0–95, `frontend_mutation.sh` 0–66,
   `builder_mutation.sh`, `rcopt_mutation.sh`; ASan listesi `12|40|41|42|49|54|58|59`, mutasyon 90'a dikkat); fuzz satırı
   (normal + ASan); rapor yorumu; #306 güncellemesi.
2. **Raporlar kendi issue'larına (K-67):** #333 (diziler, 93a626e) ve #315 (struct adım 1–2, 7dbf42e) kodu #309 koşusunda girdi;
   taramalardan sonra her birinin raporu kendi issue'suna yazılır. #313'ün yapılan kısmı da #313'e raporlanır.
3. **#306 panosunu güncelle:** "Şu an" bölümü #332'de kalmış; #308 "kapatılmadı" diyor ama kapalı; "Enum issue açılmadı" ama enum yapıldı.
4. **Sözdizimi tamamlanınca callhost sistemi (K-68):** yerleşik üyelerin kalanı (L-10.3: `pop`, `split`, `join`, `map`,
   `toString`...; `pseudo/callhost/`) ve #320 host sınırı.

## 3. Yol haritası

### Aşama 1: kalıcı frontend (kalanlar)
- [ ] #315 adım 3: `copy` (derin kopya, tip başına kopya fonksiyonu); bugün `move`/`copy` argümanı "not supported yet". Alan için RC kural 1/2/4/10 mutasyonları.
- [ ] #313 modüller, kalan kısım: üst seviye kod (bugün "not supported yet"), modül düzeyinde `let` ve `export let`, literal olmayan `const`, global başlatıcı döngüsü hatası. Önce S5a–S5e kararları.
- [ ] `conv_wrap` backend komutu (K-58), sonra frontend `as<wrap>` onu kullanır.
- [ ] Callhost: yerleşik üyelerin kalanı (L-10.3; `pseudo/callhost/`), sözdizimi işleri bitince (K-68).
- [ ] #314 Escape analizi.
- [ ] #316 Basit LSP: tanılama + tanıma git.
- [ ] #325 `saqut tokens/ast/ir` + uyarılar (`--dump-hir`, `sqttest` burada gözden geçirilir).
- [ ] #326 `saqut docs`.

### Aşama 2: backend performansı (thread'siz), ölçüm `bench/sort5000.*`
- [ ] #317 Borrow parametre varsayılanı. (SORU S10)
- [ ] #318 Perceus tarzı yeniden kullanım (#317'ye bağlı).
- [ ] rc-opt bloklar/fonksiyonlar arası (PARKING P3, #317/#318 sonrası değerlendirilir).

### Aşama 3: gelişmiş
- [ ] #320 Host sınırı: `call_intrinsic`/`call_runtime`/`call_foreign`, `native fn`, `native class` (dolaylı çağrı zaten `call_table`, K-42; #320 kapsamından çıkarıldı). Callhost işiyle birlikte öne çekilebilir (K-68).
- [ ] #321 Green thread zamanlayıcı + safepoint.
- [ ] #322 Thread'ler arası move/copy/share/mutex: backend veri paylaşım planı (K-66); 2.0 frontend'i sözdizimini uygulamaz.
- [ ] #323 DAP.
- [ ] #327 MCP sunucusu (düşük öncelik).
- [ ] #324 Tek ikili + AOT (aşama sonu).

### Sürüm sonrası
- 2.0.2: #330 dönüş tipiyle aşırı yükleme (bugün hata, L-4.6).
- 2.7: fonksiyonların veri olarak saklanması (L-5.7).

### PARKING (ertelenen, takvimsiz)
- P2 AOT çıktısı ASan ile (kalıcı frontend sonrası önerildi; SORU S12).
- P3 rc-opt bloklar ve fonksiyonlar arası.
- P4 lld'yi gömmek (K-55 ile artık plan dahilinde; #324'te ele alınır).
- P5 lldb Python biçimlendirici (`saqut dap` ile).
- P6 Unsafe (engelsiz) thread'ler arası paylaşım.
- P7 `collect_cycles()` (RC döngüsü kararına bağlı, S2).
- P8 Paket/manifest ayrıntısı (K-21).
- P9 `HIR.h` / `namespace hir` adlarının STYLE'a göre yeniden adlandırılması.
- Dil: `Ref<T>`, toplu `new { }`/`export { }`, sınıf dışı metot, `===`, string içine değer gömme, `decimal`, grafem düzeyi string (`graphemes()`).
- Not: lisansı MIT'e çevirmek düşünülüyor (karar değil); README sonra düzeltilecek.

## 4. Açık sorular

### Şimdi karar gerekenler (frontend bitmeden)
- **S5 SORU — #313 modüllerin kalanı.** Frontend bu kararlarla kapanır:
  - **S5a** Üst seviye kod: giriş dosyasındaki serbest komutlar gizli bir `main` gövdesine mi iner? `return` ve çıkış kodu nasıl (ör. `return 3;` serbest mi)?
  - **S5b** Modül düzeyinde `let` (değiştirilebilir global) olsun mu? Olursa başka modül `export let`'e yazabilir mi, yoksa yalnız okur mu?
  - **S5c** Literal olmayan global başlatıcı (`const table : int[] = build();`) serbest mi? Serbestse başlatma sırası: bağımlılık sırası (K-46) ve döngü derleme hatası; fonksiyon gövdesi üzerinden dolaylı bağımlılık da sayılır mı?
  - **S5d** Global başlatıcı panic verirse program başlamadan mı biter (`main` hiç koşmaz)?
  - **S5e** Kütüphane modülü (giriş olmayan) yan etkili başlatıcı içerebilir mi (`let x : int = log("a");`), yoksa yalnız saf ifadeler mi?

### Sonra karar verilecek
- **S2 SORU — RC döngüleri.** Alanlar `opt` üzerinden kendine/birbirine referans verebiliyor; döngü bugün sızıyor. `weak` kararı ve #319 silindi (2026-12-18), konu kararsız. Seçenekler: `weak T`, döngü toplayıcı (`collect_cycles()`), sahiplik kısıtı, belgelenmiş sızıntı. **Frontend ve callhost bittikten sonra** konuşulacak.

### Süreç
- **S9 SORU** #309 "ajana verilmeyecek, belge issue'su" olarak açılmıştı; spesifikasyon artık `DECISIONS.md`. #309'a yalnız kendi koşusunun (lambda, class, generics, enum, modül, variadic...) raporu yazılıp kapatılsın mı?
- **S13 SORU** CI kaldırılması düşünülüyor (GitHub'da LLVM 45 dk+). Karar verilene kadar CI'daki mutasyon 12 açığı (ASan+mutasyon ikilisi yok, betik "CRASHED"i yakalandı sayıyor) askıda.
- **S14 SORU** Eski tutarsızlık listesinden kalanlar (küçük, ajan düzeltebilir): `build-asan-mutation/` `.gitignore`'da yok; #315 yorumundaki boş mutasyon numaraları bayat; dizi sabiti tanısının ipucu hâlâ `new` öneriyor olabilir (kontrol edilecek); #309 tur 1–2 örnekleri eski yazımda. Ayrı küçük bir temizlik işi açılsın mı?

### Backend / HeavyIR
- **S10 SORU** #317 "borrow parametre varsayılanı": frontend'de parametre zaten ödünç (L-4.3). #317'nin kalan kapsamı tam olarak ne (HIR çağrı sözleşmesi, rc-opt)?
- **S15 SORU (eski Q1)** İç kapsam yerelleri için `uninit`: (a) `release $x` U'ya döndürsün, (b) yeni `kill $x`, (c) kapsam başına yeni `$değişken`. Ajan önerisi (b). Kalıcı frontend bugün yuvayı bildirimde sıfırlayarak çözüyor (1132b6c); soru hâlâ açık mı?
- **S16 SORU (eski Q10)** `heavyir-ownership.md` ayrı belge kalsın mı (K-9 zaten öyle diyor; yalnız onay).
- **S17 SORU (C13)** `native fn ... = rt "..."` içindeki `rt` STYLE'ın kısaltma yasağına girer mi?
- Ölçülmemiş maliyetler (iddia değil, not): interface çağrısında doğrusal arama, yapıcıda fazladan retain, lambda kopyaları, `wrap`'in 6–10 komutu.

### Dil
- **S18 SORU** `copy` değer ifadesi olarak da serbest olsun mu (`let q : Point = copy p;`)? Öneri: evet, tek biçim `copy <ifade>`. `copy 5` hata mı?
- **S19 SORU** `main(args : string[])` hangi işte gelecek? Bugün derleyici parametreli `main`'i reddediyor.
- **S20 SORU** `longint` adı (dilde `long`); değişecek mi?
- **S21 SORU** Generics: generic interface, generic metot, kullanıcı interface'inin kısıt olması, açık `f<int>()`, generic overload/variadic/main, generic class'ta kalıtım/interface/virtual. Bugün hepsi hata (katı seçim).
- **S22 SORU** Class: tek yapıcı, metot aşırı yüklemesi yok (L-4.5 genel aşırı yüklemeye izin verirken), private virtual hata, override erişimi korur, downcast ve class `==` yok, lambda içinde `this` yok. Hepsi katı seçim; onay?
- **S23 SORU** Lambda: variadic yok, atanmamış geç `let`'i yakalamak hata, yakalanan parametreye sahipli kopya. Onay?
- **S24 SORU** Modül: kütüphane `main`'i sıradan fonksiyon; mutlak import yolu hata; dosya okunamazsa tip denetimi koşmaz; yeniden dışa verme yok. Onay?
- **S25 SORU** Yayma (`...arr`) çağrının tek argümanı; yayılan dizi kopyalanmaz. Onay?
- **S26 SORU** Uyarı listesi (#325, #309): ölü kod, etkisiz döngü, kullanılmayan değişken, gölgeleme; hangileri?
- **S27 SORU** Comparable bugün yalnız sayı (`<` string'de yok). String sıralaması gelecek mi?

### Test, araç, dağıtım
- **S12 SORU (eski Q8/C7)** AOT için ASan: ajan önerisi evet, kalıcı frontend sonrası.
- **S28 SORU (eski Q9)** Mutasyon anahtarları üretim ikilisinden çıksın mı (`-DSAQUT_MUTATION_TESTS` bugün var; CI kararına bağlı).
- **S29 SORU (eski Q12)** DAP: green thread'ler debugger'da thread olarak nasıl görünecek; taşınmış (move) değişken nasıl gösterilecek?
- **S30 SORU** #324: glibc mi musl mı?
- **S31 SORU** `HIR.cpp`/`Lower.cpp`/`Printer.cpp` clang-format dışı eski stilde; ayrı stil işi açılsın mı?
