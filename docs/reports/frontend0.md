# frontend0 raporu

frontend0 = atılacak mini frontend (`.sqt → HeavyIR → LightIR → LLVM`). Dil/RC özeti: `docs/frontend0.md`.
Kod: `src/frontend0/` (Lexer 163, Parser 353, Sema 641, Gen 923 satır) + `src/driver/SqtDriver.cpp`.
Durum: `saqut test` **normal ve ASan derlemesinde tamamen geçiyor**: LightIR 15/15, HeavyIR 193/193, **sqt 91/91** (27 çalıştırma: 9
program × {JIT -O3, JIT -O0, AOT}, 22 negatif, lldb AOT+JIT), debug 81/81. Programlar: sızıntı sayacı 0 (çıkış kodu 0).
Not: istekte geçen `docs/heavyir-ownership.md` repoda **yok**; sahiplik sözleşmesi `docs/heavyir-lowering.md` ("Sahiplik
sözleşmesi" tablosu) ve `src/heavyir/HIR.h` başlık yorumunda. Onları esas aldım.

## Adım 0
1. **DWARF ad alanı:** tüm saQut tipleri (struct/obj/string/array sarmalayıcıları) `DW_TAG_namespace "saqut"` altında
   (`Lowering.cpp`, `diNs_`); lldb'de `saqut::Rect`. Test tipi `Bounds` → `Rect`'e geri alındı (`panel.hir`, DebugTests,
   docs). lldb testleri beklentisi `(saqut::Rect)`, `(saqut::Panel *)`; 77/77 geçti (şimdi 81). C dil CU'sunda bile lldb ad alanını gösteriyor.
2. `PARKING.md` oluşturuldu (lld gömme, lldb Python biçimlendirici).
3. Normal ve ASan derlemesinde tüm testler geçti (ilk ASan denemesi bir dosyayı derlerken çalıştırdığım için tutarsız
   durumda koştu; yeniden derlenip temiz geçti).

## 1. Backend'de eksik bulunanlar ve yapılan değişiklikler

### Yapılan değişiklikler (hepsi bir hedef programın gereği; mevcut testler geçiyor)
| Değişiklik | Gerekçe |
|---|---|
| **`string_get %s, %i` → u8** (HIR op: HIR.h/.cpp verify, Parser, Printer, Lower; sınır kontrollü inline açılım `uge i,len → panic; gep rt.string,0,3,i; load i8`; `docs/heavyir-lowering.md` satırı; `tests/hir/string_get.hir`, `panic_string_get.hir`) | `calc` ve `words` string'den bayt okumadan yazılamaz. Alternatif (bayt başına runtime çağrısı) sıcak yolda çağrı bırakırdı. |
| Runtime: `rt_print`, `rt_println`, `rt_i64_to_string`, `rt_f64_to_string` (en kısa gidiş-dönüş), `rt_bool_to_string`, `rt_argc`, `rt_arg`, `rt::setProgramArgs` (rt.cpp/rt.h, JIT sembol tablosu) | `print` (satır sonsuz), `toString`, `main(string[] args)` HeavyIR'dan yazılamaz; mevcut `print_str` hep satır sonu basıyordu. |
| AOT köprüsü `main(argc, argv)` → `rt_aot_init(argc, argv)` (HirDriver.cpp) | AOT'de `args` için. |
| `runModule` / `buildModule` (HirDriver) | Frontend'in ürettiği bellek içi modülü dosyaya yazmadan çalıştırmak/derlemek. `hirRun`/`hirBuild` bunlara yönlendi. |
| `main.cpp`: `.sqt` için `run/build`, `--emit-hir`, `--`/konumsal program argümanları, `sqttest` | CLI isteği. |

### Backend'de eksik çıkanlar (değiştirmedim; frontend çözdü, bedeli ölçüldü)
1. **HeavyIR için Builder API yok** (yalnızca LightIR'ın var; HeavyIR komutlarını yalnızca `Parser.cpp` kuruyor). İstekte "HeavyIR
   Builder ile" deniyordu; `Gen::emit` (≈15 satır) kendi küçük yardımcımı yazdım. Kalıcı frontend için bunu `src/heavyir/Builder.h`'ye taşımak
   doğru olur.
2. **Null olamayan referans `$değişken` başlangıç değeri alamıyor** (sabit/`%param`/literal/+1 komut). Bunun sonucu: *her* referans tipli yerel
   `opt<T>` slotu, her okuma `opt_unwrap` (+ panic kontrolü). Ölçüm (aşağıda): HIR'da sort'ta 19, rc_strings'te 44 unwrap; -O3 sonrası
   çoğu gidiyor ama sort'ta 2, calc'ta 4, rc_strings'te 16 panic kontrolü kalıyor. Öneri: "sonradan başlatılan" yerel (flow-sensitive verifier) veya
   `var T $x` + ilk `store` kuralı.
3. **Uzunluklu dizi oluşturma yok** (`array_new` yalnızca kapasite, len=0). `new int[n]` = `array_new` + n × `array_push zero` döngüsü (fill.cond/fill.body).
   O(n) ve her eleman için kapasite/len denetimi; backend'de `array_new_zeroed T, n` doğal çözüm olur.
4. **Referans alanlı struct `$değişkeni` yok** (zeroinit geçersiz, struct_new başlangıçta kısıtlı). Dil düzeyinde **struct alanları referans içeremez** kuralıyla
   aştım; bu bir dil kısıtı doğurdu.
5. `field_set` struct'ta hedef `$değişken` olmalı ve `copy` yalnızca `$x = copy` biçiminde: iç içe struct yazımı (`s.a.b.x = 1`) için sıfırdan geçici
   `$` kopyası + geri yazma gerekiyor (`rc_values.sqt`).
6. **RC optimizasyonu yok:** retain/release çiftleri hiçbir yerde kaldırılmıyor. Örn. `list.sqt`'in `sum`/`count` döngülerinde her turda `retain next; release cur`
   O3'te de kalıyor (aşağıdaki IR kesiti). Frontend "fazladan RC kabul" kuralıyla yerleştirdi; kalıcı çözüm HIR→LIR'da bir ARC peephole'u veya
   frontend'de ödünç (borrowed) yerel kavramı.
7. `string_eq`, `string_concat`, `rt_array_grow`, `rt_new` çağrı kalıyor (beklenen). Alan erişimi ve dizi/string eleman erişimi **çağrısız** (testle doğrulandı).
8. AOT'de ASan yok (JIT kodu ASan'lı `saqut` ile enstrümante oluyor; AOT nesnesi değil). "ASan temiz" = ASan'lı `saqut`'ta JIT koşusu.

## 2. RC yerleştirmede zorlandığım durumlar (asıl çıktı)

**Yöntem.** RC kuralları tasarımda yazıldı, sonra ölçüldü: `FE0_MUTATE=N` (Gen.cpp `mut`, test amaçlı) bir kuralı bilerek bozar;
`scripts/fe0_mutation.sh` her mutasyon için `tests/sqt`'yi (JIT -O3) koşar. Amaç: "kuralı bozarsam testlerim fark eder mi, hangi kanal yakalar?".
Aşağıdaki "kaç hata" sayıları bu taramadan ve geliştirme sırasında gerçekten görülenlerden; **uydurma yok**: hedef programlar ve stres
programları ilk çalıştırmada RC açısından doğru çıktı (gerçek RC uygulama hatası: 0); zorluk kuralların *tasarımında* ve *testlerin duyarlılığında* çıktı.

### 2.1 Referans yerel = `opt<T>` slotu (HeavyIR kısıtından)
Kural: sahiplik sözleşmesi + `$var` başlangıç kuralı. Sorun: null olamayan `string/class/array` yerel başlangıç değeri alamıyor (§1.2). Çözüm: tüm referans
yereller `opt<T>` slotu; null = sahip değil. Yan faydası: erken çıkışta "henüz bildirilmemiş" yereli release etmek güvenli. Bedeli: her okumada
`opt_unwrap` (veya T? yerelde doğrudan). `Val.slot` ile tembel (okuma anında) unwrap üretiliyor.

### 2.2 Ödünç değerlerin ömrü (en sinsi kural) — "Volatile"
Sözleşme: parametreler ödünç, alan/eleman okuması ödünç. Tehlike: ödünç değer, onu sahiplenen alan bir çağrıda üzerine yazılırsa ölür.
İki somut örnek (hem `rc_strings` hem `rc_flow` içinde):
- `mutate(b, b.name)`: çağrılan `b.name = "changed"` yapıyor; çağıranın argümanı eski adı ödünç alıyor → **kural 1:** alan/eleman kaynaklı ödünç
  argüman çağrı süresince retain edilir, çağrı sonrası release.
- `b.tags[idxMut(b)]`: taban `b.tags` (ödünç), indeks çağrısı `b.tags`'i yeniden atıyor → **kural 2:** sonraki operandda çağrı varsa önceki ödünç referans retain edilir.
Ek: sahipli geçici tabandan okunan referans (`mkArr()[0]`) taban bırakılmadan retain edilir (**kural 3**).
Bu üç kural olmadan program *çoğu zaman doğru çıktı verir* (serbest kalan bellek hâlâ okunabilir): **sızıntı sayacı use-after-free'yi yakalamaz.**
İlk test sürümümde bu iki mutasyon (1 ve 10) hiçbir testte fark edilmedi (81/81 geçti). Testleri, serbest kalan belleği aynı boyutta bir
string ile yeniden kullanacak şekilde sertleştirdim (`junk`): artık yanlış çıktı ("n7"/çöp) veriyor; ASan'da ayrıca heap-use-after-free.

### 2.3 Sahipli geçiciler ve blok sınırı
`%geçici` yalnızca kendi bloğunda yaşar; `&&`/`||` blok böler. `combine(make("a"), n>0 && n<3, make("b"))`: ilk çağrının sahipli sonucu
sonraki operandın blok bölmesinden önce `$` slotuna taşınmalı (**spill**). Çözüm: AST'de `hasBranch`/`hasCall` bayrakları; `evalList`
sol-sağ değerlendirirken (sonraki operandlarda `hasBranch` varsa spill, `hasCall` ve ödünç ise retain).

### 2.4 Atama sırası ve eski değerin bırakılması
Yerel: yeni değeri sahiplen → eski değeri release → yaz (`x = x.next`, `self = self` doğru çalışır). Alan/eleman: eski değeri oku → yaz → release
(HIR sözleşmesi eski değeri bırakmayı frontend'e bırakıyor). Mutasyon 4 (eski değer bırakılmaz) ve 11 (yerelde): sızıntı sayacı yakaladı.

### 2.5 Erken çıkışlar
`return`/`break`/`continue` o ana kadar bildirilmiş yereller için release üretir (return: tüm kapsamlar; break/continue: döngü gövdesi kapsamları).
**Yanlış varsayımım:** ilk sürümde release sonrası slotu null'ladım ("bayat slot ikinci kez bırakılır" korkusuyla). Mutasyon 3'ü (null'lamayı kaldır) hiçbir
test ayırt edemedi; neden aradığımda kanıt göründü: erken çıkış yalnızca *o noktaya kadar bildirilmiş* yerelleri bırakır ve her bildirim slotu yeniden başlatır,
dolayısıyla bayat slot hiç bırakılmaz. Null'lamayı **kaldırdım** (her release'in ardındaki gereksiz `store` gitti). Bu kuralın yerine mutasyon 3'ü
"sahipli tabanın bırakılması" yaptım.

### 2.6 T → T?, null, taşıma
`Node? head = nd;` `opt_some` (taşır, sayaç değişmez) ve `retain opt<T>` ayrımı; `null` sabiti `Plain` (RC yok). `slot` zaten `opt<T>` ise yeniden
sarmadan aynen kullanılıyor.

### 2.7 Yakalama kanalları (mutasyon taraması; 12 mutasyonun hepsi yakalandı)
| # | Bozulan kural | Yakalayan kanal (normal JIT) | ASan'lı |
|---|---|---|---|
| 1 | ödünç argüman retain edilmez (kural 1) | **yanlış çıktı** (rc_strings: `n5` yerine `7`); sızıntı sayacı sessiz | **ASan raporu** (çıkış 1, ilk satır çıktısı bile yok) |
| 2 | sonraki çağrıdan önce ödünç operand retain edilmez (kural 2) | **çökme 139** + çıktı yok (rc_flow) | **ASan raporu** (çıkış 1) |
| 3 | sahipli taban, okuma sonrası bırakılmaz (kural 3) | **sızıntı sayacı** (rc_flow: 6) | aynı |
| 4 | alan/eleman eski değeri bırakılmaz | **sızıntı** (sort 4005, rc_strings 2, rc_flow 3) | aynı |
| 5 | çağrı sonrası sahipli argüman bırakılmaz | **sızıntı** (5 program) | aynı |
| 6 | ödünç değer retain'siz saklanır | **çökme/abort/zaman aşımı** (calc 139, list 142 (sonsuz döngü), rc_strings "unaligned tcache chunk"): 10 test | 12 test |
| 7 | kapsam sonunda release yok | **sızıntı** (list 1 000 001, sort 4009…) 5 program | aynı |
| 8 | break/continue'da release yok | **sızıntı** (rc_flow 11, rc_strings 3) | aynı |
| 9 | return'de ödünç değer retain'siz | **çökme/abort** 8 test | aynı |
| 10 | sahipli tabandan okunan referans retain'siz | **abort + yanlış çıktı** (rc_flow) | **ASan raporu** (çıkış 1) |
| 11 | yerel atamada eski değer bırakılmaz | **sızıntı** (list 1 000 000 …) 4 program | aynı |
| 12 | return'de yereller bırakılmaz | **sızıntı** (calc 75, list 1 000 000) 4 program | aynı |
Sonuç: **sızıntı sayacı eksik release/retain-fazlasını, çökme/abort retain-eksiğini, ancak yeniden kullanılan belleğe dayalı testler veya ASan use-after-free'yi**
yakalıyor. Sızıntı sayacı tek başına yetmez. (Mutasyon bir "bilinen kural" bozar; bilinmeyen hataların yokluğunu kanıtlamaz.)

### 2.8 Geliştirme sırasında gerçekten görülen hatalar (RC dışı dahil, dürüst liste)
1. Karşılaştırma komutunun sonuç tipi yanlıştı (`condbr: koşul tipi i64`): **HIR verifier** yakaladı.
2. Değişken başlangıç atamaları (fonksiyon girişinde) bildirim satırının konumunu taşıdığı için lldb satır breakpoint'i fonksiyon girişine düşüyordu; `frame variable`
   ilk duruşta yanlış (`n = 0`, `t` dolu) gösterdi: **lldb ile elle** buldum; başlangıç konumu fonksiyon satırına çekildi, otomatik lldb testi eklendi.
3. 4 testimin *beklenen çıktısını* yanlış yazmıştım (derleyici doğruydu): rc_strings (mutate çıktısı), rc_values (14→16), rc_flow (nested 5→13), rc_more (6→100000).
4. Sızıntı sayacının use-after-free'yi görmemesi (§2.2).
5. Mutasyon taramasında bir mutasyon (`mut 6`) bozuk RC yığınında **sonsuz döngüye** soktu: test koşucusuna 60 sn `alarm` eklendi.

## 3. HeavyIR retain/release sayısı ve -O3 sonrası LLVM IR (`scripts/fe0_rc_stats.py`)
Statik sayımlar (LLVM: `add i64 %rc*, ±1` ve `rt_release_dead` çağrıları, drop ve inline kopyalar dahil; çoğaltmalar inline'dan olabilir).
| program | HIR retain | HIR release | LLVM -O3 retain | LLVM -O3 release | LLVM -O3 `rt_release_dead` |
|---|---|---|---|---|---|
| fib | 0 | 5 | 0 | 6 | 6 |
| sort | 5 | 16 | 3 | 17 | 20 |
| list | 7 | 15 | 6 | 13 | 20 |
| calc | 2 | 12 | 0 | 13 | 20 |
| words | 2 | 18 | 0 | 19 | 19 |
| rc_strings | 13 | 56 | 0 | 51 | 70 |
| rc_values | 9 | 49 | 8 | 50 | 54 |
| rc_flow | 17 | 72 | 8 | 62 | 97 |
| rc_more | 8 | 45 | 6 | 44 | 51 |

`opt_unwrap` yükü (null olamayan referans yerelleri için): HIR → O3 LLVM'de kalan panic(4) kontrolü: sort 19→2, list 6→0, calc 6→4, rc_strings 44→16.
Bulgu: **release'ler hemen hiç azalmıyor** (özellikle `toString`/`concat` geçicileri), retain'ler bir kısmı LLVM'ce atılıyor ama `list.count` gibi döngülerde
tur başına `retain next` + `release cur` kalıyor.
Performans (5000 elemanlı kabarcık sıralama, JIT -O3, 5 koşunun ortancası): **frontend0 ≈ 54,5 ms, elle yazılmış HeavyIR (`tests/hir/sort.hir`, 2000→5000) ≈ 34 ms**
(≈ +60%). Fark takasta: `Item t = a[j]; a[j] = a[j+1]; a[j+1] = t;` → 6 RC işlemi (elle yazılı sürümde 0, çünkü takas sahipliği değiştirmiyor).

## 4. Dilde eksikliği en çok hissedilen 5 şey
1. **Karakter sabiti** (`'+'`, `' '`): `calc` ve `words`'te 43/45/32/48 sihirli sayıları; okunabilirliği en çok düşüren şey.
2. **`+=` / `++`**: `i = i + 1` her döngüde (fib, sort, list, calc, words).
3. **Metot / alan daraltma**: `calc`'ta parser durumu için `p.pos = p.pos + 1`, serbest fonksiyonlar; `list`/`rc_more`'da `if (cur.next != null)` yazılamayıp
   `Node? nx = cur.next` kopyası gerekti (daraltma yalnızca yerel değişkenlerde).
4. **Alt string / string oluşturucu / bayt→string**: `words` kelimeleri yazdıramadı, yalnızca sayabildi; `calc`'ın tokenizer'ı alt string alamıyor.
5. **Üçlü `?:` ve dizi sabiti**: testlerime iki kez farkında olmadan `? :` yazdım (derleme hatası aldım); `new T[0]` + `push` zinciri her diziyi 3+ satıra çıkarıyor,
   null olamayan referans dizisi `new T[n]` mümkün değil.

## 5. Kararlar ve sorular

### Verdiğim kararlar (belirtilmemişti; katı olanı seçtim)
- `struct` alanları referans içeremez (HeavyIR struct-$var kısıtı yüzünden).
- Parametreler değişmez (HIR `%param` değişmez).
- Atama deyimdir; `+=`, `++`, `?:` yok. T → T? ve null → T? genişlemesine izin var (örtük dönüşüm sayılmadı); T? → T yok.
- Daraltma yalnızca yerel değişken/parametre; akış duyarlı (`if`/`else`, koruyucu `return/break/continue`, `&&`, `||`, `!`); döngüde döngü içinde atanan
  adların daraltması düşer (ad bazlı, muhafazakâr); döngü sonrası döngü-koşulundan daraltma yok.
- `new T[n]` yalnızca sıfırlanabilir T için; ref için yalnızca `new T[0]`. `new C{...}` tüm alanları ister. Struct de `new S{...}` ile kurulur.
- Gölgeleme yasağı: iç içe kapsamlar, parametreler, ve fonksiyon/tip/yerleşik adlarıyla çakışan yerel adlar dahil. Kardeş kapsamlarda ad yeniden kullanılabilir (aynı ad+tip aynı `$` slotunu paylaşır; debugger'da temiz görünüm).
- Erişilemeyen kod ve eksik `return` derleme hatası; `while (true)`/`for(;;)` ve `break` yoksa döngü "sonlanmaz" sayılır.
- `==` yalnızca sayı/bool/byte/string içerik; class/dizi için yalnızca `== null`. Sayısal `%` float'ta da var. Bitsel işleç, string sıralama, `toString(byte)` yok.
- Tamsayı sabiti: ondalık ve `0x…`; `-9223372036854775808` yazılabilir. Dize kaçışları: `\n \t \r \0 \\ \" \xHH`. Kimlikler ASCII.
- IR adları: kullanıcı fonksiyonları `u_<ad>` (çakışma yok), `@main` köprüsü `args` dizisini kurar; yapay değişkenler `_tN` (debug'ta görünmez).
- Giriş noktası `void main(string[] args)` olmak zorunda; programda `main` çağrılamaz.
- Panik yolunda (kod 101) temizlik yok (süreç sonlanır); sızıntı denetimi yalnızca normal çıkışta.
- Test koşusu: her program JIT -O3, JIT -O0 ve AOT'de; ASan = ASan'lı `saqut`'ta JIT.

### Sorular
1. HeavyIR'a *geç başlatılan / null olamayan referans `$değişken`* (§1.2) ve `array_new` ile uzunluklu dizi (§1.3) eklensin mi? İkisi de frontend'i ve IR'ı sadeleştirir.
2. RC optimizasyonu nerede yaşasın: HIR→LIR peephole'u mu (retain/release çifti birleştirme), yoksa frontend'de ödünç yerel mi? (list döngüsünde tur başına 2 RC işlemi duruyor.)
3. HIR'a ortak bir `Builder` (HIR.h üstünde) açılsın mı? frontend0'daki `Gen::emit` oraya taşınabilir.
4. Kalıcı dilde struct alanları referans içerebilsin mi? (içerirse struct retain/release ve `$var` başlangıç kuralı lazım.)
5. `docs/heavyir-ownership.md` ayrı bir belge olarak yazılsın mı (şu an `heavyir-lowering.md` içinde)?
6. AOT için ASan: `libsaqutrt.a` ASan'lı derlenip AOT nesnesine `asan` verilsin mi?
7. `FE0_MUTATE` türü RC mutasyon taramasını kalıcı frontend'in CI'ına taşıyalım mı? (Use-after-free'yi ASan olmadan yakalamak için yeniden kullanılan bellek hilesi gerekti.)
8. Parametreler değişmez kalsın mı, yoksa atanan parametre için yerel kopya mı üretelim?

SON DURUM: Adım 0 bitti (DWARF namespace "saqut" + Rect geri alındı, PARKING.md, normal+ASan testler geçiyor; backend: string_get komutu, runtime yerleşikleri, AOT argc/argv, runModule/buildModule), sıradaki lexer/parser
SON DURUM: lexer/parser/sema/indirgeme/CLI/test koşturucusu bitti, fib geçti; sıradaki hedef programlar (sort, list, calc, words) ve negatif testler
SON DURUM: hedef programlar (fib sort list calc words), RC stres testleri (rc_strings rc_values rc_flow) ve 22 negatif test yazıldı, normal derlemede geçiyor; sıradaki ASan doğrulaması, DWARF/lldb doğrulaması, ölçümler (RC sayıları), rapor
SON DURUM: tüm adımlar bitti (rapor yazıldı); sıradaki yok
