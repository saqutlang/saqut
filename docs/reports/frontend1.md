# frontend1 raporu

Girdi: `docs/reports/frontend0.md`. Sıra: Adım 1 → 6; her adım sonunda normal + ASan test paketi ve `scripts/fe0_mutation.sh`.

## 1. Her adımda ne yapıldı, test sayıları (normal + ASan, ikisi de aynı)

| Adım | Yapılan | Test sonucu (lir / hir / sqt / debug) |
|---|---|---|
| 0 (taban) | frontend0 sonrası durum doğrulandı | 15 / 193 / 91 / 81 geçti (normal ve ASan); mutasyon 12/12 yakalandı |
| 1 | `docs/heavyir-ownership.md`: her komut için tablo satırı (borrow/move/consume, sonuç +1/ödünç/değer), 12 RC kuralı (kural, gerekçe, ihlalde ne olur, yakalayan mutasyon), "null'la" kuralının kaldırılma notu. `heavyir-lowering.md` metinleri silinmedi, bağlantı eklendi. `hir::OP_COUNT` + değişmezlik testi (`saqut test` → "sahiplik tablosu her komutu kapsar"). **Kanıt:** `string_get` satırı silinince `[FAIL] ... tabloda satırı olmayan komutlar: string_get`; geri konunca geçti. | 15 / 194 / 91 / 81 |
| 2 | `var T $x = uninit` + `init T $x, v` (HIR.h/.cpp, Parser, Printer, Lower). Verifier'da CFG üzerinde ileri **kesin atama analizi** (U/I/M; init yalnızca U; okuma/atama/retain/release/field_set yalnızca I; ret'te M hata; M'de hata mesajı yolu söyler: `'else' dalında başlatılmamış`). uninit yalnızca obj/string/array ve referans alanlı struct için (ilkelde verifier hatası). Lowering: alloca'ya yazılmaz, `init` = store; yalnızca `--debug` modunda alloca sıfırlanır. Pozitif: `tests/hir/uninit_branch.hir` (if/else iki dalda init, döngüden önce init + döngüde atama), `uninit_struct.hir` (struct ile init), `uninit_none.hir`. Negatif (`tests/neg-hir/`, her biri ayrı, konumla): `uninit_oku_once`, `uninit_iki_init`, `uninit_belki_oku`, `uninit_belki_atama`, `uninit_belki_ret`, `uninit_ilkel`, `uninit_dongu_init`. Sahiplik tablosuna `init` satırı. | 15 / 228 / 91 / 87 |
| 3 | `array_new_zero T n` (HIR/Parser/Printer/Lower/verifier; tablolara satır). Verifier: yalnızca `T->zeroable()` (sayı/bool, ilkel alanlı struct, `opt<T>`); obj/string/array veya referans alanlı struct → hata. Lowering: n<0 → konumlu panic (kod 7), `umul.ov(n, sizeof T)` taşması → konumlu panic, sonra `rt_array_new_zero` (**calloc**, döngü yok; n=0 → veri bloğu yok). Testler: `tests/hir/array_zero.hir` (int, struct, opt<Node>, n=0), `panic_array_zero.hir` (n=-1), `panic_array_zero_big.hir` (taşma), neg: `array_zero_node`, `array_zero_refstruct`, `array_zero_uzunluk`. Sızıntı sayacı 0, ASan temiz. | 15 / 254 / 91 / 93 |
| 4 | frontend0: null olamayan referans yerel `uninit`+`init`; `new T[n]` → `array_new_zero` (push döngüsü gitti); `new Node[n]` derleme hatası **tam metinle** (`null olamayan 'Node' tipinde n elemanlı dizi oluşturulamaz; 'Node?[n]' veya boş dizi + push kullanın`); `tests/sqt-neg/arr_ref_size_msg.sqt`, `arr_str_size_msg.sqt`; `tests/sqt/late_init.sqt`. Beş hedef programın çıktısı değişmedi. Mutasyon 12/12. **Önemli sınır: bkz. §3 karar 1 ve §4 soru 1.** | 15 / 254 / 100 / 93 |
| 5 | `src/heavyir/RcOpt.{h,cpp}`: kural A (bitişik çift), kural B (güvenli aralık), yalnızca aynı blok; -O1+; `--no-rc-opt`; `--emit-hir=after-rcopt` (sayaç yorum satırı). `tests/rcopt/*.hir` (A, B, iç içe + 6 negatif: call, field_set, başka release, $değişken yazımı, farklı değer, bloklar arası) + -O0 ve `--no-rc-opt`'ta çalışmama testleri. Eşdeğerlik testi koşucuya otomatik eklendi: `tests/hir` ve `tests/sqt` içindeki her program rc-opt açık/kapalı → aynı stdout, aynı çıkış kodu (3=sızıntı), panic'te aynı stderr. 5 yeni mutasyon (`SAQUT_RCOPT_MUTATE=1..5`), `scripts/fe0_mutation.sh`'e ve `saqut hirtest` komutuna bağlandı; hepsi yakalandı. | 15 / 331 / 140 / 93 |
| 6 | `PARKING.md` (Builder, AOT ASan, rc-opt blok/fonksiyon ötesi), `docs/reports/open-questions.md` (6 soru). | değişiklik yok |

