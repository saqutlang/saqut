# Kullanıcı FFI'si: saQut kodundan `.so` bağlamak (araştırma)

25 Aralık 2026. Araştırma ve deneme; karar değildir, derleyici kodu yazılmadı. Kararlar `docs/DECISIONS.md`'de.
Makine: x86-64 Linux, gcc 16.2.1, clang 23.1.7, SDL 3.4.22, sdl2-compat 2.32.76, SQLite 3.55.0, zlib 1.4, curl 8.24.0, saQut 2.0.0-beta.1.
"Doğrulanmadı" yazan yer ne çalıştırıldı ne de kaynaktan okundu.

## Kısa sonuç

1. **Yapılabilir.** `dlopen` + `dlsym`, imzalar saQut dosyasında elle. AOT çıktısı zaten dinamik glibc'ye bağlı; ek bağımlılık gerekmez.
2. **Taslak SDL ve SQLite API'sinin yarıdan çoğunu, zlib ile curl'ün dörtte birinden azını yazar; "küçük program" için de yetmez.** Başlık sayımı (yalnız tür bakımından): SDL3 %72, SDL2 %70, SQLite %59, zlib %24, libcurl %23.
3. **Taslakta olmayan, ilk programda gereken dört şey:** `float` (saQut'ta yok), 16/8 bitlik C alanları, `NULL` geçebilen parametre, union olan `SDL_Event`.
4. **Asıl zorluk yazım değil, çalışma zamanı:** `main` green thread'i `spawn`'dan sonra OS thread değiştiriyor (denendi); SDL'in "yalnız ana thread" ve `SDL_GetError`'un thread'e özel olması bununla çelişir.
5. **Yanlış imza genel olarak yakalanamaz** (denendi: biri segfault, biri sessiz çöp).
6. **Geri çağrı ilk sürümde olmamalı.** Yabancı thread'den gelen çağrı runtime'ı bozar (koddan).
7. **Mevcut kararlarla çelişki:** K-129 "kullanıcı FFI yazamaz", K-139 "`ffi` sözcüğü yok, gövdesiz imza + `from`". `extern "lib" { }` yeni bir sözdizimidir; kullanıcı onayı ister.

## 1. Başka diller

| Dil | Ne yapmış | Pişmanlık / sınır |
|---|---|---|
| C# | `DllImport` (çalışırken IL stub), sonra `LibraryImport` (derlemede üretilen kod); tutamaç için `SafeHandle` | Stub AOT/trimming'de çalışmıyor ve hata ayıklaması zor [1]. `bool` varsayılan 4 bayt, C `_Bool` 1 bayt; C `long` platforma göre 32/64; geri çağrıyı GC toplarsa çökme [2] |
| LuaJIT FFI | C bildirimini metin olarak okur | Geri çağrı yavaş, sayısı sınırlı; variadic ya da struct-değerli geri çağrı yok; "bellek güvenliği sağlamaz" [3] |
| Bun | `dlopen` + tip listesi; pointer = JS sayısı | "experimental, known bugs, üretimde kullanmayın"; belleği yönetmez; thread-safe geri çağrı dönüş değeri veremez [4] |
| Deno | pointer = opak nesne ya da `null` | struct yalnız bayt dizisi olarak; `--allow-ffi` sandbox'ı deler [5] |
| Dart | `dart:ffi` + `ffigen` | üretici LLVM/libclang ister [6] |
| Go `purego` | cgo'suz `dlopen` | struct-değerli geçiş ve geri çağrı desteği mimariye göre değişir [7] |
| Go cgo | başlık içe aktarır | C, çağrıdan sonra Go işaretçisi saklayamaz (`Pinner` gerekir), tutamaç için `cgo.Handle`; variadic çağrılamaz [8] |
| Swift | başlık içe aktarır | `...` variadic ve fonksiyon makroları alınmaz; opak tipler tek `OpaquePointer`'a düşer, yanlış tutamaç derlenir [9] (arama özetinden) |
| Zig | `@cImport` | derleyiciden çıkarılıp derleme sistemine taşınıyor; gerekçe clang'ı isteğe bağlı yapmak [10] |
| Java Panama | `MemorySegment` + arena; `jextract` | güvensiz yöntemler açık bayrak ister; `errno` ayrı yakalanır [11]; jextract libclang ister, bit alanı ve fonksiyon makrosu yok [12] |
| Python | `ctypes` (ABI), `cffi` (ABI/API) | dönüş varsayılanı `int` (işaretçi kırpılır), geri çağrı nesnesi tutulmazsa çökme [13]; cffi "derleyici varsa API kipi" der, ABI kipinde küçük bildirim hatası çökertir [14] |

**Pointer'ı saklayanlar neyi yapamıyor:** kütüphanenin verdiği dizinin içinde gezmek (`SDL_GetWindows` → `SDL_Window**`), işaretçi alanlı struct kurmak (`z_stream`), `void* userdata`, C'nin sakladığı tampon. Deno/Bun/Java bunlar için yine bir işaretçi nesnesi vermek zorunda kalmış. saQut için aynı kaçış: **adreslenemeyen, yalnız geri verilebilen tutamaç** ve **elle bellek için std modülü** (§ açık sorular).

## 2. Semboller ve imzalar

`.dynsym` yalnız ad verir:

```
$ readelf --dyn-syms -W libz.so.1
  42: 000000000000fab0    84 FUNC  GLOBAL DEFAULT 11 compress2
  60: 0000000000006e80    12 FUNC  GLOBAL DEFAULT 11 crc32
```

Parametre sayısı ve tipi yok. `readelf -S` libz, libSDL3, libsqlite3'te yalnız `.gnu_debuglink` gösterdi: DWARF yok. Dışa açık `T` sembolü: SDL3 1271, SQLite 350, curl 100, zlib 95.

| Kaynak | Sonuç |
|---|---|
| Elle bildirim | bağımlılık yok; ilk sürüm için yeterli |
| Başlıktan üretici, libclang | bu makinede `libclang.so` 43 MB + `libclang-cpp.so` 74 MB (LLVM'e ayrıca bağlı); K-55'in ~100 MB sınırına sığdırmak zor. Statik boyut **doğrulanmadı** |
| Üretici, sistemdeki clang'a başvurur | `clang -Xclang -ast-dump=json` yeter; §3'ün sayımı böyle yapıldı. Yalnız bağlayıcıyı yazan makinede gerekir, çıktı `.sqt` dosyasıdır (jextract modeli [12]) |
| DWARF | dağıtım kütüphanelerinde yok; güvenilmez |

**Editör:** adları bildirim dosyasından listeler (bugünkü std gibi, LSP'ye ek iş yok). İstenirse "kütüphanede ne var" komutu `.dynsym`'i okuyabilir; `libLLVMObject` zaten bağlı (`readelf -d saqut`). İmza öneremez.

**Eksik sembol:** öneri, bildirilen bütün semboller `main`'den önce `dlsym` ile çözülür ve hepsi birden bildirilir:

```text
extern "libSDL3.so.0": 2 symbols not found: SDL_Foo (game.sqt:12), SDL_Bar (game.sqt:13)
```

`dlerror()` her başarısız `dlsym`/`dlopen` sonrası hemen okunmalı. `saqut check` kütüphaneyi açmaz (açmak, kütüphanenin yükleme kodunu çalıştırır).

## 3. Gerçek API kapsaması

**Yöntem:** her kütüphanenin ana başlığı `clang -ast-dump=json` ile ayrıştırıldı; o kütüphanenin başlıklarında bildirilen, `static`/`inline` olmayan fonksiyonların her parametresi ve dönüşü `typedef` açılarak sınıflandı. "Taslak": skaler, `float`, `const char*`, tamamlanmamış struct tutamacı, düz (yalnız skaler alanlı) struct işaretçisi, void. "+out": ayrıca `T**` opak tutamaç çıktısı ve skaler işaretçisi.

**Sınırı:** tür bakımından üst sınırdır. Skaler işaretçisi dizi de olabilir; `const char*`'ı kütüphanenin saklaması türden görünmez; başlığı açık olan ama tutamaç gibi kullanılan struct (`gzFile`) "karmaşık struct" sayıldı.

| | SDL3 | SDL2 | SQLite | zlib | curl |
|---|---|---|---|---|---|
| fonksiyon | 1240 | 832 | 300 | 88 | 100 |
| taslak | 773 | 513 | 166 | 9 | 22 |
| taslak + out | 892 (%72) | 583 (%70) | 177 (%59) | 21 (%24) | 23 (%23) |

Engeller (bir fonksiyon birden çok sınıfta sayılır):

| engel | SDL3 | SDL2 | SQLite | zlib | curl |
|---|---|---|---|---|---|
| `void*` | 98 | 70 | 78 | 5 | 49 |
| geri çağrı | 49 | 22 | 46 | 1 | 3 |
| karmaşık struct işaretçisi (dizi, iç struct, işaretçi alanı) | 122 | 103 | 13 | 66 | 14 |
| union (`SDL_Event` vb.) | 11 | 8 | 0 | 0 | 0 |
| variadic | 16 | 12 | 8 | 1 | 10 |
| `va_list` | 7 | 4 | 3 | 1 | 5 |
| struct değerle | 8 | 10 | 0 | 0 | 0 |
| `T**` (tutamaç çıktısı dışında) | 38 | 20 | 15 | 0 | 7 |
| dönen `char*` (sahiplik) | 27 | 26 | 7 | 1 | 10 |
| yazılabilir `char*` | 18 | 18 | 2 | 1 | 4 |
| tam sayı sabiti olan makro / değerli makro | 362/1690 | 243/547 | 428/522 | 40/47 | 159/421 |

Makrolar `.so`'da yoktur: elle `const` yazılır ya da üretici yazar. Bit alanlı açık struct yalnız `curl_hstsentry`.

Sayıdan önemli tekil engeller:

- `curl_easy_setopt` variadic'tir [15]; onsuz libcurl **kullanılamaz**. Üçüncü argüman `long`, fonksiyon/nesne işaretçisi ya da `curl_off_t`.
- `deflate`/`inflate` `z_stream` (112 bayt, `next_in`/`next_out` işaretçileri, çağrılar arası yaşar) ister; `compress2`/`uncompress` ile tek seferlik sıkıştırma yazılır, akış yazılamaz.
- `sqlite3_bind_text`'in son argümanı fonksiyon işaretçisi yerinde `SQLITE_TRANSIENT` sihirli değeri alır. `TRANSIENT` kopyalar, `STATIC` uygulamadan verinin yaşamasını ister [16]; saQut'ta yalnız `TRANSIENT` güvenlidir.
- `SDL_Event` 128 bayt union; `key.scancode` 24. baytta (`sizeof`/`offsetof` ile ölçüldü).
- `SDL_free`, `sqlite3_free`, `curl_free`: dönen `char*` kopyalandıktan sonra **hangi** fonksiyonla bırakılacağı bildirimde yazılmalı; `sqlite3_column_text` ise bırakılmaz. Varsayılan "bırakma" olmalı.

## 4. SysV x86-64 ve struct

`clang -O1 -S -emit-llvm` çıktısı (sınıflamayı LLVM yapmaz, ön yüz yapar):

```
struct FRect{float x,y,w,h}   -> (<2 x float>, <2 x float>)      dönüş { <2 x float>, <2 x float> }
struct Color{u8 r,g,b,a}      -> (i32)
struct Rect{int x,y,w,h}      -> (i64, i64)
struct {double; int}          -> (double, i32)
struct {long a,b,c}  (24 B)   -> (ptr byval(%T) align 8)          dönüş: sret parametresi
Rect, yazmaç kalmayınca       -> (ptr byval(%struct.Rect))        16 B olsa da belleğe
_Bool,char,short,u8 argüman   -> zeroext i1, signext i8, signext i16, zeroext i8
int v(int, ...)               -> call i32 (i32, ...) @v(...)
```

SysV sınıflaması: [17]. İlk sürüm için **struct yalnız işaretçiyle** yeter: SDL3 başlıklarında 1271 `extern SDL_DECLSPEC` bildiriminin 60'ı `Rect/Point/Color` anıyor, 59'u işaretçiyle; değerle alan yalnız `SDL_SetGPUBlendConstants`. Buna karşılık `bool`/`byte` argüman ve dönüşlerine `zeroext` konması ilk günden şart (`SDL_Init` `_Bool` döndürür). Variadic çağrı LLVM'de variadic tiple yayılmalı (`al` yazmacı).

saQut struct'ı referans tipidir: `FRect[]` işaretçi dizisidir, C'nin bitişik `SDL_FRect*` dizisi **değildir** (`SDL_RenderFillRects`). İlk sürüm tek struct işaretçisi verir. saQut struct alan sırasının ve dolgusunun C ile aynı kaldığı **doğrulanmadı** (LLVM'de paketsiz `StructType`, `LoweringTypes.cpp`); C yerleşimli ayrı bir tip bildirimi daha güvenli.

## 5. Thread'ler ve yığın

**Yığın (kod):** `runtime/config.h`: her yığın 16 MiB rezervasyon; `main` 8 MiB, `spawn` thread'i **256 KiB** kullanılabilir, altı `PROT_NONE`. `runtime` çağrıları yığın değiştirmez, C++ gövdesi green yığında koşar; yalnız `stackHeadroom()` 16 KiB aşağıya dokunur (`heap.h`). Dosya işi ayrıca 2 thread'lik havuza gider (`kBlockingPoolThreads = 2`).

**Ölçüm** (8 MiB boyalı yığında C, `SDL_VIDEODRIVER=dummy`):

| çağrı | en derin yığın |
|---|---|
| `SDL_Init(VIDEO)` / pencere + renderer / çizim + olay | 6,2 / 2,7 / 2,0 KB |
| SQLite aç + tablo + sorgu | 7,8 KB |
| zlib `compress2` 64 KiB, düzey 9 | 1,8 KB |
| curl `file://` | 9,8 KB |

256 KiB bunlara bol gelir. **Gerçek sürücü (X11/Wayland, Mesa, Vulkan), TLS'li curl ve derin SQL ifadeleri ölçülmedi.** Taşarsa koruma bölgesine düşer (sessiz bozulma yok), ama `spawn` thread'i C'nin kilitleri tutuluyken terk edilir (`stack.cpp` `overflowPanics`).

**`main` hangi OS thread'inde:** başlangıçta sürecin ana thread'inde (worker 0 çağıranın thread'idir). İlk `spawn` işçileri açar; `main` uyuyup uyanınca ortak kuyruktan herhangi bir işçi alır (`runqueue.cpp takeWork`, sabitleme yok). **Denendi** (8 meşgul thread, `main` 8 kez `stderr.write` + `sleep(5)`, AOT, `strace -f`): süreç kimliği 2780875, yazan thread'ler sırayla `…875 …883 …875 …880 …880 …881 …882 …882`. JIT'te de dört ayrı thread.

Sonuçları:

- SDL pencere ve olay çağrıları "only on the main thread" [18][19]. Bugün `spawn` kullanan bir oyunda bu bozulur.
- `SDL_GetError` thread'e özeldir [20]; `errno` da öyle. Çağrı ile hata okuma arasında safepoint'te thread değişirse yanlış/boş metin okunur. OpenGL bağlamı da thread'e bağlıdır.
- **Bloklayan çağrı** (`SDL_WaitEvent`, `sqlite3_step`) doğrudan yapılırsa işçiyi tutar: sysmon yalnız bayrak koyar, C kodu safepoint görmez. Öteki işçiler kuyruğu alır; tek işçide (`SAQUT_WORKERS=1`) her şey durur (koddan; C çağrısıyla denenmedi). Havuza göndermek (K-107) SDL için yanlış thread'dir ve havuz 2 thread'liktir.
- **Geri çağrı başka OS thread'inden** (SDL ses: "may run from any thread" [21]): `currentThread()` yığın işaretçisini 16 MiB'ye yuvarlayıp kayıt okur (`isolate.h`). Yabancı yığında bu çöptür; saQut kodunun ilk ayırması, `print`'i ya da safepoint'i çöker ya da bozar. RC de atomik değil.
- Aynı sebeple C çağrısını "işçinin kendi büyük yığınında" koşturmak (Go'nun yaklaşımı) seçilirse, C'den saQut'a dönen her yol önce green yığına geri geçmelidir.

**Seçenekler** (mimarın):

| | artı | eksi |
|---|---|---|
| A. Green yığında doğrudan, büyük yoklama (ör. 64 KiB) | en az iş | yığın derinliği kütüphaneye bağlı |
| B. İşçinin OS yığınına geçiş | derinlik sorunu yok | bağlam değiştirme kodu, geri çağrıda dönüş |
| C. A + `main`'i worker 0'a sabitleme | SDL çalışır | zamanlayıcı değişikliği; `spawn` thread'inden SDL yine yasak (`--debug` uyarabilir) |

Öneri: ilk sürüm **C**. Bloklayan çağrı işçiyi tutar, belgede yazılır. `errno`/`GetError` için: yabancı çağrı ile onu izleyen hata okuması arasında preemption olmaması gerekir; `main` sabitlenirse ana thread için sorun kalmaz.

## 6. AOT ve JIT

```
$ saqut build m.sqt -o m && readelf -d m
  NEEDED libm.so.6, libc.so.6, ld-linux-x86-64.so.2      FLAGS BIND_NOW, NOW PIE
  interpreter /lib64/ld-linux-x86-64.so.2
```

`dlopen`/`dlsym` çağıran bir C nesnesi, saQut'un bağlama kitiyle (`Scrt1.o … libgcc.a`, sistem `libc.so.6`, gömülü `ld.lld`) bağlandı, çalıştı (`3.55.0` yazdı); `NEEDED` yalnız libc ve yükleyici. Ek `-ldl` gerekmez. (glibc 2.34 öncesinde `libdl` ayrıydı; en düşük hedef glibc 2.35, `native-libraries.md`.)

**JIT:** bugün std sembolleri `absoluteSymbols` ile tanımlanıyor (`Jit.cpp defineHost`). Kullanıcı FFI'si için iki yol: (a) derleyici süreci `dlopen`+`dlsym` yapıp `defineHost` verir; (b) her iki kipte de aynı kod: modülde sembol başına bir işaretçi globali, `main`'den önce runtime doldurur, çağrı dolaylıdır. **(b) önerilir:** JIT ile AOT aynı davranır, ad çakışması olmaz (iki kütüphanede aynı ad), isteğe bağlı kütüphane doğal olur.

## 7. `dlopen` mi `-l` mi

`-l` geliştirme paketindeki `.so` bağını ve sürüm sembollerini bağlama anında ister; K-55 "devel paketi gerekmez, opsiyonel kütüphane `dlopen`" der. **`dlopen`.**

- Ad: **soname** yazılır (`libSDL3.so.0`; `readelf -d` ile doğrulandı). Sürümsüz `libSDL3.so` geliştirme paketine aittir.
- `/` içermeyen ad arama sırası: `DT_RPATH`, `LD_LIBRARY_PATH`, `DT_RUNPATH`, `ld.so.cache`, `/lib`, `/usr/lib` [22]. `/` içeren yol çalışma dizinine göredir; programın yanındaki `.so` için ayrı bir kural gerekir (ilk sürümde yok).
- Aday listesi: `extern "libfoo.so.2", "libfoo.so.1"`. **Yalnız aynı ABI için.** `libSDL3.so.0` ile `libSDL2-2.0.so.0` aday yapılamaz: `SDL_Init` SDL2'de `int` (0 başarı), SDL3'te `bool`.
- Bayraklar: `RTLD_NOW | RTLD_LOCAL`, `dlclose` yok.
- İsteğe bağlı kütüphane: blok `optional` işaretlenir; `<blok>.available()` `bool` verir; yokken çağrı panic. İşaretsiz blokta kütüphane yoksa program `main`'den önce anlaşılır iletiyle biter.

## 8. Hata güvenliği

Denendi (`dlsym` + bilerek yanlış tip):

| hata | sonuç |
|---|---|
| `crc32` eksik parametreyle | **segfault** (çıkış 139), ileti yok |
| `sqrt` `int(int)` diye | `-192131888`, çıkış 0: **sessiz çöp** |
| olmayan sembol / kütüphane | `dlsym`/`dlopen` NULL; yakalanır |

| ne zaman | yakalanabilen |
|---|---|
| derleme | saQut tarafı: desteklenmeyen tip, aynı sembolün çelişen bildirimi, `opt` olmayan tutamaç dönüşü vb. |
| açılış | kütüphane yok, sembol yok |
| `--debug` | `opt` olmayan yere dönen NULL (release'te de yapılmalı, bellek güvenliği), dönen string'de geçersiz UTF-8, kapatılmış tutamaç, `spawn` thread'inden "yalnız ana thread" çağrısı, kapanmamış tutamaç sayısı, `string` içinde sıfır baytı |
| asla | yanlış parametre sayısı/tipi/genişliği, yanlış struct yerleşimi, yanlış sahiplik (çift `free`), kütüphanenin işaretçiyi saklaması, tampon boyunu aşan yazma |

İsteğe bağlı: üreticinin ya da `saqut check --headers` benzeri bir adımın başlıkla karşılaştırması (`native-libraries.md` §8 bunu std için `static_assert` ile öneriyor). C'de çöken program runtime'ın SIGSEGV yakalayıcısından varsayılan davranışa düşer (`stack.cpp`): çekirdek dökümü, saQut yer bilgisi yok. `--debug` son yabancı çağrının adını ve satırını yazabilir.

Güvenlik: kullanıcı FFI'siyle "bellek güvenli" sözü blok içinde biter; bloklar sözdiziminde görünür olmalı (`unsafe` ayrılmış sözcüktür, düşünülebilir). `saqut lsp`/`check` kütüphane yüklememelidir.

## 9. Windows (ileride)

- C `long` Windows'ta 32, Linux'ta 64 bit [2]: saQut `long` = 64 bit kalmalı; C `long` için ayrı `c_long`/`c_ulong` adı baştan olmalı (`curl_easy_setopt` bunu ister).
- Kütüphane adı platforma bağlı (`SDL3.dll`, `sqlite3.dll`): aday listesi yeter ya da sonradan platform koşulu; sözdizimi ad listesine açık olsun.
- Çağrı kuralı farklı (1/2/4/8 bayt struct yazmaçta, ötekiler işaretçiyle; 4 yazmaç) [23]: struct-değerli geçiş gelince ABI kodu platform başına.
- `dlopen` yerine `LoadLibrary`/`GetProcAddress`: yalnız runtime içinde.

## Taslağın kırıldığı yerler

| durum | C örneği | öneri |
|---|---|---|
| `float` yok | `SDL_FRect { float x; }`, `SDL_RenderLine(.., float, ..)` | yalnız `extern` içinde `f32`; saQut tarafında `double`, sınırda dönüşüm |
| dar tamsayılar yok | `Sint16`, `Uint16`, `char` | yalnız `extern` içinde `i8 i16 u16` |
| C `long`, `size_t` | `uLong compressBound(uLong)` | `c_long`, `c_ulong`, `size_t` adları |
| `NULL` verilebilen parametre | `SDL_CreateRenderer(w, NULL)`, `RenderFillRect(r, NULL)`, `exec(.., errmsg NULL)` | `opt<string>`, `opt<Tutamaç>`, `opt<Struct>` parametre |
| union | `SDL_PollEvent(SDL_Event*)` | açık boylu, açık ofsetli yerleşim: `layout E(size 128) { type : u32 at 0; }` |
| çıktı tutamacı ve NULL | `sqlite3_open(name, sqlite3 **db)` (hata olsa da dolu dönebilir) | `out db : opt<sqlite3>` |
| sihirli işaretçi | `bind_text(.., SQLITE_TRANSIENT)` | sabit parametre: `destructor : size_t` ve `-1` |
| variadic | `curl_easy_setopt(h, opt, ...)` | aynı C sembolüne birden çok saQut adı: `...` sınırı işaretli sabit imza |
| saklanan tampon | `z_stream.next_in`, `SDL_RWFromMem`, `CURLOPT_POSTFIELDS` | ilk sürümde yasak; sonra elle bellek tipi (`CBuffer`) |
| yazılan tampon | `column_blob`, `gzread(f, void*, n)` | `byte[]` + uzunluk; uzunluk denetimi yapılamaz, belgede uyarı |
| `T[]` adresi | çağrı sırasında `push` eden geri çağrı diziyi taşır | geri çağrı yokken sorun yok |
| `string` → `char*` | C yazarsa literal bozulur; içteki `\0` keser | yalnız `const char*`; içte `\0` panic |
| dönen `char*` sahipliği | `SDL_GetClipboardText` (bırakılır) / `column_text` (bırakılmaz) | `string f() frees SDL_free;` |
| `T**` dizi dönüşü | `SDL_GetWindows`, `sqlite3_get_table` | ilk sürümde yok |
| tutamaç ömrü | `SDL_DestroyWindow(w); SDL_GetWindowSize(w,..)` | tutamaç RC nesnesi `{işaretçi, kapalı}`; `closes` işaretli fonksiyon sıfırlar, sonrası panic. Bağlı tutamaçlar (renderer) yine sarkar |
| geri çağrı | `sqlite3_exec`, `qsort`, `CURLOPT_WRITEFUNCTION`, ses | ilk sürümde yok |
| geri çağrıda panic/yield | C karesi yığında, kilit tutuyor | geri çağrı gelince: preemption kapalı, panic süreci bitirir |
| sinyal | SDL varsayılan SIGINT/SIGTERM yakalayıcısı kurar (`SDL_hints.h` `SDL_HINT_NO_SIGNAL_HANDLERS`); runtime Ctrl-C mantığıyla etkileşir | belgede yaz; **denenmedi** |

## İki örnek (taslak yazım, derlenmez)

```saqut
extern "libSDL3.so.0" {
    handle SDL_Window;
    handle SDL_Renderer;
    struct SDL_FRect { x : f32; y : f32; w : f32; h : f32; }
    layout SDL_Event(128) { kind : uint at 0; }

    bool SDL_Init(flags : uint);
    opt<SDL_Window> SDL_CreateWindow(title : string, w : int, h : int, flags : ulong);
    opt<SDL_Renderer> SDL_CreateRenderer(window : SDL_Window, name : opt<string>);
    bool SDL_SetRenderDrawColor(r : SDL_Renderer, red : byte, green : byte, blue : byte, alpha : byte);
    bool SDL_RenderClear(r : SDL_Renderer);
    bool SDL_RenderFillRect(r : SDL_Renderer, rect : SDL_FRect);   // C: const SDL_FRect*
    bool SDL_RenderPresent(r : SDL_Renderer);
    bool SDL_PollEvent(out event : SDL_Event);
    void SDL_Delay(ms : uint);
    void SDL_DestroyRenderer(closes r : SDL_Renderer);
    void SDL_DestroyWindow(closes w : SDL_Window);
    void SDL_Quit();
    const string SDL_GetError();
}

int main() {
    if (!SDL_Init(32 as uint)) { print(SDL_GetError()); return 1; }   // SDL_INIT_VIDEO
    let window : SDL_Window = SDL_CreateWindow("saQut", 640, 480, 0 as ulong) else { return 1; };
    let renderer : SDL_Renderer = SDL_CreateRenderer(window, null) else { return 1; };
    let box : SDL_FRect = {x = 100.0, y = 100.0, w = 200.0, h = 150.0};
    let event : SDL_Event = {};
    let running : bool = true;
    while (running) {
        while (SDL_PollEvent(event)) {
            if (event.kind == 256 as uint) { running = false; }        // SDL_EVENT_QUIT
        }
        SDL_SetRenderDrawColor(renderer, 0 as byte, 0 as byte, 0 as byte, 255 as byte);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255 as byte, 80 as byte, 0 as byte, 255 as byte);
        SDL_RenderFillRect(renderer, box);
        SDL_RenderPresent(renderer);
        SDL_Delay(16 as uint);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
```

```saqut
extern "libsqlite3.so.0" {
    handle sqlite3;
    handle sqlite3_stmt;
    int sqlite3_open(name : string, out db : opt<sqlite3>);
    int sqlite3_prepare_v2(db : sqlite3, sql : string, bytes : int,
                           out statement : opt<sqlite3_stmt>, tail : size_t);       // 0 = NULL
    int sqlite3_bind_text(s : sqlite3_stmt, index : int, text : string, bytes : int,
                          destructor : size_t);                                     // -1 = TRANSIENT
    int sqlite3_step(s : sqlite3_stmt);
    int sqlite3_column_int(s : sqlite3_stmt, column : int);
    opt<string> sqlite3_column_text(s : sqlite3_stmt, column : int);                // kopyalanır
    int sqlite3_finalize(closes s : sqlite3_stmt);
    int sqlite3_close(closes db : sqlite3);
    string sqlite3_errmsg(db : sqlite3);
}

int main() {
    let db : opt<sqlite3> = null;
    if (sqlite3_open("people.db", db) != 0) { return 1; }
    let open : sqlite3 = db else { return 1; };
    let statement : opt<sqlite3_stmt> = null;
    if (sqlite3_prepare_v2(open, "select age, name from people where name like ?", -1,
                           statement, 0) != 0) {
        print(sqlite3_errmsg(open));
        return 1;
    }
    let query : sqlite3_stmt = statement else { return 1; };
    sqlite3_bind_text(query, 1, "a%", -1, 18446744073709551615);
    while (sqlite3_step(query) == 100) {                                            // SQLITE_ROW
        print(sqlite3_column_int(query, 0));
        print(sqlite3_column_text(query, 1) ?? "");
    }
    sqlite3_finalize(query);
    sqlite3_close(open);
    return 0;
}
```

Yazımda görülenler: `layout`, `f32`, `closes`, `size_t` yeni sözcüklerdir; `out` ve `handle` bugün serbest addır (blok içinde bağlamsal olmalı); `const string` dönüşü gereksizse atılır. `-1`'in `size_t`'ye yazımı dilin sabit kurallarıyla (L-2) uyuşmalı.

## En küçük işe yarar ilk sürüm

İçinde:

1. Kütüphane bloğu (yazım karara bağlı), soname listesi, `dlopen` + açılışta hepsini `dlsym`; iki kipte dolaylı çağrı.
2. Tipler: `bool`, tam sayılar, `double`, `f32`, `i16/u16/i8`, `c_long/c_ulong/size_t`.
3. `const char*` ↔ `string` (dönüş kopyalanır, `frees` isteğe bağlı), `byte[]`/sayı dizisi → veri adresi.
4. Tutamaç: ayrı tip, RC'li sarmalayıcı, `closes`, `opt` (NULL).
5. `out`: sayı ve tutamaç. Düz struct ve açık yerleşimli tampon **yalnız işaretçiyle**.
6. Sabit imzalı variadic bildirimi (curl için).
7. `main`'in worker 0'a sabitlenmesi; `--debug` denetimleri (§8).

Bilinçle dışarıda: geri çağrı ve `userdata`, struct değerle, C'nin sakladığı tampon / işaretçi alanlı struct (zlib akışı), `T**` diziler, bit alanı, `va_list`, başlıktan üretici, isteğe bağlı kütüphane (küçük, sonraya alınabilir), Windows, `.so`'yu pakete koyma (`--bundle`).

Bu sürümle: SDL3 pencere/çizim/olay, SQLite sorgu, zlib tek seferlik sıkıştırma yazılır; curl yanıt gövdesini **alamaz** (yazma geri çağrısı ya da `FILE*` ister).

## Mimara açık sorular

1. K-129/K-139 yeniden açılıyor mu: `extern "lib" { }` bloğu mu, yoksa `int f(x : int) : sym from "libz.so.1";` (bugünkü std yazımı) + tutamaç bildirimi mi?
2. `f32`, `i16`, `size_t` gibi adlar yalnız `extern` içinde mi geçerli? (Öneri: evet.)
3. `main` sabitlenecek mi (C seçeneği), yoksa yığın değiştirme (B) baştan mı? `spawn` thread'inden FFI serbest mi?
4. Bloklayan çağrı: işçiyi tutsun mu, ayrı işaret (`blocking`) ile kendi OS thread'ine mi gitsin? K-107 havuzu (2 thread) bunun için yetmez.
5. Geri çağrı ne zaman? Senkron olanlar (aynı thread, `sqlite3_exec`, `qsort`) yabancı thread'lilerden ayrı bir aşama olabilir.
6. Tutamaç K-139'daki gibi "sayı taşıyan struct + tablo" mu, K-38 `native class` mı, yeni `handle` mı?
7. Elle bellek (`CBuffer`: ayır, bayt oku/yaz, adresi ver) eklenecek mi? zlib akışı ve `void*` engellerinin çoğu buna bağlı.
8. Güvensizlik sözdiziminde görünsün mü (`unsafe extern`)?

## Kaynaklar

1. https://learn.microsoft.com/en-us/dotnet/standard/native-interop/pinvoke-source-generation
2. https://learn.microsoft.com/en-us/dotnet/standard/native-interop/best-practices
3. https://luajit.org/ext_ffi_semantics.html
4. https://bun.com/docs/runtime/ffi
5. https://docs.deno.com/runtime/fundamentals/ffi/
6. https://pub.dev/packages/ffigen
7. https://github.com/ebitengine/purego
8. https://pkg.go.dev/cmd/cgo
9. https://developer.apple.com/documentation/swift/using-imported-c-functions-in-swift , https://forums.swift.org/t/why-are-opaque-c-pointers-not-imported-as-distinct-types/62803
10. https://github.com/ziglang/zig/issues/20630 (arama özetinden)
11. https://docs.oracle.com/en/java/javase/22/core/foreign-function-and-memory-api.html
12. https://github.com/openjdk/jextract/blob/master/doc/GUIDE.md
13. https://docs.python.org/3/library/ctypes.html
14. https://cffi.readthedocs.io/en/stable/overview.html
15. https://curl.se/libcurl/c/curl_easy_setopt.html
16. https://sqlite.org/c3ref/bind_blob.html
17. https://gitlab.com/x86-psABIs/x86-64-ABI (okunmadı; kanıt clang çıktısıdır)
18. https://wiki.libsdl.org/SDL3/SDL_CreateWindow
19. https://wiki.libsdl.org/SDL3/SDL_WaitEvent
20. https://wiki.libsdl.org/SDL3/SDL_GetError
21. https://wiki.libsdl.org/SDL3/SDL_AudioStreamCallback
22. https://man7.org/linux/man-pages/man3/dlopen.3.html
23. https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention
