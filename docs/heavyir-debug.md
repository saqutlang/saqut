# HeavyIR debug sözleşmesi ve DWARF eşlemesi

**İlke:** saQut bir sistem dilidir; debug sözleşmesi kalıcı katmanda (backend) yaşar, frontend sadece
doldurur. Debugger çalışırken frontend devrede değildir: sözleşme derleme anında HeavyIR'a yazılır,
backend onu DWARF'a taşır; debug anında sadece debugger (lldb/gdb) ve çalışan program vardır.
HeavyIR dil kavramlarını (class, interface…) bilmez; onlar debug etiketlerinde **anlaşılmadan taşınan
açık veri**dir.

```
HeavyIR (+ debug etiketleri) ──lower(debug)──> LightIR (+ ditype modeli) ──> LLVM DIBuilder ──> DWARF 5
                                                                       └──> .saqut_debug (v1)
```

- Debug bilgisi bayrakla açılıp kapanır: `saqut run --debug`, `saqut build -g`. Kapalıyken LightIR'a hiçbir
  konum/etiket/ditype gitmez. **Tip tanımlayıcıları (`desc.*`) her durumda üretilir** (runtime'ın ihtiyacı).
- Etiketler semantiği değiştirmez: test paketi her `.hir` için etiketleri silip çıktının, çıkış kodunun ve
  indirgenmiş LightIR'ın birebir aynı kaldığını doğrular.

## Debug etiketleri (HeavyIR metni)

```
debug type  Panel name "Panel" kind "class"       ; görünen ad, görünen tür (serbest metin)
debug field Panel.children name "kids"            ; alanın görünen adı
debug func  @Panel_rect name "Panel.rect" owner Panel kind "method" self 0
debug var   @Panel_area $t1 artificial            ; frontend geçicisi: debugger'da görünmez
debug var   @main $none name "empty"              ; kaynak adı IR adından farklı
```

## Ad alanı

Tüm saQut tipleri (struct, obj, string, array sarmalayıcıları) DWARF'ta `DW_TAG_namespace "saqut"` altında
üretilir; lldb'de `saqut::Rect` görünür. Bu, lldb'nin yerleşik biçimlendiricileriyle (ör. `Rect` → CGRect)
çakışmayı ön ek veya ayrılmış ad listesi olmadan çözer. Modüller gelince ad alanı modül adı olacak.

## Tip türü → DWARF eşlemesi

Her HeavyIR tip türünün burada bir satırı vardır; satırı olmayan tür varsa test paketi başarısız olur.

| HeavyIR tür | Örnek | DWARF | lldb'de görünüm |
|---|---|---|---|
| `void` | `func void @f()` | dönüş tipi yok (`DW_TAG_subroutine_type` ilk eleman boş) | — |
| `bool` | `bool` | `DW_TAG_base_type` "bool", 8 bit, `DW_ATE_boolean` | `(bool) b = true` |
| `int` | `i8..i64`, `u8..u64` | `DW_TAG_base_type` "i64"/"u32"…, `DW_ATE_signed` / `DW_ATE_unsigned` | `(long) area = 1200` |
| `float` | `f32`, `f64` | `DW_TAG_base_type` "f64", `DW_ATE_float` | `(double) x = 1.5` |
| `dec` | `dec` | `DW_TAG_base_type` "dec", 128 bit, `DW_ATE_signed` (ham değer × 10^18; `saqut dap` ondalık metin gösterir, gdb ham sayıyı) | `(decimal) price = 19.9` |
| `struct` | `struct Rect {…}` | `DW_TAG_structure_type` (görünen tür `"class"` ise `DW_TAG_class_type`), üyeler görünen adları ve DataLayout ofsetleriyle; değer olarak gömülü | `(Rect) r = (x = 0, y = 0, w = 40, h = 30)` |
| `obj` | `obj Panel {…}` | görünen tür `"class"` ise `DW_TAG_class_type`, değilse `DW_TAG_structure_type`; üyeler: yapay `__rc`, `__desc` + alanlar (görünen adlarla); değişkenlerde `DW_TAG_pointer_type` | `(Panel *) root`, `*root = { __rc, __desc, title, rect, kids, parent }` |
| `string` | `string` | pointer → `DW_TAG_structure_type` "string" { yapay `__rc`, `__desc`, `len`, `bytes`: `char[]` (sayısız alt aralık) }; baytlar bellekte NUL ile biter | `*title = (… len = 3, bytes = "ana")` |
| `array` | `array<Panel>` | pointer → `DW_TAG_structure_type` "array<Panel>" { yapay `__rc`, `__desc`, `len`, `cap`, `data`: `T*` } | `*kids = { len = 2, cap = 2, data = … }`, `parray 2 kids->data` |
| `opt` | `opt<Panel>` | hedef tipin pointer'ı ile aynı (null olabilen pointer) | `(Panel *) empty = NULL`, dolu: adres |
| `fn` | `fn(i64) -> i64` | `DW_TAG_pointer_type` adı "fn(i64) -> i64" (void hedefli) | adres |
| `stackref` | `stackref<i64>` | hedef tipin pointer'ı (`i64 *`) | adres; `*r` hedef değeri |
| `anyobj` | `anyobj<Speaker>` | `DW_TAG_pointer_type` adı "anyobj<Speaker>" (void hedefli; gerçek tip nesnenin desc'inde) | adres |
| `bound` | `bound(i64) -> bool` | `DW_TAG_structure_type` adı "bound(i64) -> bool", üyeler `fn`, `env` (void hedefli pointer) | `{fn = adres, env = adres}` |

### Fonksiyonlar
| Etiket | DWARF |
|---|---|
| görünen ad (`name "Panel.rect"`) | `DW_AT_name` = "Panel.rect"; IR adı (`Panel_rect`) `DW_AT_linkage_name` olarak ayrı kalır. Backtrace: `Panel.rect(self=…)` |
| sahip tip (`owner Panel`) | `DW_AT_scope`/üst DIE = sahip tipin composite'i (üye fonksiyon) |
| `self N` | N. parametre `DW_TAG_pointer_type` + `DW_AT_artificial` + object pointer (C++ `this` gibi); `frame variable` listesinde görünmez, adıyla erişilir |
| görünen tür (`kind "method"`) | DWARF'ta karşılığı yok → `.saqut_debug` fonksiyon tablosunda (linkage name ile eşlenir) |

### Değişkenler
| Durum | DWARF |
|---|---|
| `$değişken` | `DW_TAG_variable` (alloca + `dbg.declare`), tipi yukarıdaki tablodan |
| `name "x"` | `DW_AT_name` = kaynak adı |
| `artificial` | DWARF'a **hiç yazılmaz** (debugger'da görünmez) |
| indirgemenin ara değişkenleri (`$c1`, taşınan `%geçiciler`) | otomatik yapay → görünmez |
| `%param` | Clang gibi yığın yuvasına yazılır + `dbg.declare` (`-O0`'da her noktada okunabilir) |

## `.saqut_debug` bölümü (sürüm 1)

DWARF'a sığmayan dile özgü bilgi. Global sembol `__saqut_debug`, bölüm `.saqut_debug`; AOT'de ELF
bölümü olarak, JIT'te sembol adıyla erişilir. Pointer'lar yükleme anında yer değiştirilmiş (relocated)
adreslerdir.

```
offset 0   char     magic[8]   = "SQDBG\0\0\0"
offset 8   uint32   version    = 1
offset 12  uint32   typeCount
offset 16  uint32   fnCount
offset 20  uint32   (dolgu, 0)
offset 24  typeCount x {               // 32 bayt/kayıt; tanımlı her obj/struct tipi
             const char *dwarfName;    // DWARF'taki tip adı (görünen ad)
             const char *langKind;     // görünen tür metni ("class", "record", ...; boş olabilir)
             const TypeDesc *desc;     // tip tanımlayıcısı — heap nesnesi başlığındakiyle aynı adres
             const char *irName;       // HeavyIR tip adı
           }
           fnCount x {                 // 32 bayt/kayıt; debug etiketi olan fonksiyonlar
             const char *dwarfName;    // DW_AT_name (görünen ad, ör. "Panel.rect")
             const char *langKind;     // görünen tür ("method", "static", ...; boş olabilir)
             const char *linkageName;  // DW_AT_linkage_name / sembol adı (IR adı)
             const char *ownerName;    // sahip tipin DWARF adı veya NULL
           }
```
Bir heap nesnesinin başlığındaki `desc` adresi bu tabloda aranarak nesnenin DWARF tipi ve görünen türü
bulunur (ileride heap gezgini). Biçim değişirse `version` artar.