Mutasyon taraması (son durum): frontend0 MUT 1–12 hepsi yakalandı (başarısız test sayıları 1,2,2,4,6,14,7,2,12,2,5,6); rc-opt RCOPT-MUT 1–5 hepsi yakalandı (1,1,1,1,2 başarısız; baz 0). Normal ve ASan: "tüm testler geçti".

Değiştirmek zorunda kaldığım mevcut test: `tests/neg-hir/var_init_sahipsiz.hir` — beklenen hata metni `+1 sahipli sonuç dönmeli (obj_new, array_new, struct_new, ...)` listesine `array_new_zero` eklendi (yeni komut +1 sahipli başlangıç komutu; mesaj listeyi saymak zorunda). `var_baslangicsiz.hir` değişmedi: hata mesajı yalnızca sonuna ipucu aldı. Başka test silinmedi/gevşetilmedi.

## 2. Adım 4 ve Adım 5 tabloları

### Adım 4: HeavyIR komut sayıları (statik, `scripts/fe1_hir_stats.py`, `--emit-hir`), değişiklikten ÖNCE

| program | opt_unwrap | opt_is | retain | release |
|---|---|---|---|---|
| fib | 0 | 0 | 0 | 5 |
| sort | 19 | 0 | 5 | 16 |
| list | 6 | 3 | 7 | 15 |
| calc | 6 | 0 | 2 | 12 |
| words | 0 | 0 | 2 | 18 |
| rc_strings | 44 | 0 | 13 | 56 |
| rc_values | 41 | 4 | 9 | 49 |
| rc_flow | 29 | 4 | 17 | 72 |
| rc_more | 20 | 3 | 8 | 45 |
| **toplam** | 165 | 14 | 63 | 288 |

### Adım 4: SONRA (uninit+init, array_new_zero)

| program | opt_unwrap | opt_is | retain | release |
|---|---|---|---|---|
| fib | 0 | 0 | 0 | 5 |
| sort | 1 | 0 | 5 | 16 |
| list | 5 | 3 | 7 | 15 |
| calc | 0 | 0 | 2 | 12 |
| words | 0 | 0 | 2 | 18 |
| rc_strings | 4 | 0 | 13 | 56 |
| rc_values | 6 | 4 | 9 | 49 |
| rc_flow | 16 | 4 | 17 | 72 |
| rc_more | 3 | 3 | 8 | 45 |
| **toplam** | 35 | 14 | 63 | 288 |

`opt_unwrap` 165 → 35 (−%79); retain/release değişmedi (63/288): referans yerellerin tipi `opt<T>` → `T` oldu, sahiplik kuralları aynı. Hâlâ kalan `opt_unwrap`'lar iç kapsamdaki yereller (döngü/if gövdesi) ve `T?` için yazılan daraltmalar; `opt_is` aynı (14, hepsi kaynaktaki `!= null`). Programda `uninit` bildirim sayıları: sort 2, list 1, calc 2, rc_strings 13, rc_values 5, rc_flow 11, rc_more 3, fib/words 0.

### Adım 5: rc-opt ÖNCESİ ve SONRASI (`--emit-hir` vs `--emit-hir=after-rcopt`; statik retain/release)

ÖNCE:

| program | opt_unwrap | opt_is | retain | release |
|---|---|---|---|---|
| fib | 0 | 0 | 0 | 5 |
| sort | 1 | 0 | 5 | 16 |
| list | 5 | 3 | 7 | 15 |
| calc | 0 | 0 | 2 | 12 |
| words | 0 | 0 | 2 | 18 |
| rc_strings | 4 | 0 | 13 | 56 |
| rc_values | 6 | 4 | 9 | 49 |
| rc_flow | 16 | 4 | 17 | 72 |
| rc_more | 3 | 3 | 8 | 45 |
| **toplam** | 35 | 14 | 63 | 288 |

SONRA:

| program | opt_unwrap | opt_is | retain | release |
|---|---|---|---|---|
| fib | 0 | 0 | 0 | 5 |
| sort | 1 | 0 | 5 | 16 |
| list | 5 | 3 | 6 | 14 |
| calc | 0 | 0 | 0 | 10 |
| words | 0 | 0 | 2 | 18 |
| rc_strings | 4 | 0 | 8 | 51 |
| rc_values | 6 | 4 | 9 | 49 |
| rc_flow | 16 | 4 | 14 | 69 |
| rc_more | 3 | 3 | 8 | 45 |
| **toplam** | 35 | 14 | 52 | 277 |

