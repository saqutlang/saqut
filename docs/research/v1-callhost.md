# v1 CALLHOST / FFI: kayıt ve çağrı yolu (salt okuma araştırması)

Kaynak: `saqutlang/saqut`, dal `1.0.1` (shallow clone, HEAD 09140a6). Ölçüm yapılmadı, derleme çalıştırılmadı; aşağıdaki maliyetler koddan okunmuştur, "ölçüldü" denen yerler kodun kendi yorumlarındandır.

## 1. Kayıt (register) mekanizması

Tek bir opcode, tek bir tablo:

- IR'de `CALLHOST` var, `intValue` = birleşik registry indeksi (`ir/instruction.hpp:247`). `functionName` ("__ffi__", "__builtin_method__") sadece IR dump etiketi, dispatch ona bakmıyor (`vm/interpreter.cpp:1480-1485`). Bu #229 ile geldi; öncesinde VM `functionName` string'ine bakıp üç aileyi ayırıyordu (host_registry.hpp:7-10 yorumu). Kullanıcının "eski tasarımda O(1) olmasına rağmen yavaştı" dediği muhtemelen bu dönem; bu repoda eski hali yok (shallow), emin değilim.
- Tek imza: `int thunk(HostCallFrame*)` (`ffi/host_abi.hpp:205`). Kayıt: `HostEntry{symbolicId, arity, flags, retKind, thunk}` (`host_abi.hpp:232`).
- İndeks uzayı bloklu: `[0..256)` host fn, `[256..512)` builtin metod, `[512..)` core/print (`ffi/host_registry.hpp:~40`, `kHostFnBase/kBuiltinBase/kCoreBase`). Tablo `static const` vector, ilk çağrıda kurulur (`ffi/host_registry.cpp:33-72`).
- Tek giriş: `extern "C" int rt_host_call(id, HostCallFrame*)` (`host_registry.cpp:100`). VM ve JIT aynı fonksiyonu çağırır.

**Yeni host fonksiyonu eklemek** (ffi.sqt başlık yorumu da bunu söylüyor, `internal/ffi.sqt:15-17`):
1. `src/ffi/functions/<modül>.cpp`: thunk gövdesi + o dosyadaki tabloya bir satır (`{ "MATH_SQRT", 1, HOST_PURE, HostKind::Float, math_sqrt }`, `functions/math.cpp` sonu).
2. `src/internal/ffi.sqt`: bir `ffi` satırı (`ffi double sqrt(double x) : MATH_SQRT from math;`).
3. Yeni **modül** (yeni .cpp) ise: `ffi/host_functions.hpp` bildirimi + `ffi/host_functions.cpp` birleştiricisine bir `insert` satırı.

Yani mevcut modüle ekleme = 2 dosya, yeni modül = 4 dosya. JIT'e/VM'e/IR'a dokunulmaz. Sembolik id ↔ C++ drift'i derleme zamanında yakalanır (`symbol/symbol_collector.cpp:485-490`, `hostEntryIndex` bulamazsa hata). Sembolik ad çözümü doğrusal tarama (`host_registry.cpp:76-87`), ama sadece derleme zamanında.

Tuzaklar:
- İndeksler IR'ye gömülü: `hostRegistry()` yerleşimi (fns, sonra date) sıraya bağlı; builtin blokta "yeni kayıt SONA" kuralı elle korunuyor (`data/data_registry.cpp:15-18`). Blok sınırı 256: 256'dan fazla host fonksiyonu eklenirse sessizce builtin bloğuna taşar; kodda taşma kontrolü görmedim.
- Capability (`requires`) sadece parse + sembol aşamasında (`parser.cpp:1095`, `symbol_collector.cpp:203`), çalışma zamanı maliyeti yok.
- Şu an `ffi.sqt`'de 78 `ffi` satırı var.

## 2. OOP host nesneleri: v1'de YOK

