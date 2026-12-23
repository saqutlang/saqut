# saQut v2 mimarisi

> Kaynaklar: `heavyir-lowering.md`, `heavyir-ownership.md`, `debug-work.md`, `Handoff.txt`, frontend raporları.
> Bu dosya özettir; komut komut tablolar kaynak dosyalarda (repoda `docs/heavyir-lowering.md`,
> `docs/heavyir-ownership.md`) kalır ve onlar esastır. Kararlar: `DECISIONS.md`, planlar ve açık sorular: `PLAN.md` (repo kökü).

## 1. Katmanlar

```
Frontend (.sqt) → HeavyIR (.hir) → LightIR (.lir) → LLVM IR → native
```

| Katman | Kalıcılık | Görevi |
|---|---|---|
| Frontend | kalıcı frontend yazılacak (geçici frontend silindi, DECISIONS.md K-26); kütüphane olarak, LSP ile ortak (#44) | dil kavramlarını (sınıf, generic, closure, sugar) HeavyIR'a desugar eder; **tüm RC yerleşiminden sorumlu** |
| HeavyIR | kalıcı | bellek/güvenlik modeli; örtük hiçbir şey yok, her maliyet IR'da görünür |
| LightIR | kalıcı | LLVM IR'ın SSA'sız, phi'siz alt kümesi |
| LLVM | kalıcı | JIT (ORC) ve AOT (object + `libsaqutrt.a`) |

Kod yerleri: `src/heavyir/` (HIR, Builder, Lexer/Parser, Lower, RcOpt), `src/runtime/rt.cpp`, `backend/Lowering.cpp`,
`src/driver/`.

**HeavyIR dosya haritası (`src/heavyir/`).**

| Dosyalar | İçerik |
|---|---|
| `HIRTypes.h`, `HIR.h`, `HIR.cpp` | IR modeli: tipler / değerler, komutlar, modül; `runtimeSignature`, `opName`, `stripDebug` |
| `Parser.cpp`, `ParserDeclarations`, `ParserFunctions`, `ParserDebug`, `Parser*Instructions.cpp` | `.hir` ayrıştırıcısı: üst düzey, tipler ve tablolar, fonksiyon gövdesi ve sabitler, debug etiketleri, komutlar |
| `Printer.cpp`, `PrinterFunction`, `PrinterInstruction`, `PrinterNames`, `PrinterText` | `.hir` yazıcısı: modül, fonksiyon gövdesi, komut, adlandırma, sabit metinleri |
| `Verifier.cpp` | `hir::verify` giriş noktası |
| `VerifierReport`, `VerifierTypeRules` | hata listesi ve konumu; tip ve sabit kuralları |
| `VerifierDeclarations` | tipler, fonksiyon tabloları, globaller, extern fonksiyonlar |
| `VerifierFunction`, `VerifierVariables` | fonksiyon gövdesi (imza, bloklar), `$değişken` bildirimleri |
| `VerifierAssignment`, `VerifierUninitializedFill` | kesin atama analizi; `*_new_uninit` doldurma kuralı |
| `VerifierInstruction` | ortak operand denetimi ve opcode yönlendirmesi |
| `VerifierArithmetic/Memory/Counter/String/Array/Call/ControlFlow/Reference.cpp` | komut ailelerinin kuralları |
| `Lower.cpp` | modül indirgemesi: parçaları kurar ve sırayla çalıştırır |
| `LowerContext.h`, `LowerTypes`, `LowerRuntime`, `LowerLiterals` | ortak bağlam, LightIR tipleri, runtime bildirimleri, sabitler |
| `LowerDebugTypes`, `LowerDebugSection` | DWARF tip modeli, `.saqut_debug` |
| `LowerDescriptors`, `LowerDrops` | tip tanımlayıcıları, `drop.<Tip>` fonksiyonları |
| `LowerCounters` | retain/release açılımı |
| `LowerFunction`, `LowerFlow`, `LowerValues`, `LowerSpills`, `LowerIsolate` | fonksiyon gövdesi, bloklar/panic dalları, değer bağlama, bölünmeyi aşan geçiciler, thread kaydı ve globaller |
| `LowerInstruction` | opcode yönlendirmesi |
| `LowerFamilies.h` + `LowerArithmetic/Objects/Strings/Arrays/CounterInstructions/Calls/References/Control.cpp` | komut aileleri (her biri ayrı sınıf) |
| `LowerArrayAccess.h`, `LowerConversions`, `LowerAtomics` | dizi başlığı/eleman erişimi, sayı dönüşümleri, `atomic<T>` |

**LightIR → LLVM (`src/backend/`).**

| Dosyalar | İçerik |
|---|---|
| `Lowering.cpp` | giriş: modül çevirisi, parçaları sırayla çalıştırır |
| `LoweringContext.h`, `LoweringTypes`, `LoweringValues`, `LoweringGlobals` | ortak bağlam, LLVM tipleri, operand değerleri, globaller |
| `LoweringDeclarations` | fonksiyon bildirimleri ve öznitelikleri |
| `LoweringDebug`, `LoweringDebugTypes` | DWARF: fonksiyon kapsamı / debug tipleri |
| `LoweringFunction`, `LoweringShadowStack` | fonksiyon gövdesi, GC gölge yığını |
| `LoweringInstruction` | opcode yönlendirmesi |
| `LoweringFamilies.h` + `LoweringArithmetic/Conversions/Decimal/Memory/Calls/Control/Intrinsics.cpp` | komut aileleri (her biri ayrı sınıf) |

## 2. LightIR

- `$değişken`: değişebilir, fonksiyon başında tipiyle bildirilir → LLVM'de `alloca`, `-O1+` mem2reg/SROA ile register.
- `%geçici`: sadece kendi bloğunda kullanılır.
- Tipler açık yazılır, parser çıkarım yapmaz. `sizeof(T)`, `offsetof(T,i)` sabitleri var (ofsetleri LLVM DataLayout hesaplar).
- Debug tip modeli (`lir::DIType`), fonksiyon/değişken etiketleri.

## 3. HeavyIR

**Tipler:** `i8..i64`, `u8..u64`, `bool`, `f32/f64`, `struct` (değer, kopyalanır), `obj` (heap, RC),
`string` (değiştirilemez, UTF-8, NUL sonlu), `array<T>`, `opt<T>` (tek null olabilen tip), `fn(...) -> T`.

**Bellek düzeni:**

| Tip | Bellekte |
|---|---|
| obj | `{ i64 rc, ptr desc, alanlar… }` |
| string | `{ i64 rc, ptr desc, i64 len, u8 bytes[len], NUL }` |
| array | `{ i64 rc, ptr desc, i64 len, i64 cap, ptr data }` + ayrı veri bloğu (büyüyünce sadece data taşınır) |
| `opt<T>` | T ile aynı pointer, boş = null |

- `rc = -1`: ölümsüz (string literalleri salt okunur bellekte; retain/release dokunmaz).
- `desc` = `rt::TypeDesc` sürüm 1 (64 bayt): sürüm, tür, ad, boyut, drop, eleman bilgisi, alan tablosu.
  Her tanımlı obj/struct için `desc.<Tip>` dışa açık üretilir.

**İndirgeme:** komut komut, yerinde açılım; kontrol akışı yeniden yapılandırılmaz; her LightIR komutu kaynak
konumunu miras alır. Alan/eleman erişimi inline (çağrısız). Runtime çağrısı kalanlar: `rt_new`, `string_concat`,
`string_eq`, `rt_array_new(_zero)`, `rt_array_grow` (soğuk blok), `rt_release_dead`, `rt_panic`.

**Güvenlik (kapatılamaz):**

| Durum | Panic kodu |
|---|---|
| dizi/string sınırı | 1 |
| tamsayı taşması (yalnız `--debug`; sürümde sarar, K-80) | 2 |
| sıfıra bölme, `INT_MIN / -1` | 3 |
| boş `opt_unwrap` | 4 |
| sığmayan dönüşüm | 5 |
| kaydırma ≥ bit genişliği | 6 |
| geçersiz dizi kapasitesi (`array_new_zero` n<0 / taşma) | 7 |

Panic çıktısı `panic: <mesaj> at <dosya>:<satır>:<sütun>`, çıkış 101. Panic yolunda temizlik yok.

## 3b. Builder: HeavyIR'ı kurma arayüzü (#310, DECISIONS.md K-44)

HeavyIR'ı kuran tek yol `src/heavyir/Builder.h`'dir; metin üretmez, metin okumaz. `.hir` ayrıştırıcısı
(`Parser.cpp`, `Lexer.cpp`, `Parser*.cpp`) IR'ı yalnız Builder çağrılarıyla kurar; kalıcı frontend de aynısını
kullanır (kütüphane, LSP ile ortak). İki yol aynı kuralları paylaşır.

```cpp
hir::Module module("örnek");
hir::Builder b(module);
Type *i64 = b.intType(64, true);
Function *f = b.declareFunction("fib", i64, {i64}, {"n"});
b.beginFunction(f);                                   // entry bloğu açılır
Block *base = b.declareBlock("base"), *rec = b.declareBlock("rec");   // ileri başvuru
b.condBr(b.compare(Op::Le, i64, f->params[0].get(), b.constSigned(i64, 1), "small"), base, rec);
b.placeBlock(base); b.setInsertionBlock(base);        // yerleştirme sırası = blok sırası
b.ret(f->params[0].get());
// ...
b.endFunction();
```

- **Kapsam:** tipler ve struct/obj tanımı (`declareStruct/declareObject/addField`), fonksiyon (`declareFunction`,
  `declareExternFunction`, `beginFunction/endFunction`), bloklar (`declareBlock/placeBlock/appendBlock/setInsertionBlock`),
  `$değişken` (`declareVariable`, `declareVariableFrom` = +1 sahipli başlangıç komutu, `declareUninitializedVariable` + `init`),
  sabitler, her HeavyIR komutu (açık `retain/release` dahil), SrcLoc (`setCurrentLocation`, `setLocation`) ve debug etiketleri.
- **Doğrulamaz:** sahiplik tablosu (`heavyir-ownership.md`), tip uyumu ve kesin atama Builder'da denetlenmez; son doğrulama
  `hir::verify()`'dadır. Builder'ın reddettikleri yalnız API yanlış kullanımıdır: yinelenen ad → `nullptr`;
  açık fonksiyon yok, alan tipi hesaplanamıyor, `binary(Op::Neg)` gibi durumlar → `std::logic_error`.
- **İleri başvuru:** kullanılıp sonra tanımlanan blok `declareBlock` ile alınır, `placeBlock` ile sıraya girer;
  yerleştirilmeden kalan bloklar `endFunction`'da sona eklenir (verify yakalar). Henüz var olmayan operand için `nullptr`
  verilir ve `replaceOperand` ile doldurulur (Builder operandı okumaz).
- **Backend'e yeni kavram yok:** HIR komut kümesi değişmedi (DECISIONS.md K-1).
- Testler: `tests/builder/Builder*Tests.cpp`, `scripts/builder_mutation.sh` (bkz. §6).

## 4. Sahiplik / RC modeli

- Retain/release **açık komut**; backend kendiliğinden eklemez/silmez/sıralamaz. Tek istisna: `rc-opt` geçişi.
- Kavramlar: **sahipli (+1)**, **ödünç** (sayaç payı yok), **taşıma** (pay hedefe geçer).
- Temel sözleşme:
  - +1 dönenler: `obj_new`, `array_new`, `array_new_zero`, `string_concat`, `call` (ref dönüşü).
  - Ödünç verenler: `field_get`, `array_get`, `opt_unwrap`, `copy`, `select`, parametreler.
  - Taşıyanlar: `struct_new`/`obj_new` alanları, `field_set`, `array_set`, `array_push`, `opt_some`, `init`, `ret`.
  - `field_set`/`array_set` ve `$x = …` **eski değeri bırakmaz**; bırakmak frontend'in işi.
- Frontend'in 12 RC kuralı (her biri bir mutasyonla doğrulanmış): `heavyir-ownership.md` §b.
- Yakalama kanalları: sızıntı sayacı (eksik release), çökme/yanlış çıktı (eksik retain), ASan veya "junk" ile
  yeniden kullanılan bellek (sessiz use-after-free). **Sızıntı sayacı tek başına yetmez.**
- Kaldırılan kural: "release sonrası slotu null'la" (gereksiz olduğu mutasyonla gösterildi).

**İteratif drop:** sayacı 0'a inen nesnenin `rc` alanı ölü listesinin "sonraki" pointer'ı olur; thread-local
`drop_list` + `draining`. Stack derinliği zincir uzunluğundan bağımsız (10M düğüm, `ulimit -s 256` ile test).
Otomatik `drop.<Tip>` fonksiyonları sadece ref alanlarını release eder, birbirini çağırmaz.

**Geç başlatma (`uninit` + `init`):** sadece obj/string/array ve ref alanlı struct için. Verifier U/I/M kesin
atama analizi yapar. Bugünkü sınır: iç kapsam yerellerinde kullanılamıyor (açık soru).

**`array_new_zero T n`:** len = cap = n, `calloc`; sadece sıfırlanabilir tiplerde (sayı/bool, ilkel alanlı struct, `opt<T>`).

**RC iyileştirme yönü (#39):** önce borrow parametre varsayılanı, sonra Perceus tarzı reuse.

**rc-opt** (`src/heavyir/RcOpt.cpp`, -O1+, `--no-rc-opt`, `--emit-hir=after-rcopt`): yalnızca aynı blok içinde.
- Kural A: bitişik `retain x; release x` silinir.
- Kural B: arada yalnızca güvenli komut (aritmetik, karşılaştırma, `field_get`, `array_get`, `*_len`, `string_get`, `copy`, `opt_is`) varsa silinir.
- Tabloda olmayan yeni komut otomatik engelleyici sayılır (güvenli yön).

## 4b. Host sınırı (DECISIONS.md K-35–#38)

| HIR opcode | Hedef | Hata |
|---|---|---|
| `call_intrinsic` | LLVM intrinsic | — |
| `call_runtime` | bitcode olarak gömülü C++ runtime; inline edilebilir | hata kanalı yok, sadece panic |
| `call_foreign` | C FFI | C dönüşü/errno'yu saQut stdlib sarmalayıcısı `Result`'a çevirir |

- Kayıt tek yerde, saQut tarafında: `native fn ... = intrinsic | rt "..."`, tipli imza; genel thunk/boxing yok.
  Yeni fonksiyon = 1 C++ fonksiyonu + 1 bildirim satırı.
- `native class`: opak handle, desc'te drop fonksiyonu.
- Stdlib (dosya, ağ, env) saQut'ta, FFI üzerinden.
- v1 karşılaştırması: `docs/research/v1-callhost.md`.

## 4c. OOP'nin indirgenmesi (DECISIONS.md K-41–#43)

- Generics frontend'de monomorphize edilir; backend'de generic yok.
- Tekli kalıtım + interface. Backend sınıf bilmez: tip kesinse doğrudan `call`; değilse desc'teki fn pointer tablosu
  + `call_indirect`. Yeni OOP opcode'u yok.
- `fn` yakalama taşımaz; closure = frontend'de struct + fn.

## 4d. Eşzamanlılık (DECISIONS.md K-29–#34, henüz uygulanmadı)

- Isolate modeli; normal RC atomik değil. Go tarzı green thread, async renklenmesi yok.
- v2.0: tek OS thread üzerinde green thread'ler; I/O ve FFI ayrı OS-thread havuzunda.
- Thread'ler arası gönderim (gönderim anında seçilir):

| Seçenek | Erişim | Mekanizma |
|---|---|---|
| move | rwx | backend'de `rc == 1` kontrol opcode'u; frontend move-sonrası kullanımı statik yakalar |
| copy | rwx | derin kopya |
| share | rx | ulaşılabilir grafik derin dondurulur, başlıkta bayrak, atomik RC; donmuşa yazma panic |
| `mutex<T>` | kilitle | tip |

- Zamanlayıcı: FIFO kuyruk, boşta io_uring yoklama, asm context switch; döngü geri dönüşlerinde `safepoint` opcode'u.
- Blocking FFI: syscall bayrağı + sysmon devri (keyword yok).
- Stack: green thread başına büyük sanal mmap + guard page; taşmada panic.

## 4e. Modüller (DECISIONS.md K-45–#47)

- Önişlemci yok; dosya = modül; `import`/`export`, varsayılan private.
- Parse dosya başına bir kez (önbellek), çözümleme bağımlılık sırasıyla. Döngüsel import serbest; global
  başlatıcı döngüsü derleme hatası.
- Üst seviye serbest kod yalnızca giriş dosyasında.

## 4e-b. Standart kütüphane (DECISIONS.md K-73, K-78)

Kaynaklar repoda `std/*.sqt`; derlemede `cmake/EmbedStandardLibrary.cmake` onları tek bir C++ dosyasına
(ham string sabitleri) çevirir ve ikiliye gömer (`src/driver/StandardLibrary.h`). Çalışma anında dosya
okunmaz, kurulum dizininden bağımsızdır.

- **Gövdesiz imza** (K-129): `int ad(...) : sembol from "runtime";` yalnız std dosyalarında yazılır; gövde
  `src/runtime/ffi_*.cpp`'dedir. Derlemede `tools/GenerateForeign.cpp` (`saqut-ffigen`) bu bildirimlerden
  `generated/ForeignPrototypes.h` (gövdelerin içerdiği C prototipleri: imza uyuşmazlığı C++ derleme hatası) ve
  `generated/ForeignSymbols.cpp` (JIT'in {sembol, adres} tablosu, `runtime/Foreign.h`: eksik gövde link
  hatası) dosyalarını yazar; AOT sembole adıyla bağlanır. C++ yalnız sayı, `bool`, `string` ve dizi görür;
  argüman ödünçtür, dönen referans +1'dir; `bool`/`byte` argümanları 32 bite genişletilir
  (`check/ForeignDeclarations.cpp`, `emit/CallEmitter.cpp`).
- **Foreign gövdeler** (`src/runtime/ffi.h`): argümanlar park etmeden önce kopyalanır; dosya çağrıları bloklayan
  havuzda (`runtime/blocking.h`) C++ belleğiyle çalışan bir iştir; saQut nesneleri iş bittikten ve dosyalar
  kapandıktan sonra green thread'de doldurulur; hata nedeni thread kaydında durur, `.sqt` sarmalayıcısı
  `Result` hatasını kurar. `ffi_common.cpp` ortak parçalar, `ffi_fs*.cpp` + `std/fs.sqt` dosya sistemi.
  `ffi_output.cpp` + `std/{stdout,stderr,process}.sqt`: `print` ile aynı C akışları; `write` SIGPIPE'ı yazı süresince
  engeller.
  `ffi_system.cpp` + `std/{os,sys,terminal,time}.sqt`: cevap bellekten gelir (`/proc` dahil), green thread'de
  çalışır; yalnız kullanıcı veritabanı (`getpwuid_r`) havuzda. `ffi_math.cpp` + `std/math.sqt`: C kütüphanesi.
  Program argümanları `runtime/rt.h` `programArgs()`: JIT'te `main.cpp` ilk `--` sonrasını verir (K-140),
  AOT'ta `rt_aot_init` gerçek argv'yi alır.
  Test programı `// TEMP_DIR` ile kendi geçici dizininde koşar (`tests/runner/TempDirectory.h`).
- **Örtük yükleme.** `ModuleLoader` her programa `std/string.sqt` ve `std/array.sqt` dosyalarını
  (`SourceModule::isStandard`) ekler; kullanıcı import yazmaz.
- **Açık import.** `import { abs } from "math";` gibi yalın adlar (`.sqt` yok, `/` yok) gömülü
  `std/<ad>.sqt` dosyasına gider; adı gömülü dosyalarda olmayan yol eskisi gibi dosya yolu sayılır.
- **Üye yazımı.** std dosyasında ilk parametresi `self` olan, `export`lu, jenerik olmayan bir fonksiyon
  o tipin üyesidir: `s.trim()` → `trim(s)`. `StandardLibrary::members()` ad → fonksiyonlar
  tablosudur; `resolveMember` yerleşik tablodan ÖNCE ona bakar. Üye fonksiyon tablosuna girmez
  (ad ile çağrılmaz, import edilmez). Aynı yazım std dışında derleme hatasıdır (sınıf dışı metot
  PARKING'de).
- **Gizli ilkeller.** `__ad` biçiminde, C++ runtime fonksiyonuna bağlanan çağrılar
  (üretim tablosu boş; `compiler/TestPrimitives.h` kayıt defteri). Yalnız std dosyaları çağırabilir;
  diğer dosyada "hidden primitive" hatası. Mekanizma testi için `__probe` ve `probe` modülü yalnız `saqut-tests sqt` sürerken kaydedilir
  (`tests/std/probe.sqt`, `tests/runner/SqtTests.cpp`); üretim ikilisinde ikisi de yoktur.
- **`as` dönüşümleri ve harf sayısı** (L-3.10–3.13, K-73, K-79): gövdeler saQut'tır, `std/string.sqt`'de
  (`stringToCodePoints`, `formatInteger`, `parseInteger`, `letterCount`; dışa aktarılmaz). Derleyicide yalnız
  ince bağlama kalır (`emit/StringEmitter.cpp`, `FunctionDeclarations::standardFunction`): `as` çağrısı doğru
  argümanlarla bu işlevi çağırır; işlev ilk kullanımda (ve çağırdıklarıyla) bildirilir ve `alwaysinline`
  işaretlenir. Bayt kopyaları gizli bellek ilkelleridir (`__string_to_bytes`, `__bytes_to_string`,
  `__string_slice`: `string_new_uninit`/`array_new_uninit` + tam `bytes_copy`); yalnız `double ↔ string`
  C++ runtime çağırır. `s as int` geçersiz metinde ve sığmayan değerde panic verir (K-79, kod 10/11).
  Test: sqt `// NO_CALLS: @sqt.main` (JIT sonrası LLVM IR'de `sqt.*` çağrısı yok), `inline_conversions.sqt`.
- **Gizli bellek ilkelleri** (yalnız std; `check/IntrinsicCalls.cpp`, `emit/IntrinsicEmitter.cpp`): her biri
  bir HIR komutu ya da doğrulayıcıyla bağlı bir çift: `__array_pop` (`array_pop`), `__array_set_unchecked`,
  `__string_new`/`__string_set`, `__string_byte`, `__string_slice`, `__string_to_bytes`,
  `__bytes_to_string`, `__panic(kod)`. Çalışma zamanı ilkeli yalnız `__sqrt` (C kütüphanesi `sqrt`).
- **String başlığı** `{rc, desc, len, letters, bytes}` (L-10.4): `letters` kod noktası sayısıdır (devam
  baytı olmayan bayt sayısı; geçersiz UTF-8'de de aynı tanım). Literal derleme anında sayılır, iki sayılı
  string'in birleşimi toplanır, diğerleri -1 başlar ve `.length` ilk sorulduğunda std `letterCount` bir kez
  yazar (`string_letters`/`string_set_letters`). `letters == byteLength` ise `at/slice/indexOf` bayt
  ofsetiyle doğrudan çalışır; değilse `at/slice` bloğun sonundaki harf tablosuna bakar
  (`runtime/letters.h`, K-87).
- **Boyu belli dizi üyeleri** (`map`, `slice`, `concat`): `__array_reserve` bir kez yer açar, sonra
  `__array_push_reserved` (HIR `array_push_reserved`: kapasite kontrolsüz `array_push`) yazar.
  `bytes_copy %dst, %dstFrom, %src, %srcFrom, %n` hedef ofsetiyle toplu kopyadır (`replace`, `join`).
- **Std panic konumu:** `__panic` ya da bir dizi for-each'ine ulaşabilen std işlevi üç gizli parametre alır
  (dosya, satır, sütun: çağıran kullanıcı kodunun konumu); panic orayı gösterir, `std/*.sqt` yerine.
  Std'in kendi HIR kontrolleri (örn. `abs` taşması) hâlâ std konumunu gösterir.
- **Yalnız erişilebilir std işlevleri derlenir:** her program tüm std'yi yükler ama derleme, kullanıcı
  işlevlerinden `useGraph` ile erişilenleri (ve bağlama işlevlerini) alır (boş program 113–119 ms → 7 ms).

## 4f. Frontend: sözdizimi katmanı (#311)

- **Dizin ve hedefler:** `src/frontend/` tek katman; LLVM'e bağlanmayan statik kütüphane `saqutfrontend`. Testler ayrı
  yürütülebilir dosya `frontendtest` (`tests/frontend/`, ctest adı `frontend`); `saqut` ikilisine bağlanmaz ve CLI komutu
  eklemez (`saqut tokens/ast` #325). `saqut_core` glob'u `src/frontend/`'i dışarıda bırakır.
- **Kaynak ve tanı:** `SourceFile` (UTF-8, BOM atılır, satır tablosu; CRLF/LF/tek CR) ve `SourceSpan` (dosya, bayt aralığı).
  Satır/sütun gerektiğinde hesaplanır, 1 tabanlı, sütun bayt sayısıdır. `Diagnostic` = şiddet + kararlı `DiagnosticCode`
  (testler mesaja değil koda bakar) + konum + mesaj + öneri; `DiagnosticSink` sınırı 100'dür, aşılınca bir not ekler ve durur.
- **Kayıpsız token:** `Lexer` boşluk ve yorumları trivia token'ı olarak tutar; token'ların birleşimi kaynağı birebir verir.
  Hatalı sözcük `TokenKind::Error` olur, her çağrı en az 1 bayt ilerler. `>` her zaman tek karakterli, `joinedGreater` bayrağıyla.
- **Ayrıştırıcı:** Pratt ifade ayrıştırıcı + komut/bildirim ayrıştırıcı; ağaç tek tip `SyntaxNode`'lardan oluşur, arena'da
  tutulur, semantik bilgi taşımaz. Çocuk düzeni `SyntaxTree.h` başında yazılıdır. `Tip isim (` örüntüsü fonksiyon, aksi ifadedir.
- **Hata toleransı:** ilk hatada durmaz; `ErrorExpression/ErrorStatement` bırakır, `;`/`}`/satır başı bildirim anahtar kelimesinde
  kurtarır, aynı konumda ikinci tanı basmaz, özyineleme derinliği 256 ile sınırlıdır (aşılınca ayrıştırma dosya sonuna atlar).
  Kapsam dışı yazımlar (`switch`, `interface`, generic bildirim, dizi sabiti, `weak`, enterpolasyon...) `UnsupportedSyntax`
  verir ve atlanır; yanlış ağaç üretilmez.
- **For-each (adım 10):** `for (const|let ad : Tip in dizi) { }`; `in` aynı başlıkta `;`/`)` öncesinde ya da `Tip` sonrası `in` unutulmuş gibi görünen
  kalıp for-each sayılır, aksi klasik `for`. Düğüm `ForEachStatement/ForEachExpression` (ad, `isConst`, [tip, dizi, gövde]); eksik tip/`in`/bağlama
  ve indeksli yazım ayrı tanı verir, düğüm yine kurulur. Tip uyuşmazlığı ve `const`'a atama tip aşamasına bırakıldı.
- **Döküm:** `dumpTokens`, `dumpSyntaxTree`, `dumpDiagnostics` deterministiktir. Golden dosyaları (`tests/frontend/valid|invalid`)
  otomatik güncellenmez; `SAQUT_UPDATE_GOLDEN=1` ile elle güncellenir ve fark rapora yazılır.
- **Mutasyon:** `scripts/frontend_mutation.sh` (`SAQUT_FRONTEND_MUTATE=N`, yalnız `-DSAQUT_MUTATION_TESTS=ON`).

## 4g. Derleyici: tip denetimi ve HIR üretimi (#312)

- **Dizin:** `src/compiler/` (saqut_core'a girer, `saqutfrontend`'e bağlanır). Akış: `.sqt` → `saqutfrontend` ayrıştırıcısı → `TypeChecker`
  (ad çözümleme + tip denetimi, `TypedProgram`) → `HirEmitter` (Builder ile HeavyIR) → `hir::verify` → rc-opt → JIT (`src/driver/SqtDriver.cpp`).
  Tip hatası varsa HIR hiç üretilmez; doğrulayıcı hatası iç hata sayılır.
- **HIR üretimi dosya haritası.** `HirEmitter.{h,cpp}` yalnız parçaları kurar ve sırayla çalıştırır. Parçalar
  `src/compiler/emit/` altındadır; her sınıf yalnız kullandığı parçaların başvurusunu alır.

| Dosyalar (`emit/`) | İçerik |
|---|---|
| `EmitValues.h`, `FunctionState.h`, `EmitterContext` | değer modeli; tek fonksiyona ait bütün durum; ortak bağlam (program, Builder, konum) |
| `TypeEmitter`, `OptionalEmitter`, `ExternEmitter` | HIR tipleri, tip tanımları ve tabloları; `opt<T>` gösterimi; runtime bildirimleri |
| `FunctionDeclarations`, `ClassDeclarations`, `ReachabilityAnalysis`, `CallSiteEmitter`, `OwnedParameterAnalysis` | fonksiyon bildirimleri/kuyruk, sınıf tabloları, erişilebilirlik, std panic konumu, sahipli kurucu parametreleri |
| `CountingEmitter`, `LocalEmitter`, `ScopeEmitter`, `ParameterEmitter` | retain/release ve geçiciler; yereller; ad arama ve kapsam sonu; parametre bağlama |
| `BodyEmitter`, `GlobalEmitter` | bir gövde ve `main` sarmalayıcısı; modül değişkenleri |
| `ExpressionEmitter`, `OperatorEmitter`, `ConversionEmitter`, `CastEmitter`, `CallEmitter` | ifade yönlendirmesi, operatörler, örtük dönüşümler, `as`, çağrılar |
| `ArrayEmitter`, `MemberEmitter`, `StructEmitter`, `ConstructorEmitter`, `ObjectEmitter` | dizi, yerleşik üye, struct, kurucu gövdesi, `new`/`super`/metot çağrısı |
| `StringEmitter`, `IntrinsicEmitter`, `HandleEmitter` | string dönüşümleri, std ilkelleri, kanal/mutex/atomic |
| `ResultEmitter`, `ChoiceEmitter`, `SwitchEmitter`, `LambdaEmitter` | `Result`/`weak`, değer olarak akış, enum/`switch`, lambda |
| `StatementEmitter`, `FlowEmitter`, `LoopEmitter`, `CountedLoopEmitter`, `ForEachEmitter`, `StringLoopEmitter` | deyimler, bloklar ve yoklamalar, döngüler |
| `CellEmitter`, `CallbackEmitter`, `TransferEmitter`, `SpawnEmitter`, `LockEmitter`, `LockGuardEmitter` | geri çağrı hücreleri, `onMessage`, thread sınırı, `spawn`, `lock` ve korumalı değer |

- **Tip denetimi dosya haritası.** `TypeChecker.{h,cpp}` yalnız parçaları kurar ve geçişleri sırayla çalıştırır. Parçalar
  `src/compiler/check/` altındadır. Bağımlılık tek yönlüdür: bağlam ← `UseGraphRecorder`, `TypeResolver` ← `StandardLibrary`,
  `TypeDeclarer` ← `ModuleDeclarer`, `BodyChecker`. Tek istisna gövde denetleyicileridir (ifade, akış, çağrı, üye, thread):
  dil özyinelemeli olduğu için birbirlerine `BodyChecker` üzerinden ulaşırlar.

| Dosyalar (`check/`) | İçerik |
|---|---|
| `CheckContext`, `BodyState.h` | tanılar, program, geçerli dosya, editör yoklaması; denetlenen gövdenin bütün durumu |
| `NumericRules` | sayı sabitinin tipi ve aralığı, operatörlerin ve kısıtların kabul ettiği tipler (yeni sayısal tip buraya; `as`: `CastRules.cpp`) |
| `support/DecimalText.h` | `decimal` metninin tek okuyucu/yazıcısı (sabitler, runtime, hata ayıklayıcı, `double` → `decimal`); dil tarafı `decimalLiteral` (`NumericRules`), `roundDecimal` (`CastEmitter`) |
| `TypeResolver` (`TypeResolver.cpp`, `TypeRules.cpp`) | yazılan tipin anlamı; atanabilirlik, sınıf soyu, generic bağlama, thread sınırından geçebilme |
| `UseGraphRecorder` | gövde başına okunan modül değerleri ve çağrılar |
| `TypeDeclarer` (`TypeDeclarer.cpp`, `ClassDeclarations.cpp`) | struct, enum, sınıf ve arayüz bildirimleri |
| `ModuleDeclarer` (`ModuleDeclarer.cpp`, `FunctionDeclarations.cpp`, `ForeignDeclarations.cpp`) | modül adları, `import`, fonksiyonlar, gövdesiz imzalar, `main` |
| `StandardLibrary` | std ilkelleri ve tip üyeleri |
| `LocalScopes` | kapsamlar, kesin atama, lambda yakalamaları, kurucu yuvaları |
| `BodyChecker` | gövde giriş noktaları; alttaki denetleyicilerin sahibi |
| `ExpressionChecker` (`ExpressionChecker.cpp`, `LiteralExpressions.cpp`) | ifadeler, operatörler, adlar, dizi/struct sabitleri |
| `FlowChecker` (`Statements.cpp`, `ValueFlow.cpp`, `SwitchAndResult.cpp`) | deyimler; değer olarak akış, `yield`, `switch`, opt ve `Result` |
| `CallChecker` (`CallChecker.cpp`, `GenericCalls.cpp`, `IntrinsicCalls.cpp`, `LambdaArguments.cpp`) | çağrılar, generic, std ilkelleri, lambda |
| `MemberChecker` (`MemberChecker.cpp`, `ObjectChecker.cpp`) | üye erişimi, metot çağrısı, `this`/`new`/`super`, erişim düzeyi |
| `ThreadChecker` (`ThreadChecker.cpp`, `SyncAndSharing.cpp`) | kanal, `spawn`, `mutex`, `atomic`, `lock`, `shared<T>`, thread'den global |

- **İki aşama (`Compiler.h`):** `checkProgram(SourceSet, DiagnosticSink)` (`Check.cpp`) kaynakları, sözdizimi ağaçlarını,
  modülleri, `TypedProgram`'ı, tip tablosunu ve tanıları birlikte sahiplenen `CheckedProgram` döndürür (taşınabilir).
  `emitProgram(const CheckedProgram &, DiagnosticSink &)` (`Emit.cpp`) yalnız hatasız sonucu alır, sonucu değiştirmez
  (std panic konumu kümesi emitter'ındır: `emit/CallSiteEmitter.cpp`).
- **Tipler (`TypeTable`):** bileşik tip düğümleri programa aittir ve onunla ölür; emitter kendi tiplerini denetimin
  tablosunun üstüne ayrı bir tabloya yazar.
- **Kaynak kancası:** `driver::ModuleLoader` içeriği bir `SourceReader`'dan alır (varsayılan disk); bir yol bir kez sorulur.
- Birim testi: `tests/compiler/main.cpp` (`saqut-compiler-tests`, ctest adı `compiler`).
- **Kapsam (M1):** fonksiyon, parametre, yerel `let`/`const`, `int uint long ulong byte double bool string`, aritmetik/karşılaştırma/mantık, `if`/`while`/`for`,
  `break`/`continue`/`return`, string `+ == !=`, `as` (tamsayı↔tamsayı, tamsayı→double), yerleşik `print(string)` ve `print(int)`.
  Örtük dönüşüm yok; bağlamsız sabit `int`/`double`, bağlam tipi veriyorsa bağlam kazanır (#309 tur 3). Kapsam dışı yapılar `NotSupportedYet` verir.
- **Değer modeli (RC):** ifade sonucu `Plain` (sayı/bool), `Borrowed` (literal, parametre, yerel) ya da `Owned` (+1 geçici: birleştirme, çağrı sonucu) olur.
  Kurallar `emit/CountingEmitter.cpp` ve `emit/LocalEmitter.cpp`'de: ödünç değer yerele yazılmadan önce retain (rule 6), atamada yeni al → yaz → eskiyi bırak (rule 11), kapsam sonu / `break` /
  `continue` / `return` o noktaya kadar bildirilmiş string yerelleri bırakır (rule 7, 8, 12), ödünç dönüş retain edilir (rule 9), sahipli geçici tüketildikten
  sonra bırakılır (rule 3, 5). `&&`/`||` bloğu böldüğünde önceki geçiciler gizli `$` değişkene taşınır (spill).
- **Yerleşik `print`:** `print_str` / `print_i64`'e geçici elle bağlama (`int` → `i64` genişletilir); #320'de `native fn` kayıt sistemine taşınacak.
- **Çalıştırma:** `saqut main.sqt` (= `saqut run main.sqt`); çıkış kodu `main`'in `int` dönüşü (`void main` → 0), derleme hatası 1, dosya açılamazsa 2,
  panic 101, sızıntı 3. Kullanıcı `main`'i HIR'da `sqt.main` olur, JIT'in beklediği `i64 @main` onu çağıran bir sarmalayıcıdır.
- **Testler:** `tests/sqt/*.sqt` (`saqut-tests sqt`, ayrıca `saqut-tests all` içinde; yönergeler `// OUTPUT:`, `// EXIT:`, `// PANIC:`, `// ERROR: satır:sütun: error: ...`),
  `tests/sqt_cli.sh` (ctest `sqt-cli`), mutasyon: `scripts/compiler_mutation.sh` (`SAQUT_COMPILER_MUTATE=N`).

## 5. Debug

- Sözleşme backend'de yaşar, frontend doldurur. HeavyIR dil kavramlarını bilmez; sadece taşır.
- Etiketler ayrı `debug type|field|func|var` satırları; silinince indirgenmiş LightIR birebir aynı kalır (test).
- DWARF: tipler `saqut::` ad alanında; metotlar sahip sınıf kapsamında, `DW_AT_name` = görünen ad; yapay
  değişkenler yazılmaz; obj başlığı (`__rc`, `__desc`) yapay üye. `opt<T>` ayrı DWARF tipi değil.
- JIT: ORC + GDB JIT arayüzü; debug modunda büyük kod modeli (PLT stub'ı lldb `next`'i bozuyordu) + `uwtable`.
- AOT: `saqut build x.hir [-g] [-O0..3]`; `-Wl,-O0` ile linkleme (GNU ld string birleştirmesi `.debug_str_offsets`'i bozuyor).
- `.saqut_debug` v1: tip ve fonksiyon tabloları (görünen tür DWARF'a sığmadığı için).

## 5b. Sürücü (`src/driver/`)

| Dosya | İş |
|---|---|
| `HirSource.*` | `.hir` oku + doğrula, LightIR'a indir + doğrula, `@main` denetimi |
| `Execute.*` | JIT: `compileForRun` → `runCompiled` → `checkOutcome` (sızıntı, desc, çıkış kodu); `executeModule` üçü birden, süre ölçümü |
| `HirDriver.*` | `.hir` komutları (run, build, fmt, lower), `applyRcOpt` |
| `AotBuild.cpp` | object + giriş köprüsü + lld ile bağlama |
| `SqtDriver.*` | `.sqt`: yükle → denetle → üret → çalıştır |
| `ModuleLoader.*` | dosya ve import yükleme (`SourceReader` kancası) |

Test kodu `src/`te ve `saqut` ikilisinde değildir (§6).

## 6. Test altyapısı

- **`saqut-tests [all|sqt|hir]`** (`tests/runner/`; `saqut` ikilisinde test kodu ve test komutu yoktur). `all` (varsayılan):
  LightIR, heap, HeavyIR (pozitif + `neg-hir`), debug (lldb AOT+JIT, `llvm-dwarfdump --verify`), `.sqt` programları,
  yerleşik LightIR programları. Debug testleri lldb ile derlemedeki `saqut` ikilisini başlatır. Seçenekler:
  `-O0..3`, `--debug`, `--no-rc-opt`, `--dump-lir`, `--dump-llvm`, `--alloc=malloc`.

| Dosya (`tests/runner/`) | İş |
|---|---|
| `TestRunner.*` | koşucuların ortağı: alt süreç, satır/dosya yardımcıları, yönerge satırı, sayaç |
| `HirTests.*`, `RcOptTests.cpp`, `RuntimeContractTests.cpp` | `tests/hir`, `neg-hir`, `rcopt`, desc ve sahiplik tablosu |
| `SqtTests.cpp`, `SqtExpectations.*`, `SqtIrChecks.*` | `tests/sqt`: koşu, yönergeler, IR denetimleri |
| `LirFileTests.cpp`, `BackendTests.cpp`, `BackendPrograms.*` | `.lir` dosyaları, Builder ile kurulan arka uç programları |
| `HeapTests.*`, `DebugTests.*` | heap ayırıcı birim testleri; DWARF ve lldb sözleşmesi |

- ASan = ASan'lı `saqut-tests` içinde JIT koşusu (AOT kapsamda değil).
- Builder: ayrı yürütülebilir `saqut-builder-tests` (`ctest --test-dir <derleme-dizini>`; `saqut-tests` içinde koşmaz; kaynakları `tests/builder/`). Builder ile elle kurulan 5 program
  (`fib`, `structs`, `strings`, `list`, `uninit_branch`) `tests/hir/*.hir` ile aynı metni ve JIT çıktısını vermeli;
  ayrıca API'yi bozmaya çalışan testler (`tests/builder/BuilderMisuseTests.cpp`, `BuilderStructureTests.cpp`).
- Ayrıştırıcı altın testi (`ctest` içinde `parser-golden`): `tests/` altındaki `.hir` dosyalarından üretilen 6831 bozulmuş
  varyantın `saqut fmt` çıktı özetleri `tests/parser-golden/variants.txt` ile aynı kalmalı. Davranış bilerek değiştiyse
  `scripts/parser_golden.py --update <saqut>` ile yenilenir; eski ikiliyle karşılaştırma: `--compare <eski> <yeni>`.
  Yeni `.hir` test dosyası eklenince de manifest yenilenmelidir.
- Mutasyon: `scripts/rcopt_mutation.sh` (`SAQUT_RCOPT_MUTATE=1..5`) ve `scripts/builder_mutation.sh`
  (`SAQUT_BUILDER_MUTATE=1..17`; ikisi de `-DSAQUT_MUTATION_TESTS=ON` ikilisiyle, CI'da koşar). Frontend kaynaklı 12 RC kuralının mutasyon taraması frontend ile birlikte silindi (DECISIONS.md K-59).

## 7. Bilinen sınırlar

- Döngüsel referanslar bugün sızar; RC döngülerinde ne yapılacağı açık soru (`PLAN.md`).
- RC atomik değil; paylaşım yalnızca share/mutex ile (#30).
- Taşma kontrolü maliyeti: `fib(40)` kontrolsüz LightIR ~250 ms, HeavyIR ~385 ms.
- AOT çıktısı ASan'sız.