Silinen çift: list 1, calc 2, rc_strings 5, rc_flow 3 (hepsi kural A); kural B bu programlarda hiç tetiklenmedi (11 çift toplam; `tests/sqt` eşdeğerlik koşusunda 12 çift görünür çünkü late_init de var). sort, fib, words, rc_values, rc_more'da 0.

### Adım 5: sort süresi (5000 eleman kabarcık, `bench/sort5000.sqt` ve elle yazılmış `bench/sort5000.hir`, JIT -O3, "çalıştır" süresi, 5 ölçümün ortalaması, `scripts/fe1_bench.sh`; iki bağımsız koşu)

| | koşu 1 | koşu 2 |
|---|---|---|
| frontend0, rc-opt açık | 43,4 ms | 44,0 ms |
| frontend0, rc-opt kapalı | 43,7 ms | 43,9 ms |
| elle yazılmış HeavyIR | 22,7 ms | 22,3 ms |

**rc-opt sort'taki farkı kapatmadı** (≈ +95%; frontend0 raporundaki ≈ +60% ölçümün bench dosyaları saklanmamıştı, bu turdaki `bench/sort5000.*` iki sürümü aynı algoritma ve aynı veriyle karşılaştırıyor, yani iki sayı doğrudan kıyaslanamaz). Neden: takas `retain a[j]`; `array_set`; `release`; `retain $t`; `array_set`; `release` biçiminde ve her çift arasında `array_set` ya da başka bir `release` var; istenen kurallar bunları bilerek silmiyor. Beklenen bir sonuç (kurallar tutucu), ama hedef ("fark mümkün olduğunca kapansın") bu kurallarla gerçekleşmiyor: bkz. §4 soru 2.

## 3. Verdiğim küçük kararlar (belirtilmemişti; katı olanı seçtim)

