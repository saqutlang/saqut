# HeavyIR → LightIR indirgeme tablosu

```
Frontend (OOP, sugar) → HeavyIR (.hir) → LightIR (.lir) → LLVM IR → native
```

HeavyIR bellek yönetimi, hız ve güvenlikten taviz vermez. Örtük hiçbir şey yoktur;
her maliyet IR'da görünür. İndirgeme **komut komut, yerinde açılım**dır: kontrol akışı
yeniden yapılandırılmaz. Bir HeavyIR komutundan çıkan tüm LightIR komutları onun
kaynak konumunu (`@dosya:satır:sütun`) miras alır.

Kaynak: `src/heavyir/Lower.cpp` · Runtime: `src/runtime/rt.cpp`

## Bellek düzenleri

| Tip | Bellekte | LightIR |
|---|---|---|
| `i8..i64`, `u8..u64` | değer | `iN` (işaretlilik komutta: `slt`/`ult`, `sdiv`/`udiv`, `sext`/`zext`) |
| `bool` | değer | `i1` |
| `f32`, `f64` | değer | `f32`, `f64` |
| `struct S {…}` | değer (kopyalanır, heap'e gitmez) | isimli LightIR struct'ı `S` |
| `obj O {…}` | heap: `{ i64 rc, ptr desc, alanlar… }` | `ptr` → `O.obj` düzeni |
| `string` | heap: `{ i64 rc, ptr desc, i64 len, u8 bytes[len], u8 zero[4] }` (dolgu için aşağıya bak) | `ptr` → `rt.string` |
| `array<T>` | heap: `{ i64 rc, ptr desc, i64 len, i64 cap, ptr data }` + ayrı `data` bloğu | `ptr` → `rt.array` |
| `opt<T>` (T: obj/string/array) | T ile aynı pointer, boş = `null` | `ptr` |
| `fn(…) -> T` | fonksiyon adresi | `ptr` |
| `stackref<T>` | bir `$değişkenin` çerçevedeki adresi | `ptr` |
| `bound(…) -> T` | `{ fonksiyon adresi, ortam adresi }` | `{ ptr, ptr }` (adsız struct) |
| `anyobj<T>` | `T` tablosunu taşıyan herhangi bir obj (heap, RC) | `ptr` → nesnenin kendi düzeni |

- `rc < 0` (−1): ölümsüz nesne. `string_const` literalleri **salt okunur** bellekte durur;
  retain/release onlara hiç yazmaz (yazsa segfault verir, kazara yazmayı yakalar).
- **Alias sınıfları (TBAA).** LightIR `load`/`store` isteğe bağlı sınıf taşır: `load arrayheader i64 %p`,
  `store arrayelement i32 %v, %p`. `arrayheader` dizi başlığının `len`/`cap`/`data` alanları,
  `arrayelement` veri bloğunun elemanlarıdır; ikisi asla örtüşmez (ayrı bellek bloğu). Backend sınıf başına
  bir TBAA tür düğümü (kök `saqut tbaa`) üretir; sınıfsız erişim her şeyle örtüşebilir. Yanlış sınıf tanımsız
  davranıştır. Gerekçe: TBAA, `noalias`/kapsam üstünde seçildi çünkü örtüşmeyen şey işaretçi değil bellek
  türüdür (aynı dizinin başlığı ve elemanı); `noalias` yalnız parametre çiftini ayırır, dizi başlığı/veri
  ayrımı için işe yaramaz. Dizi başlığı yükleri (`len`, `data`) `arrayheader`, eleman yükleri/yazmaları
  (`array_get/set`, `*_unchecked`, `array_push`) `arrayelement` taşır; `bytes_copy` ve drop döngüsü sınıfsızdır.
- **`func alwaysinline`.** HIR işlevinin başlığında isteğe bağlı öznitelik (`func alwaysinline i64 @f(...)`):
  LightIR'da `alwaysinline`, LLVM'de `alwaysinline`. Mekanizmadır; ne için kullanılacağını frontend seçer
  (üretilen `as` yardımcıları işaretlenir). Özyinelemeli işleve konmaz. `extern` işlevde anlamsızdır.
- **String dolgusu (L-3.11).** Her string (literal ve runtime ayırması) son baytından sonra 8 sıfır
  bayt taşır (`rt::kStringTailBytes`): NUL + 3 bayt dolgu + harf tablosunun 4 baytı (ilki "tablo
  kuruldu" bayrağı); arkasında `len / 256` adet i64 yer vardır (`runtime/letters.h`, K-87). Hiçbiri
  `len`'e sayılmaz. Gerekçe: `bytes as
  string` UTF-8'i doğrulamaz, string sonu yarım bir dizilimle (ör. yalnız `F0 9F`) bitebilir.
  Kontrolsüz kod noktası çözücü (K-77) 4 baytlık bir başlangıçta en çok 3 devam baytı okur; bu
  okuma ayırmanın içinde kalır ve sıfır baytlar devam baytı olmadığından sonuç yanlış sayı olur ama
  bellek dışına çıkılmaz. Çözücüye sınır kontrolü eklenmez. Ayırma yeri tek: `allocString`
  (`rt.cpp`); yeni string üreten her runtime işlevi onu kullanır. Mutasyon 120 dolguyu eski
  1 bayta indirir (ASan yakalar).
- `array` verisi başlıktan ayrıdır: büyüyünce sadece `data` taşınır, dizi referansı sabit kalır.
- **Tüm heap nesneleri aynı başlıkla başlar: `{ i64 rc, ptr desc }`** (string dahil).
  `desc`, tipin derleme zamanında üretilen, salt okunur **tip tanımlayıcısıdır** (`rt::TypeDesc`,
  sürüm 1): sürüm (ofset 0), tür (obj/array/string/struct), ad, boyut, drop fonksiyonu
  (referans alanı yoksa null), array için eleman tanımlayıcısı/kodu/boyutu, alan tablosu
  (ad, ofset, hedef tanımlayıcı veya ilkel kod, bayraklar). Ofsetleri LLVM DataLayout'u
  hesaplar (`offsetof`/`sizeof` LightIR sabitleri). Tanımlı her obj/struct tipinin
  tanımlayıcısı (kullanılmasa da) `desc.<Tip>` adıyla dışa açık üretilir; string'in tek
  tanımlayıcısı runtime'daki `rt_desc_string`'dir. DWARF'tan bağımsızdır.

## Sahiplik sözleşmesi (RC açık komuttur)

> Komut komut sahiplik tablosu ve frontend kuralları: **[heavyir-ownership.md](heavyir-ownership.md)** (tek doğruluk kaynağı). Aşağıdaki özet olduğu gibi duruyor.

| Durum | Kural |
|---|---|
| `obj_new`, `array_new`, `string_concat`, çağrı dönüşü | **sahipli** (+1) döner |
| fonksiyon parametresi | **ödünç** (çağıran sahipliği korur) |
| `field_get`, `array_get`, `array_get_unchecked`, `opt_unwrap`, `global_load` | **ödünç** referans verir |
| `obj_new`/`struct_new` alanları, `field_set`, `global_store`, `array_set`, `array_push`, `opt_some` | değeri **taşır** (move): sayaç değişmez |
| `copy` | asla retain etmez; struct kopyası için `retain Struct %s` |
| `field_set` / `array_set` eski değeri | bırakılmaz — önce okuyup `release` etmek frontend'in işi |
| `release` sayacı 0'a indirirse | obj/array: `rt_release_dead` (iteratif drop kuyruğu); string: `rt_free` |
| `$değişken` başlangıcı | zorunlu: sabit, `%param`, `"literal"` **veya** +1 sahipli sonuç dönen komut (`obj_new`, `array_new`, `array_new_zero`, `string_concat`, `call`) ya da `struct_new`; değişken o sahipliği alır |

## Komut tablosu

### INLINE — çağrı üretmez

| HeavyIR | LightIR açılımı | Panic |
|---|---|---|
| `add/sub/mul iN/uN a, b` | `call {T,i1} sadd.ov/uadd.ov…` + `extractvalue` + `br taşma ? panic : devam !unlikely` (`--debug`); sürüm kipinde düz `add/sub/mul`, sarar (K-80) | taşma (2), yalnız `--debug` |
| `add/sub/mul/div/rem fN` | `fadd/fsub/fmul/fdiv/frem` | — |
| `div/rem iN a, b` | `eq b, 0` → panic; `a == MIN && b == -1` → panic; `sdiv/srem` | sıfıra bölme (3) |
| `div/rem uN a, b` | `eq b, 0` → panic; `udiv/urem` | sıfıra bölme (3) |
| `neg iN a` | `--debug`: `ssub.ov(0, a)` + kontrol; sürüm: `sub 0, a` | taşma (2), yalnız `--debug` |
| `neg fN a` | `fneg` | — |
| `add_wrap/sub_wrap/mul_wrap` | `add/sub/mul` (kontrolsüz, açıkça taşmalı) | — |
| `and/or/xor`, `not` | `and/or/xor`, `xor a, -1` (bool: `xor a, true`) | — |
| `shl/shr T a, s` | `uge s, bits` → panic; `shl` / `ashr` (işaretli) / `lshr` (işaretsiz) | kaydırma (6) |
| `eq/ne/lt/le/gt/ge T` | tamsayı: `eq/slt/ult…`; float: `oeq/olt…`, `ne` = `xor(oeq, true)` (NaN ≠ her şey) | — |
| `conv` genişleme, aynı işaret | `sext` / `zext` / `fpext` / `sitofp` / `uitofp` | — |
| `conv` daraltma (`i64→i32`) | aralık kontrolü (`slt min` \| `sgt max`) + `trunc` | dönüşüm (5) |
| `conv` işaret değişimi (`i64→u64`, `u64→i64`) | `slt a, 0` kontrolü | dönüşüm (5) |
| `conv fN → iN/uN` | `oge lo` & `olt hi` (NaN dahil başarısız) + `fptosi/fptoui` | dönüşüm (5) |
| `conv f64 → f32` | `fabs > FLT_MAX` ve sonlu → panic; `fptrunc` | dönüşüm (5) |
| `conv_wrap` (tamsayı → tamsayı) | dar: `trunc`; geniş: kaynak işaretliyse `sext`, değilse `zext`; aynı genişlik: bitler aynen | — (kontrolsüz, panic yok) |
| `struct_new S {…}` | `insertvalue` zinciri (`zeroinit`'ten) | — |
| `field_get S %s, f` | `extractvalue` | — |
| `field_set S $s, f, v` | `$s = insertvalue S $s, v, i` | — |
| `field_get O %o, f` | `gep O.obj, %o, 0, i+1` + `load` — **asla çağrı değil** | — |
| `field_set O %o, f, v` | `gep` + `store` | — |
| `global T @ad` (bildirim) | modül başına bir statik LightIR global (`global.ad`), başlangıç sıfır | — |
| `global_load T @ad` | `load` (kontrol yok) | — |
| `global_store T @ad, v` | `store` (kontrol yok, RC yok) | — |
| `string_len` | `gep rt.string, 0, 2` + `load` | — |
| `bytes_find %src, %byte, %from` → i64 | `from` aralık dışıysa (işaretsiz `from >= len`) sayı 0; `memchr(data + from, byte, len - from)`; sonuç `p - data` ya da -1 (LLVM `memchr` kütüphane çağrısını tanır) | — |
| `string_letters %s` → i64 | `gep rt.string, 0, 3` + `load` | — |
| `string_set_letters %s, %n` | `gep rt.string, 0, 3` + `store` (başlık: `{rc, desc, len, letters, bytes}`; `string_new` ve çalışma zamanı string'leri -1 başlar, literal sayıyı derleme anında taşır) | — |
| `string_get %s, %i` → u8 | `uge i, len` → panic; `gep rt.string, 0, 4, i` + `load i8` (**yeni**: frontend `s[i]` için) | sınır (1) |
| `string_get_unchecked %s, %i` → u8 | `gep rt.string, 0, 4, i` + `load i8`; sınır kontrolü ve blok bölünmesi YOK (K-77) | — |
| `string_new %n` → string (+1) | `n < 0` ya da `n > 2^62` → panic (7); `rt_new(@rt_desc_string, 32 + n + 8 + (n >> 8) * 8)`; `len = n`; `memset(bytes, 0, n + 8)` | geçersiz kapasite (7) |
| `bytes_copy %dst, %dstFrom, %src, %srcFrom, %n` | tek `llvm.memcpy`; her iki taraf için string `gep rt.string, 0, 4, ofs`, `array<u8>` tarafı `load data` + `gep i8`; sınır kontrolü YOK. Gerekçe: bayt bayt döngüde her turda `data` işaretçisi yeniden yüklenir (bayt yazması başlıkla örtüşebilir), LLVM döngüyü memcpy'ye çeviremez | — |
| `string_new_uninit %n` → string (+1) | `string_new` gibi; yalnız 8 baytlık kuyruk `memset` edilir (`n` bayt sıfırlanmaz). İlk kullanım kuralı `array_new_uninit` ile aynı | geçersiz kapasite (7) |
| `array_new_uninit T %n` → array (+1) | `array_new_zero` ile aynı iki denetim (n<0, taşma, kod 7); sonra `rt_array_new_uninit` (`malloc`, len = cap = n, sıfırlama YOK) | geçersiz kapasite (7) |
| `string_set_unchecked %s, %i, %b` | `gep rt.string, 0, 4, i` + `store i8`; sınır kontrolü YOK; yalnız `string_new` sonucuna, paylaşılmadan önce | — |
| `string_const "…"` | statik global `{ -1, @rt_desc_string, len, bytes, 4 sıfır bayt }` (salt okunur) | — |
| `array_new_zero T %n` | `n < 0` → panic; `umul.ov(n, sizeof T)` taşarsa panic (ikisi de konumlu, kod 7); sonra `rt_array_new_zero` (aşağıda) | geçersiz kapasite (7) |
| `array_len` | `gep rt.array, 0, 1` + `load` | — |
| `array_get T %a, %i` | `uge i, len` → panic (negatif indeks de yakalanır); `load data` + `gep T` + `load` | sınır (1) |
| `array_set_unchecked T %a, %i, %v` | `load data` + `gep T` + `store`; sınır kontrolü ve blok bölünmesi YOK; eski değer bırakılmaz (yalnız RC'siz eleman) | — |
| `array_get_unchecked T %a, %i` | `load data` + `gep T` + `load`; sınır kontrolü ve blok bölünmesi YOK (K-77) | — |
| `array_set T %a, %i, %v` | sınır kontrolü + `gep` + `store` | sınır (1) |
| `array_pop T %a` | `len == 0` → bounds paniği (konumlu); elemanda referans varsa son eleman yüklenip `release`; `len - 1` başlığa yazılır (`arrayheader`) | sınır (1) |
| `array_push_reserved T %a, %v` | `array_push` ile aynı, `len == cap` karşılaştırması ve büyütme dalı YOK (blok bölmez) | — |
| `array_fill T %a, %i, %v` | `gep data, i` + `store` (sınıf `arrayelement`); başlık okunmaz/yazılmaz | — |
| `array_set_len T %a, %n` | `store n` → `arr.len` (sınıf `arrayheader`) | — |
| `array_reserve T %a, %n` | `rt_array_reserve(a, n)` (kapasite yetiyorsa hiçbir şey yapmaz) | — |
| `array_push T %a, %v` | hızlı yol inline: `len == cap` ise **soğuk** blokta `rt_array_grow`; `store` + `len++` | — |
| `retain O/array` | `load rc` + `add 1` + `store` | — |
| `retain string` | `rc >= 0` ise `rc + 1` (ölümsüze dokunulmaz) | — |
| `release O/array/string` | `rc - 1` + `store`; 0'a inerse aşağıdaki iki satır (string: önce `rc >= 0` kontrolü) | — |
| `release O/array/string` → 0 | ayrı blokta `call rt_release_dead(x)` (tüm heap türleri aynı yol) | — |
| `init T $x, v` | `store` (alloca'ya ilk yazma; `uninit` değişkende alloca'ya başlangıçta hiçbir şey yazılmaz — sadece debug modunda sıfırlanır) |
| `retain/release opt<T>` | `ne null` ise T için aynı açılım | — |
| `retain/release S` (struct) | ref içeren her alan için `extractvalue` + aynı açılım | — |
| `opt_none` / `opt_some` | `null` / aynı pointer | — |
| `opt_is` | `ne ptr %o, null` | — |
| `opt_unwrap` | `eq null` → panic; aynı pointer | boş opt (4) |
| `fn_ref`, `call`, dolaylı `call` | fonksiyon adresi, `call`, dolaylı `call` | — |
| `br`, `ret`, `unreachable` | birebir | — |

### `dec` (K-138; `src/heavyir/LowerDecimal.cpp`)

`dec`: 10^18 ölçekli i128, 16 bayt ve 16 bayt hizalı. Sabit, `dec` beklenen yerde düz sayı olarak
yazılır (`19.9`); `double`'dan geçmez, 18'den uzun kesir ve sığmayan değer ayrıştırma hatasıdır.
`opt<dec>`, `channel<dec>`, `atomic<dec>` yoktur (`opt` yalnız referans sarar; kanal yuvası 64 bit,
`dec` o yuvaya giden `ref_bits`'e kabul edilmez).

Aşağıdaki panic'ler **her kipte** vardır. LightIR'ın `dadd/dsub/dmul/ddiv/dneg` komutları
denetimsizdir (sığmayan sonuç alt 128 bit; `ddiv` sıfır böleni `sdiv` gibi tanımsız); HeavyIR onları
üretmez.

| HeavyIR | LightIR açılımı | Panic |
|---|---|---|
| `add/sub dec` | `intrinsic sadd.ov/ssub.ov` (`{dec, i1}`) | decimal overflow (16) |
| `neg dec` | `ssub.ov(0, a)` | decimal overflow (16) |
| `mul dec` | `intrinsic dmul.ov`: i256 çarpım, 10^18'e sıfıra doğru bölme, i128'e sığma | decimal overflow (16) |
| `div dec` | `eq b, 0` → panic; `intrinsic ddiv.ov`: i256 `(a * 10^18) / b`, sığma | sıfıra bölme (3), taşma (16) |
| `rem dec` | `eq b, 0` → panic; ham `srem` (işaret bölünenin); ham bölen -1 ise sonuç 0 | sıfıra bölme (3) |
| `eq…ge dec` | işaretli `icmp` | — |
| `conv iN/uN → dec` | `sext`/`zext` i128 + `inttodec` (her tam sayı sığar) | — |
| `conv dec → iN/uN` | `dectoint` i128 + `smax`/`smin` + `trunc`: kesir atılır, sığmayan sınıra yapışır | — |
| `conv f64 → dec` | `rt_f64_to_dec`: `double`ın en kısa metnindeki sayı (`0.1` → `0.1`), 18 haneden sonrası kesilir; NaN, sonsuz, sığmayan → panic | dönüşüm (5) |
| `conv dec → f64` | `rt_dec_to_f64` (doğru yuvarlanmış) | — |
| metne / metinden | `call_runtime string @rt_dec_to_string(dec)`, `call_runtime bool @rt_string_to_dec(string, stackref<dec>)` (başarısızsa `false` ve 0) | — |

### RUNTIME — extern çağrı (`src/runtime/rt.cpp`)

| HeavyIR | Runtime |
|---|---|
| `obj_new` (bellek) | `rt_new(desc.O, sizeof(O.obj))` — rc = 1 ve desc yazılı döner |
| tüm serbest bırakmalar | `rt_release_dead` içinde runtime (`rt_free`); üretilen kod hiç `rt_free` çağırmaz |
| tüm panic'ler | `rt_panic(kod, dosya, satır, sütun)` — `cold noreturn`, panic blokları fonksiyon sonunda |
| `string_concat` | `rt_string_concat` |
| `string_eq` | `rt_string_eq` |
| `array_new` | `rt_array_new(desc.array.T, kapasite)` — eleman boyutu tanımlayıcıdan |
| `array_new_zero` | `rt_array_new_zero(desc.array.T, n)` — `calloc` ile sıfırlı veri bloğu (döngü yok), len = cap = n; n = 0 → veri bloğu yok |
| sayacı 0'a inen obj/array | `rt_release_dead` — iteratif drop (aşağıda) |
| `array_push` (büyütme) | `rt_array_grow(dizi)` (sadece `len == cap` iken, soğuk blokta) |

### İteratif drop (`rt_release_dead`, `src/runtime/rt.cpp`)

Sayacı 0'a inen nesnenin `rc` alanı **sıradaki ölü nesne pointer'ı** olarak yeniden kullanılır
(intrusive liste, ek ayırma yok). Thread-local `drop_list` + `draining` bayrağı:

1. İlk `rt_release_dead` nesneyi listeye ekler ve boşaltma döngüsünü başlatır.
2. Döngü listeden bir nesne alır, `desc->drop`'u çağırır (varsa), array ise veri bloğunu ve
   sonra nesneyi `rt_free` ile verir.
3. `drop` fonksiyonunun alan `release`'leri yeni ölüler doğurursa, iç içe `rt_release_dead`
   çağrıları `draining` açık olduğu için **sadece listeye ekler** ve döner.

Stack derinliği zincir uzunluğundan bağımsızdır. Ölçüm: 10 000 000 düğümlü liste
`ulimit -s 256` (ve 256 KB stack'li thread) ile taşmadan bırakılır (`tests/hir/list_big.hir`).
Liste şimdilik thread'e yereldir; goroutine'ler gelince goroutine bağlamına taşınacak (kodda not var).

### Otomatik üretilen `drop` fonksiyonları (`internal noinline cold`)

Birbirlerini **çağırmazlar**; sadece alanları/elemanları release eder. Nesnenin belleğini runtime verir.

| Fonksiyon | Gövde |
|---|---|
| `drop.<Obj>(p)` | ref içeren her alan için `release` (ref alanı yoksa üretilmez, `desc.drop = null`) |
| `drop.array.<T>(p)` | her elemanı `release` (T ref içermiyorsa üretilmez) |

## Blok bölünmesi ve `$değişkenler`

Kontrollü komutlar (taşma, sınır, unwrap, release…) bloğu böler; kontrol sonrası kod yeni
bir segmentte (`blok.1`, `blok.2`…) devam eder. LightIR'da `%geçiciler` blok-yereldir, bu yüzden:

- Tanımı ile bir kullanımı arasında bölen komut bulunan HeavyIR `%geçicisi`, LightIR'da bir
  `$değişkene` indirilir.
- Bir komutun kendi açılımı içinde bölünmeyi aşan değerler (`$c1`, `$c2`…) aynı şekilde taşınır.

Bunlar LLVM'de `alloca` olur ve mem2reg/SROA (`-O1` ve üstü) tarafından sıfır maliyetle
register'a çevrilir. `-O0`'da saf kalır (debug için).

## Geç başlatılan değişkenler (`uninit` + `init`)

`var T $x = uninit` başlangıç değeri vermeden bildirir; ilk atama `init T $x, v` ile yapılır
(`v` taşınır, eski değer olmadığı için hiçbir şey release edilmez). Yalnızca başlangıç değeri
olamayan tiplerde izinlidir: `obj`/`string`/`array` ve referans alanlı `struct`. Verifier CFG
üzerinde **kesin atama analizi** yapar; her program noktasında her `uninit` değişken için durum
KESİN-BAŞLATILMAMIŞ (U), KESİN-BAŞLATILMIŞ (I) ya da BELKİ (M) dir:

| İşlem | Geçerli durum |
|---|---|
| `init` | yalnızca U |
| okuma (operand olarak), `$x = …` ataması, `retain`/`release`, `field_set` | yalnızca I |
| `ret` anında | U veya I (M hata). I ise release etmiş olmak frontend'in işidir (sızıntı testi yakalar) |

M durumunda hata mesajı hangi yolun başlatmadığını söyler (`'else' dalında başlatılmamış`).
Döngüde `init` başlık bloğunda U ile I birleşip M olduğundan hata verir.

## rc-opt (HeavyIR RC optimizasyon geçişi)

`src/heavyir/RcOpt.cpp`. -O1 ve üstünde çalışır, -O0'da çalışmaz; `--no-rc-opt` kapatır. LLVM sayaç işlemlerini sıradan load/store olarak
görür ve sahiplik anlamını bilmez; bu yüzden elenme HeavyIR'da yapılır. **Tutucudur**, üç kural (A, B, C), yalnızca aynı blok içinde (C'nin tek istisnası aşağıda):

| Kural | Desen | Sonuç |
|---|---|---|
| A (bitişik çift) | `retain T x` hemen ardından `release T x` | ikisi silinir |
| B (güvenli aralık) | `retain T x` … `release T x`, arada yalnızca aritmetik (add/sub/mul/div/rem/neg, `*_wrap`), karşılaştırma, `field_get`, `array_get`, `array_get_unchecked`, `array_len`, `string_len`, `string_get`, `string_get_unchecked`, `copy`, `opt_is` | ikisi silinir |

Arada `call`, `call_indirect`, herhangi bir `release`, `retain`, `field_set`, `array_set`, `array_push`, `init`, terminator
ya da başka herhangi bir komut varsa çift silinmez. `x` bir `$değişkense` ve aralıktaki bir komut ona yazıyorsa
(`dest`; örn. `$x = copy …`) çift silinmez (release başka bir değeri bırakırdı). Testler: `tests/rcopt/*.hir` (A/B pozitif,
call/field_set/başka release/$değişken yazımı/farklı değer/bloklar arası negatif), her `tests/hir` programı için açık/kapalı
eşdeğerlik, `scripts/rcopt_mutation.sh` içinde rc-opt mutasyonları (`SAQUT_RCOPT_MUTATE`).

### Kural C: son kullanımda taşıma (`src/heavyir/RcOptMove.cpp`, DECISIONS.md K-110)

`retain A … release V` çifti, A ile V aynı işaretçiyi adlandırıyorsa (A, V'nin kendisi ya da `opt_unwrap`/`opt_some`/`copy`
zinciriyle takma adı) silinir; V'nin tuttuğu pay A'nın taşıyan kullanımıyla gider. Koşullar (hepsi gerekli):

| Koşul | Neden |
|---|---|
| retain ile release arasında yalnızca sayacı düşüremeyecek komutlar var: aritmetik, karşılaştırma, `field_get`/`array_get`/`array_len`…, `opt_*`, `copy`, `conv`, `field_set`, `array_push`/`array_set`, `obj_new`/`struct_new` | aralıkta sayaç bir eksiktir; `release`, `call`, `array_pop` gibi komut nesneyi erken öldürebilir |
| aralıkta V ve takma adları ne okunur ne yazılır (A'nın taşıyan kullanımı hariç) | silinen release başka bir değeri bırakmasın; sayaç bir eksikken V'den okuma olmasın |
| A'nın en çok bir taşıyan kullanımı var (`array_push`, `field_set` değeri, `array_set`/`array_fill` değeri, `obj_new`/`struct_new` alanı, `init`, `ret`, `global_store`, `ref_store`) | retain tek bir kullanımın payını ödüyordu |
| release V'nin son kullanımıdır: aynı blokta ondan sonra V (ya da eski bir takma adı) kullanılmaz; V `$değişken` ya da parametreyse hiçbir yolda yazılmadan önce okunmaz | silinen çiftten sonra V'nin payı yoktur |
| V adresi alınmış (`var_ref`) bir `$değişken` değil | takma ad analizi görmez |

Bu kuralın tek "aynı blok" istisnası: release retain'in bulunduğu bloğun **her** ardılında ilk komutsa (ardıl yalnızca o bloktan
ulaşılır, öncesinde yalnızca sayacı düşürmeyen ve V'ye dokunmayan komutlar vardır) ve A'nın taşıyan kullanımı varsa, retain ve
bütün bu release'ler silinir (`list.push(member)`: kapsam sonu release'i `if`'in iki kolunda ayrı bloktadır). Taşıyan kullanımı
olmayan bloklar arası çift hâlâ silinmez (`n_across_blocks.hir`). Genel bloklar arası eleme PLAN.md P3'tedir.
Kural C mutasyonları: 6 (aralıkta V okunur/yazılır), 7 (aralık hiç denetlenmez), 8 (release'ten sonra V okunur), 9 (A birden çok
taşınır). Testler: `tests/rcopt/c_*.hir` (pozitif), `tests/rcopt/n_c_*.hir` (negatif), `tests/hir/rc_move_*.hir` (çalışır).

## Güvenlik özeti (kapatılamaz)

| Durum | Davranış | Panic kodu |
|---|---|---|
| tamsayı taşması (`add/sub/mul/neg`) | `--debug`: panic; sürüm: sarar (K-80); her kipte sarması istenen yerde `*_wrap` | 2 |
| sıfıra bölme, `INT_MIN / -1` | panic | 3 |
| daraltan / işaret değiştiren / float→int dönüşüm sığmazsa | panic; kontrolsüz dönüşüm komutu yok | 5 |
| dizi sınırı (negatif dahil) | panic; kontrolsüz erişim komutu yok | 1 |
| boş `opt_unwrap` | panic | 4 |
| kaydırma ≥ bit genişliği | panic | 6 |
| null | sadece `opt<T>`; düz obj/string/array asla null değil (verifier) | — |
| başlatılmamış alan | `struct_new`/`obj_new` tüm alanları ister (verifier) | — |

Panic çıktısı: `panic: <mesaj> at <dosya>:<satır>:<sütun>`, çıkış kodu 101.

## Yığın referansları (`stackref`, `bound`; DECISIONS.md L-5.8)

Lambda'nın mekanizması. Backend lambda bilmez: yalnız "bir `$değişkenin` adresi" ve "fonksiyon + ortam adresi"
vardır. Heap yok, RC yok.

| HeavyIR | Anlam | LightIR açılımı |
|---|---|---|
| `%r = var_ref T $x` | `$x`'in adresi, tip `stackref<T>` | `$x` çerçeve yuvasına iner (`alloca`, giriş bloğunda); adres bir `$x.addr` değişkeninde durur. `$x`'in her okuması `load`, her yazması `store` olur |
| `%v = ref_load T %r` | hedefin değeri (ödünç) | `load T, %r` |
| `ref_store T %r, %v` | hedefe yazar (eski değer bırakılmaz) | `store %v, %r` |
| `%b = bind fn(stackref<E>, P…) -> R %f, %env` | `bound(P…) -> R`: ortam (`E` değeri) bu komuta ait bir çerçeve yuvasına yazılır | `alloca E` + `store` + `{ %f, yuva }` |
| `call_bound R %b(P… args)` | `%b`'nin fonksiyonunu ortam adresi ilk argüman olarak çağırır | `extractvalue` ×2 + dolaylı `call` |

**Kaçamama kuralı (verifier):** `stackref`, `bound` ve bunlardan birini alan olarak taşıyan struct **stack-bound**
tiptir. Stack-bound değer yalnız `%geçici`de, parametrede, çağrı argümanında ve struct değerinin içinde bulunur.
Yasak olanlar: dönüş tipi (fonksiyon ve `fn`/`bound` tiplerinde), `$değişken`, obj alanı, dizi elemanı, `opt`
(zaten yalnız ref sarar), `ref_store` ile yazılan değer, `extern` fonksiyon parametresi (C kodu adresi saklayabilir).
`var_ref` yalnız başlangıç değeri olan (`uninit` olmayan) ve tipi stack-bound olmayan `$değişkene` uygulanır.

Neden yeterli: her yuva (`$değişken` ya da `bind` yuvası) fonksiyonun tüm çağrısı boyunca yaşar. Bir stack-bound
değer çerçevesinden ancak dönüşle, heap'e yazılarak ya da daha yaşlı bir çerçevedeki yuvaya yazılarak kaçabilir;
üçü de yasak. Çağrı argümanı yalnız daha genç (daha kısa yaşayan) çerçevelere gider.

`bind`'in ortamı struct'tır ve TypeDesc'i de üretilir; `stackref`/`bound` alanlarının tip kodu `CODE_VOID`'dir
(runtime bu struct'ları hiç görmez: heap'e çıkamazlar). Debug modunda adresi alınan `$değişken` DWARF'ta
`dbg.declare` ile yuvasına bağlanır. Test: `tests/hir/stack_ref.hir`, ret/değişken/obj alanı/dizi/opt/extern/
`ref_store`/`bind`/`call_bound` ihlalleri `tests/neg-hir/`.

### Lambdanın açılması (backend, `src/backend/CallbackInlining.cpp`)

LLVM inliner'ı çağıranı bir kez gezer; parametre üzerinden yapılan çağrı ancak geri çağrıyı alan fonksiyon
açıldıktan sonra doğrudan çağrıya döner, yani o gezintiden sonra. Yeniden gezip gezmeyeceği bir sezgidir.
Bu yüzden `-O2`/`-O3`'te (`--debug` hariç) boru hattının erken sadeleştirme noktasında, `{fonksiyon, ortam}`
çifti geçen modüllerde:

1. Bilinen bir çift alan her çağrı `alwaysinline` işaretlenir ve açılır (std ve kullanıcı fonksiyonu fark etmez).
2. Çiftten yapılan dolaylı çağrının hedefi doğrudan yazılır ve o da `alwaysinline` olur. Lambda içinde lambda
   varsa tur yinelenir (en çok 8).
3. Özyinelemeli (çağrı ya da `fn_ref` ile kendine dönen) fonksiyon hiç zorlanmaz; oradaki açma LLVM'e kalır.
4. Zorlama bütçelidir (boyut: çağrılanın, içine zorlananlarla birlikte LLVM komut sayısı). `kFreeSize` (48)
   ve altı her zaman açılır. Üstü, çağıran başına `kCallerBudget` (600) ve modül toplamında başlangıç boyutu +
   `kModuleGrowthFloor` (200) ile sınırlıdır; aşan çağrı işaretlenmez, karar LLVM'indir. Çağrılanlar
   çağıranlardan önce, modül sırasıyla işlenir (sonuç her derlemede aynı). Sabitlerin gerekçesi: bütçesiz
   hâlde her katta iki lambda geçiren 9 katlı zincir 12,8 s derleniyordu (~108 bin IR satırı); bu değerlerle
   ~2300 satır. std üyeleri (`map` vb.) K-83 gereği bütçe dışıdır.
5. Değişen çağıranlar, vektörleştiriciden önce ikinci bir fonksiyon sadeleştirmesinden geçer.

Çift geçmeyen modülün kodu değişmez. Test: `tests/sqt/callback_inlined*.sqt` (`NO_CALLS`),
`callback_inlining_{budget,recursion}.sqt` (`MAX_IR_LINES`), `tests/sqt_cli.sh`.

**`defer` (K-191):** gövde, yakalayan lambda gibi ayrı bir `bound() -> void` fonksiyonudur (tutulan yereller `stackref`, sayaç yok). Ulaşılınca `rt_defer_push(bound)` onu thread'in listesine yazar; her olağan çıkışta `rt_defer_pop()` ve ardından doğrudan `call_bound` üretilir. Panic'te runtime listede kalanları ölü yığının üstünde çağırır (kareler duruyor, unwind yok). Runtime türü `BOUND` iki işaretçidir; backend `defer` diye bir şey bilmez.

## Fonksiyon tabloları ve düzen önekleri (`fntable`, `anyobj`; DECISIONS.md L-7.5–7.9)

Sınıfların mekanizması. Backend sınıf, kalıtım, `virtual` ya da interface bilmez (DECISIONS.md K-42); bunların anlamı ve
kuralları frontend'dedir. HIR'da üç şey vardır:

- **Düzen öneki:** `obj Dog : Animal { … }` yalnız "Dog'un ilk alanları Animal'ın alanlarıyla birebir aynı" demektir
  (ad, tip, sıra; verifier). Böylece bir `Dog` referansı `Animal` olarak okunabilir.
- **Fonksiyon tablosu:** `fntable Speaker { speak: fn() -> string }` slot imzalarıdır (alıcı hariç).
  `fntables Dog { Animal.virtual: [@Dog.sound], Speaker: [@Dog.speak] }` bir obj'nin taşıdığı tablolardır; her
  fonksiyonun ilk parametresi alıcıdır ve tipi o obj ya da öneklerinden biridir. Önek tabloları alt tipte **ilk sırada,
  aynı düzende** bulunur; alt tip bir slotu değiştirmezse önekteki fonksiyonu yazar.
- **`anyobj<T>`:** `T` tablosunu taşıyan herhangi bir obj referansı. Null olamaz (`opt<anyobj<T>>` olabilir); RC ve drop
  obj ile aynıdır (başlık ortak, drop nesnenin kendi desc'inden).

| HeavyIR | Anlam | LightIR açılımı |
|---|---|---|
| `%b = ref_bits T %x` / `%r = bits_ref T %b` | referans (obj, string, array, anyobj ya da bunların opt’u) ↔ `i64`; kavramsız bit dönüşümü | `ptrtoint` / `inttoptr` |
| `%a = obj_view Animal %dog` | aynı referans, önek tipiyle (yalnız yukarı) | aynı `ptr` |
| `%s = anyobj_from Speaker %dog` | aynı referans, `anyobj<Speaker>` tipiyle | aynı `ptr` |
| `call_table R T.slot %x(args)`, `%x` obj | alıcının desc'indeki tablo; konumu sabit (öneklerde aynı) | `load desc` + `load tables` + `load functions` + `load fn` + dolaylı `call` |
| `call_table R T.slot %x(args)`, `%x` `anyobj<T>` | tablo desc'te şekil kimliğiyle aranır | `call rt_table_functions(x, @fntable.T)` + `load fn` + dolaylı `call` |

TypeDesc **sürüm 2**: sonuna `tableCount`, `tables` eklendi; `tables[i] = { şekil kimliği, fonksiyon dizisi }`. Şekil
kimliği `fntable.<Ad>` adlı salt okunur global'in adresidir. Verifier kuralları: önek yalnız obj'de, zincir döngüsüz,
alanlar birebir; tablolar yalnız obj'de, bir tablo iki kez yok, fonksiyon sayısı = slot sayısı, imza = slot imzası +
alıcı (o obj ya da öneki; **alt tipi değil**); `obj_view` yalnız önek zincirinde yukarı; `anyobj_from` ve `call_table`
yalnız tabloyu taşıyan alıcıda. Downcast komutu yoktur. Neden güvenli: fonksiyon her zaman alıcının kendi tablosundan
okunur ve o tablodaki her fonksiyon alıcının gerçek tipini (ya da öneklerini) kabul eder.
TypeDesc **sürüm 3**: `reserved` alanı `flags` oldu (yerleşim aynı, 80 bayt); `TYPEDESC_MAY_CYCLE = 1` bayrağını döngü
analizi (`CycleAnalysis`) somut obj ve dizi tiplerine yazar. Sayaç kelimesinin bayrak bitleri için `rt.h` başı ve ADR-5.
**`ref_bits` / `bits_ref` (AK-1.2):** bir referansı (obj, string, array, `anyobj`) tek bir `i64` olarak taşımak içindir;
çalışma zamanı sayıyı yorumlamadan saklar (ör. aktör posta kutusu, runtime opak bir değer tutar). Sayaç değişmez: sayıyı
saklayan taraf payını önce `retain` ile alır, sayıdan geri dönen referansı bırakan `release` eder. Doğrulayıcı yalnız
tipleri denetler (operand/sonuç `i64`, tip bir referans tipi). Test: `tests/hir/ref_bits.hir`, ihlaller
`tests/neg-hir/ref_bits_*`, `bits_ref_*`.
Test: `tests/hir/fn_tables.hir`, ihlaller `tests/neg-hir/table_*`, `obj_view_down`, `anyobj_from_missing`, `call_table_*`.

**Tutamaçlar (`atomic_rc`, TypeDesc sürüm 4):** `obj Ad atomic_rc { … }` birden çok thread'den sayılan bir runtime
nesnesidir (`channel<T>`, `mutex<T>`, `atomic<T>`; ADR-9/6). `retain`/`release` dalsız `rt_handle_retain` /
`rt_handle_release` çağrısıdır; `obj_new` ile kurulamaz (doğrulayıcı). Nesneyi ve işlemleri runtime verir
(`call_runtime @rt_channel_*`, `@rt_mutex_*`, `@rt_atomic_*`, tutamaç ve değer `ref_bits` ile `i64`). Desc'inde
`TYPEDESC_HANDLE = 2` bayrağı vardır: döngü toplayıcı ve gönderim denetimi içine bakmaz; kendisini taşıyan alınmamış
mesajlı kanal program sonuna kadar kalır (K-126/4).
`ch.length` / `ch.capacity` de `call_runtime @rt_channel_length` / `@rt_channel_capacity` olur (ilki kanal kilidi altında,
kapasiteyle sınırlı okur; ikincisi değişmeyen alanı okur). `length` yalnız okunduğu anda doğrudur.

**Donmuş değerler (`shareable`, ADR-9/5):** modül düzeyinde `shareable T` (obj ya da dizi tipi), bu tipin `share` ile
dondurulmuş değerinin olabileceğini söyler; frontend her `share` noktasında tipten ulaşılan bütün obj ve dizi tiplerini
yazar. Donmuş grafın her düğümünün ve string'inin sayaç kelimesi `işaret biti | grup adresi`dir (`-1` ölümsüz kalır).
Yalnız `shareable` tiplerin `retain`/`release`'i işarete bakar (`rc < 0` → `rt_frozen_retain` / `rt_frozen_release`);
modülde `shareable` varsa string'inkiler de `rc < 0 && rc != -1` dalını taşır. `shareable` içermeyen modülün üretilen
kodu bu mekanizma yokmuş gibidir. Grup sayacı atomiktir; sıfırda graf döngüleriyle birlikte bırakılır.

## Dizi döngüsü sürümleme (`src/backend/ArrayLoopVersioning.*`)

Yalnız `-O2`/`-O3`, `--debug` olmadan; LLVM boru hattında vektörleştiriciden hemen önce.

- **Parçalanan döngü biçimleri** (`src/compiler/emit/CountedLoopShape.cpp`; yoklama 4096 adımda bir): `for`'da sayaç `<`,
  `<=`, `>`, `>=` ile sabit, yerel ad ya da `a.length` sınırına, sabit adımla (`+=`/`-=`) gider; `while`'da `<` ve adım 1.
  `a.length` sınırı yalnız gövdede çağrı, iç döngü ve `a`'ya atama yoksa (boy değişemez). `<=`, `>=`, 1'den büyük adım:
  döngünün önünde "sayaç sınıra varmadan saramaz" sınanır, tutmazsa döngü yazıldığı gibi (her adımda yoklamalı) koşar;
  gövde iki kez üretildiği için bu biçimlerde de gövde çağrısız ve iç döngüsüz olmalı.
  `--debug` derlemesinde yalnız eski biçimler (`<`, adım 1, sabit ya da yerel ad) parçalanır: iki kez üretilen gövde
  bir breakpoint'e iki yer verirdi.
- **Aday:** en içteki döngü; içinde çağrı, `volatile`/atomik erişim (yoklama), sınıfsız ya da `arrayheader` store yok.
  Böyle bir döngü sürerken hiçbir dizinin boyu ve veri adresi değişemez (yeşil thread'ler yalnız yoklamada araya girer).
- **Denetim:** `index u>= length → panic`; `index` döngü sayacının doğrusal işlevi (sabit adım), `length` döngüde değişmez.
- Döngüdeki **her** sınır denetimi kanıtlanabiliyorsa sürümlenir; biri kalacaksa döngü olduğu gibi kalır.
- `if` içindeki başlık okuması, işaretçi parametre, çağrı ya da yükleme sonucuysa (tanımsız olamaz) öne alınır.
- **Kanıt (döngünün önünde):** başlık okunan dizi işaretçileri boş değil; başlıklar bir kez okunur; her denetimin ilk ve
  son indeksi `[0, length)` içinde (32 bit indekste ayrıca `<= INT32_MAX`, sarma olmaz). Adım sayısı SCEV'den; o
  bilemezse latch'in `next < bound` biçiminden (`bound <= MAX - adım + 1` şartıyla).
- **Sonuç:** kanıt tutarsa denetimsiz ve başlığı önden okunmuş kopya, tutmazsa yazıldığı gibi döngü. Denetim hiçbir
  zaman silinmez: sınır dışına çıkan program aynı erişimde, aynı etkilerden sonra panic verir.

## Bilinen sınırlar

- **Döngüsel referanslar sızar.** RC döngülerinde ne yapılacağı açık soru (`PLAN.md`). Örn. `A.next = B`, `B.next = A`
  sonra ikisi de bırakılırsa sayaçlar 0'a inmez.
- **RC atomik değil:** nesneler isolate'e yereldir. İsolate'ler arası paylaşım henüz yok;
  gelecekte `share` = atomik RC + derin dondurma (DECISIONS.md K-29–#30); düzen (`rc` ilk alan) atomik sayaca geçişi engellemez.
- **Referans içeren `struct` `$değişkenleri`** `zeroinit` ile başlayamaz; `struct_new` başlangıcı
  ya da `var T $x = uninit` + `init` kullanılır (aşağıda "Geç başlatılan değişkenler").
- **Taşma kontrolü maliyeti:** `fib(40)` kontrolsüz LightIR'da ~250 ms, HeavyIR'da ~385 ms
  (`*.with.overflow` bazı dönüşümleri engelliyor). Kontrol yalnız `--debug` kipindedir (K-80).

## Isolate globals (B4)

Module-level variables live in a block owned by the isolate (`Isolate::globals`), one LightIR struct with a field per
global, so every offset is a compile-time constant. `@main` starts with `rt_isolate_globals(sizeof(block))`, which
allocates the zeroed block once. Generated code finds it from the stack pointer: `sp & ~(kStackAlignBytes - 1)` is the
thread record, its second word is the isolate, the isolate's first word is the block. The stack pointer is read with a
pure inline-asm `movq %rsp`; the two record loads carry the alias class `isolaterecord` and the global accesses
`isolateglobal`. The classes never overlap, so the optimizer hoists the pointer chain out of loops and keeps a hot
global in a register (bench/global_counter.sqt: 73.9 ms before, 76.2 ms after, +3.1%).