- Dilde class/interface/new yok (`knowledge-base/02_Language.md:34,133,256`). Host tarafında "metotlu host tipi" kavramı da yok.
- Metot benzeri iki mekanizma var, ikisi de sabit:
  - **Builtin metodlar** (`E::method(args)`, `ScopeCallNode`): alıcı tipi üç kategoriye sabit: Array/StringVal/StructVal (`data/data_registry.cpp:~40-45`, `dataReceiverCategory`). Kayıt `DataMethod{name, category, params[0]=alıcı, ret rule, retKind, flags, thunk}` (`data/data_type.hpp:114`). Metot = tablo satırı (örn. `data/array.cpp:337-347`). TypeChecker `dataMethodId`'yi node'a yazar (`semantic/type_checker.cpp:1901-1904`), IRGen `kBuiltinBase + builtinId` ile CALLHOST yayar (`ir/ir_generator.cpp:1352-1358`). Yani alıcı = ilk argüman (`args[0]`), "this" ayrı kavram değil.
  - **Thread/Pool/List**: ayrı yol, `ThreadIntrinsic` enum'u + özel opcode'lar (`parser/nodes/expressions.hpp:21-27`, `ir_generator.cpp:3056-3140`). Her yeni metot = parser enum + IRGen case + VM + MIR = çok dosya; yeniden kullanılabilir bir şablon değil.
- **Yeni alıcı tipi eklemek** (data_registry.hpp:22-27 yazılı reçete): yeni `src/data/<tip>.{hpp,cpp}`, `DataMethodCategory` değeri, `dataReceiverCategory` dalı, `dataAllMethods()` satırı = en az 4 dosya + TypeChecker `-Wswitch` düzeltmeleri. Alıcı tipi dilin `Type`'ından türetildiği için opak "host handle" tipi tanımlamanın yolu yok (örn. `File`, `Socket`). `fs` bu yüzden handle'sız: "tek atımlık read/write" (`ffi.sqt` fs başlığı).
- `date` ve `decimal` için çözüm başka: saQut'ta yazılmış gömülü modül (`internal/date.sqt`, ham struct + serbest fonksiyonlar), host nesnesi değil.

## 3. Neden "O(1) callhost" yine de yavaş: maliyet kaynakları

Dispatch gerçekten O(1) (vektör indeksi). Kodun kendi yorumu da bunu söylüyor: ABI işi "bir performans işi DEĞİLDİR", 300k iterasyonda FFI 0,88 s, saf saQut çağrısı 1,35 s (`host_abi.hpp:40-44`). Yani yavaşlık dispatch'te değil, çağrı başına sabit yükte. Sıralı olarak:

**VM yolu** (`vm/interpreter.cpp:1480-1515`)
1. `hostScratch_.reset()` + `slots.reserve` + her argüman için `toHostSlot(Value)` (1491-1494). Value→HostSlot dönüşümü switch'li; **string argüman başına `make_unique<StringObject>(copy)`** = heap tahsisi + string kopyası (`ffi/host_bridge.hpp:128`), decimal için de aynı (132). Yorumlar "tahsissiz" diyor ama string/decimal için doğru değil: vector'ler yeniden kullanılıyor, `unique_ptr<StringObject>` her çağrıda yeni.
2. `HostEnv` + `hostFrame_.reset()` (`host_abi.hpp:~190`): `HostError` içinde iki `std::string` var, her çağrıda `clear()` iki kez (frame reset + `rt_host_call` başında `f->err.clear()`, `host_registry.cpp:102`).
3. `rt_host_call`: `hostRegistry()` function-local static (her çağrıda guard kontrolü), sınır kontrolü, thunk'a **indirect call**, çağrı opak (inline olamaz, `host_registry.cpp:100-110`).
4. Thunk içi: bazı thunk'lar tekrar `fromHostSlot` ile `Value`'ya çeviriyor (`arr_push`: `pushElem(arr, fromHostSlot(f->args[1]))`, `data/array.cpp:192-198`), yani Value→HostSlot→Value gidiş-dönüşü. `math.cpp` yorumu: sarmalayıcı eski dönemde her çağrıda `std::vector<Value>` tahsis ediyordu, math ailesi natif thunk'a çevrildi, diğerleri (fs, string, array, date) sarmalayıcı/dönüşüm izi taşıyabilir; hepsini incelemedim.
5. Dönüş: string/decimal için `hostSetRetString` thunk'ta `std::string` taşıma + sahip nesneye yazma (`host_bridge.hpp:~75`), sonra `fromHostSlot` **string'i bir kez daha kopyalar** ve `Value::fromString` → `allocValueString` (heap'e tahsis, `vm/value.hpp:108`, `host_bridge.hpp:~158`). Yani string dönüşünde en az 2 kopya + 1 heap nesnesi.
6. Hata modeli: exception yok, `HostError.message` std::string; sadece hata yolunda ödenir (iyi).

**JIT (MIR) yolu** (`mir/mir_backend.cpp:785-910, 3467-3640`)
1. "Hızlı yol" yalnız ≤2 argüman, float/float32 yok, nullable yok (`mir_backend.cpp:~3490-3520`). Bunun dışındaki her çağrı **genel yola** düşer: argüman başına bir native call (`rt_jit_host_arg_i/d/nullable`) + `errorLocation` çağrısı + `rt_jit_host_call` + hata kontrolü. Yorumun kendisi söylüyor: "iki argümanlı builtin 5 native çağrıya açılıyordu" (`mir_backend.cpp:794-800`). **Float dönüşlü veya float argümanlı her host çağrısı (math::sqrt, pow, floor...) hızlı yola girmiyor**; yani tam da en sık kullanılan sayısal FFI'lar yavaş yolda.
2. Her çağrıda `rt()` (TLS okuması, `mir_backend.cpp:101`), `hostArgs` tamponu yazımı, `hostFrame.reset()` (yine `HostError` string clear), `benchCounters` dalı (`mir_backend.cpp:852`), sonra `rt_host_call` (indirect).
3. Dönüş sonrası kutulama: Str dönüşünde `jitNewString(std::string)` = `jitMaybeCollect()` (GC eşik kontrolü) + heap'e tahsis + kopya (`mir_backend.cpp:873, 950-955`); Decimal `jitBoxDecimal`; Ref (array) için `syncJitView()` her dönüşte (`mir_backend.cpp:~880-895`). `arr_push` içindeki `syncJitView()` zaten her push'ta ek (`data/array.cpp:113`).
4. Host çağrısı JIT'in optimizasyon bariyeri: dest slot için `emitShadowSet` (GC kökü yazımı, `mir_backend.cpp:~3580`), ve `canRaise` analizinde "CALLHOST bütün fonksiyonu hata taşıyabilir ilan ediyordu" (`mir_backend.cpp:3780-3790`), yani çağıran fonksiyonda hata-yayılım kodu şişiyor.
5. İnline yok: `optimization-catalog.md` D03 "CALLHOST dispatch'ini native call'a çevir" hâlâ yapılmamış öneri (`docs/optimization-catalog.md:80`). `math::sqrt` gibi saf fonksiyonlar bile tam frame + indirect call + HostSlot (16 B, kind+union) yazımı ödüyor; LLVM `llvm.sqrt` intrinsic'i ile arasında büyüklük sırası fark.

**Kullanıcının gözlemine karşılık**: "O(1) callhost FFI kadar yavaş" çünkü callhost **zaten FFI ile aynı yoldan geçiyor**: builtin metod, host fn ve print aynı `rt_host_call` (#229'un amacı buydu). O(1) arama bu yolda zaten ucuz kalem; pahalı olan çağrı başına: (a) argüman/dönüş kutulama (özellikle string/decimal), (b) `HostError` string temizliği, (c) opak indirect call, (d) JIT'te hızlı yol dışı çok-çağrılı genel yol, (e) GC/shadow-stack yazımı.

## 4. v2 için dersler (intrinsic / callrt / callc)

1. **Tek kayıt tablosu ve sembolik ad iyi çalışmış**: C++↔sembol drift'ini derleme zamanında yakalıyor; bunu koru. Ama indeksin IR'ye gömülmesi ve "yeni kayıt SONA" disiplini kırılgan: v2'de sembolik ad IR'de kalsın, indeks link/lowering aşamasında çözülsün (stabil ID gerekirse ayrı sabit tablo).
2. **Üç katman bu yüzden doğru**: pahalı kalemlerin hepsi "her şey tek ABI'den geçsin" kararından geliyor.
   - `intrinsic`: saf, tahsissiz, ucuz şeyler (sqrt/abs/min/max, length, array get/set, push-fast-path) HIR'da op olsun, LLVM intrinsic'e insin. v1'de bunlar `HostSlot` + indirect call ödüyordu.
   - `callrt`: runtime (string/array/alloc/GC) bitcode olarak gömülü, LLVM inline edebilsin. v1'de opak `rt_host_call` inline edilemiyordu.
   - `callc`: gerçek C FFI, imza ve ABI derleme zamanında bilinir, doğrudan C çağrısı. Argüman kutulama yok.
3. **Value↔HostSlot çeviri katmanını v2'ye taşıma**: v1'in en büyük yükü iki temsil arasındaki çeviri (Value 24 B / HostSlot 16 B / JIT register). v2'de tek tip temsil (tipli LLVM değerleri), ABI çağrı yeri tipine göre doğrudan üretilsin.
4. **String/heap dönüşü sözleşmesi**: "tek çağrılık ömürlü sahip tampon + sonra kopya" geçici bir çözümdü (kodun kendi yorumu "doğru nihai çözüm GC-yönetimli string"). v2'de runtime fonksiyonu doğrudan nesneyi (RC/GC sahipliğiyle) döndürsün, ikinci kopya olmasın.
5. **Hata modeli**: exception yok + sıfır-dışı dönüş + hata yolunda string iyi bir fikirdi, ama `HostError` iki `std::string` ile sıcak yolda temizleniyor. v2'de hata slot'u küçük (kod + tek pointer) olsun, başarı yolunda dokunulmasın.
6. **Metadata flag'leri çok işe yarıyor**: `HOST_PURE / NEEDS_HEAP / MUTATING / CAN_FAIL` (`host_abi.hpp:~225`) JIT'in safepoint/GC/raise kararı vermesini sağlıyor. v2'de bu bayraklar intrinsic/callrt kaydında kalsın (LLVM'de `readnone/nounwind/memory` attribute'una eşlenir).
7. **Her gün 5-10 yeni kayıt için**: v1'in en iyi tarafı "satır ekle" modeli. v2'de stdlib saQut'ta `callc` bildirimi olarak yazılacaksa kayıt = tek `.sqt` satırı olmalı (C tarafı için ayrı gövde yazma gerektirmesin); `callrt` için runtime kaynağına tek fonksiyon + `.sqt` bildirimi. Üç dosyalı model (cpp + ffi.sqt + birleştirici) bile v1'de sürtünme yaratmış (yeni modül = 4 dosya).
8. **OOP host nesneleri v1'de hiç çözülmemiş**: alıcı tipi üç sabit kategoriye gömülü, opak host handle tipi yok. v2 için ayrı karar gerekir: host tipi = "opak tip + metot tablosu" (örn. `callc` ile gelen C struct pointer'ı üzerinde saQut metotları) mı, yoksa tamamen saQut'ta yazılmış sınıf + `callc` ile ham fonksiyon mu. Bu tartışmaya açık; v1'den alınacak hazır bir model yok.

## Açık/emin olmadığım noktalar

- Ölçüm yapmadım: hangi kalemin baskın olduğu bench ile doğrulanmadı. `vmFfiCalls/jit callhost` sayaçları (`bench/profile.hpp`) mevcut; saQut'un "bazı callhost'lar FFI kadar yavaştı" dediği somut vakalar (hangi fonksiyonlar) dosyalarda yok, hangileri olduğunu bilirsek hızlı yol/genel yol ayrımını teyit edebiliriz.
- Shallow clone: #229 öncesi string-dispatch'li eski hali (`interpreter.cpp:1323`) görülemedi.