1. **`uninit`+`init` yalnızca fonksiyon gövdesinin en dış kapsamındaki yerellerde.** Verifier `release`'i durum değiştirmeyen işlem sayıyor (prompt: ret'te I ise release etmek frontend'in işi, verifier denetlemez) ve `init` yalnızca U'da geçerli. Sonuç: iç kapsamlarda bildirilen yerel ya (a) döngüde ikinci turda M → `init` hatası, ya (b) bir `if` içinde bildirilip dal birleşince M kalır ve sonraki `ret` hatası verir. Bu yüzden iç kapsam yerelleri `opt<T>` slotunda kaldı (pool ile yeniden kullanım); dış kapsam yerelleri `uninit`'e geçti. Bu bir **sözleşme değişikliği olmadan** çözülebilir en geniş kapsam; genişletmek `release`'in U'ya döndürmesi gibi bir sözleşme/komut değişikliği ister: §4 soru 1.
2. `array_new_zero` söz diziminde virgül yok (`array_new_zero T %n`, `array_new T 4` ile aynı); prompt'taki `array_new_zero T, %n` yazımı örnek sayıldı.
3. `array_new_zero`'nun hem n<0 hem boyut taşması **inline** (konumlu) denetlenir, panic kodu ikisi için 7 ("geçersiz dizi kapasitesi"); runtime ikinci kez savunmacı denetler (konumsuz).
4. `uninit` izni: `isRef()` veya referans içeren struct; `opt<T>` ve fn'e izin yok (opt zaten `null` ile başlar).
5. Kesin atama analizi: `init` ve ret kuralları prompt'taki gibi; ek olarak başka bir `$değişkenin` başlangıç komutunda `uninit $x` okunursa hata (başlangıçlar giriş noktasında çalışır, x henüz U).
6. `new T[0]` (literal 0) her eleman tipi için izinli kaldı (`array_new`); yalnızca n ≠ 0 literal olmayanlarda null olamayan eleman reddedilir (mevcut frontend0 davranışı + mesaj metni).
7. rc-opt B kuralında "aritmetik" = `add/sub/mul/div/rem/neg` ve `*_wrap`; `and/or/xor/not/shl/shr`, `conv`, `select` listede olmadığı için **engelleyici** (tutucu). `x` bir `$değişkense` ve aradaki komutun `dest`'i x ise engelleyici (prompt `copy`'yi güvenli sayıp "$değişkene atama"yı yasaklıyor; `copy` her zaman `$x = copy`olduğundan bunu "x'e atama yasak, başka değişkene serbest" diye yorumladım).
8. `--emit-hir` değişmedi (rc-opt öncesi); rc-opt sonrası ayrı biçim `--emit-hir=after-rcopt` ve ilk satırda `; rc-opt: ...` sayacı. rc-opt'u zincirleme uygulayan giriş noktaları: `.sqt`/`.hir` `run` ve `build` (CLI); `runModule`/`buildModule` kütüphane fonksiyonları geçişi kendileri çalıştırmaz (çağıran `applyRcOpt` çağırır), böylece aynı modülle açık/kapalı koşular karşılaştırılabilir.
9. `JitOptions::rcOpt` bayrağı backend başlığına eklendi (CLI taşıyıcısı; backend'in kendisi bunu kullanmaz).
10. Hata mesajı biçimi: M için `'<blok>' dalında başlatılmamış` (blok adı = join'e gelen ve durumu U olan öncül); `başlatılmamış; okuma öncesi 'init T $x, ...' gerekir`.
11. rc-opt mutasyonu için ayrı `saqut hirtest` komutu ve `SAQUT_RCOPT_MUTATE` ortam anahtarı (üretim kodunda `getenv`; `open-questions.md` 5. soru).

## 4. Büyük olduğu için yapmadığım kararlar (soru)

1. **İç kapsam yerelleri için `uninit` kullanılamıyor.** Tüm `if/while/for` gövdesi yereller (ve dal birleşimi) kesin atama analizinde M'e düşüyor. Çözüm adayları (hepsi sözleşme değişikliği): (a) `release $x` uninit değişkeni **U'ya döndürsün** (release = ölüm; kapsam sonu release'i yeniden-init'i mümkün kılar; ama "release; `$x = ...`" desenini bozar, atama için ayrı `reassign` gerekir); (b) açık bir `kill $x`/`uninit $x` komutu; (c) frontend'in iç kapsam yereli için kapsam başına yeni `$değişken` üretmesi (döngü içinde yine init yapılamaz). Öneri: (b), çünkü release semantiğini bozmaz ve kapsam sonunda `release; kill` çifti yeterli. Bu karar olmadan §2'deki `opt_unwrap` düşüşü (165 → 35) tam değil.
2. **rc-opt'un hedefi (sort farkı) bu iki kuralla kapanmıyor.** Takas deseni (`t = a[j]; a[j] = a[j+1]; a[j+1] = t`) için `array_get` + `array_set` arası sahiplik aktarımı gerekli: "get ödünç, set taşır, eski elemanı release" çiftini `array_set`+`release` arasına bakarak eleyen bir kural (veya frontend'de takas/ödünç yerel) ancak blok içi bile olsa bu iki kuralın dışında. Öneri: `retain x; array_set a,i,x; release old` için üçüncü bir kural değerlendirilsin, ya da frontend ödünç yerel (borrow) kavramını öğrensin.
3. **Referans alanlı struct yerelleri frontend0'da hâlâ yok.** HeavyIR artık `uninit`+`init` ile bunu taşıyor (`tests/hir/uninit_struct.hir`), ama frontend0'da "struct alanları referans içeremez" dil kısıtı duruyor; kaldırmak struct kopyası/ataması/geçirilmesi için RC kurallarını genişletir (dil tasarımı kararı). Prompt Adım 4'teki "referans alanlı struct yerelleri artık uninit + init ile yazılabilsin" maddesi bu yüzden frontend tarafında yapılamadı; backend tarafı hazır ve test edilmiş. `open-questions.md` 2. soru.
4. `FE0_MUTATE`/`SAQUT_RCOPT_MUTATE` anahtarları üretim ikilisinde (`open-questions.md` 5).
5. Sort'taki farkın bir kısmı da `opt_unwrap`'tan (1 kaldı) değil `retain opt<Item> $t`/`release` çiftinden; `$t` iç kapsam yereli olduğu için opt slotunda (soru 1 çözülürse bu da `Item` olur, `opt_unwrap` gider).

## Doküman ve dosya özeti
Yeni: `docs/heavyir-ownership.md`, `src/heavyir/RcOpt.{h,cpp}`, `tests/rcopt/*`, `tests/hir/{uninit_*,array_zero,panic_array_zero*}.hir`, `tests/neg-hir/{uninit_*,array_zero_*}.hir`, `tests/sqt/late_init.sqt`, `tests/sqt-neg/arr_*_size_msg.sqt`, `bench/sort5000.{sqt,hir}`, `scripts/fe1_hir_stats.py`, `scripts/fe1_bench.sh`, `docs/reports/open-questions.md`. Güncel: `docs/heavyir-lowering.md` (init/uninit, array_new_zero, rc-opt), `PARKING.md`.

SON DURUM: Adım 1 bitti, sıradaki Adım 2
SON DURUM: Adım 2 bitti, sıradaki Adım 3
SON DURUM: Adım 3 bitti, sıradaki Adım 4
SON DURUM: Adım 4 bitti, sıradaki Adım 5
SON DURUM: Adım 5 bitti, sıradaki Adım 6
SON DURUM: Adım 6 bitti (rapor yazıldı); sıradaki yok
