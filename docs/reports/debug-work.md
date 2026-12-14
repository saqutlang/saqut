# DWARF ve debug sözleşmesi — çalışma raporu

İlke: debug sözleşmesi kalıcı katmanda (backend) yaşar; frontend sadece doldurur. Sözleşme derleme
anında HeavyIR'a yazılır, backend onu DWARF'a taşır; debug anında sadece debugger ve çalışan program
vardır. HeavyIR dil kavramlarını (class, interface…) bilmez; onlar sadece anlaşılmadan taşınan açık
veri olarak debug etiketlerinde görünür.

Aşamalar sırayla yapılır; bir aşamanın testleri tam geçmeden sonrakine geçilmez.

---

## Aşama 0 — Önceki soruların cevapları ✅ TAMAMLANDI

### 0.1 `struct_new` başlangıç değeri olabilir
- `struct_new`, `$değişken` başlangıç değeri olabilen sahipli komutlar listesine eklendi
  (alanları taşıdığı için sonuç sahipli). Liste: `obj_new`, `array_new`, `struct_new`,
  `string_concat`, `call`.
- Pozitif test: `tests/hir/struct_var.hir` (string alanlı struct `$değişkende`, `field_set`,
  `release Pair $p` ile alanları bırakılıyor, sızıntı 0).
- Negatif testler: `var_init_struct_eksik.hir` (eksik alan), `var_init_struct_tip.hir`
  (sonuç tipi uyuşmazlığı); `var_init_sahipsiz.hir` mesajı yeni listeyle güncellendi.

### 0.2 Tip tanımlayıcısı (TypeDesc)
- **Ortak başlık:** tüm heap nesneleri `{ i64 rc, ptr desc }` ile başlar; string dahil
  (string artık `{rc, desc, len, bytes}`, nesne başına +8 bayt).
- **Tanımlayıcı** (`src/runtime/rt.h`, `rt::TypeDesc`, sürüm 1, 64 bayt, `static_assert` ile
  sabitlenmiş yerleşim): `version` (ofset 0), `kind` (1 obj, 2 array, 3 string, 4 struct),
  `name`, `size`, `drop` (referans alanı yoksa null), `elem` + `elemCode` + `elemSize` (array),
  `fieldCount` + `fields` (FieldDesc: ad, ofset, hedef tanımlayıcı, TypeCode, bayraklar
  OWNED_REF/NULLABLE/HAS_REFS).
- Salt okunur global olarak derleme zamanında üretilir: `desc.<Tip>` (dışa açık sembol).
  String'in tek tanımlayıcısı runtime'daki `rt_desc_string` (runtime da string üretir).
- Ofset ve boyutları **LLVM DataLayout hesaplar**: LightIR'a `sizeof(T)`, `offsetof(T, i)` ve
  bayt dizisi sabitleri eklendi (print/parse/lowering dahil). Ofsetler elle tahmin edilmez.
- Runtime: tüm heap nesneleri `rt_new(desc, size)` ile doğar; `rt_release_dead` desc'e bakarak
  `drop` çağırır, array ise veri bloğunu da verir. `rt_array_new`/`rt_array_grow` eleman boyutunu
  tanımlayıcıdan alır. Üretilen kod artık hiç `rt_alloc`/`rt_free` çağırmaz.
- `drop.<Tip>` sadece referans alanlarını/elemanlarını release eder.

### Test sonuçları
| Paket | Sonuç |
|---|---|
| `saqut test` (normal) | LightIR 15/15, HeavyIR 93/93 |
| `saqut test` (ASan derlemesi, JIT kodu da enstrümante) | LightIR 15/15, HeavyIR 93/93, sıfır ASan hatası |
| desc denetimi (her test programı, debug modunda) | 10 003 006 heap nesnesinin başlığı (sürüm + tür) doğumda **ve** ölümde doğrulandı; oluşturulan = doğrulanan |
| desc dedektörünün kendi testi | bozuk sürümlü tanımlayıcı → çıkış 102 ✓ |
| tanımlayıcı içeriği testi | Node (kendine referans `next: opt<Node>`), Item (referanssız → drop null, u32 kodu), Pair (değer struct, string alanı → `rt_desc_string`), Holder (gömülü struct HAS_REFS, array alanı), `array<Item>` (eleman desc/kod/boyut) ✓ |
| 10M düğüm, `ulimit -s 256` | çıkış 0 (stack taşmadı, sızıntı 0) |

### Performans
| Ölçüm (5000 eleman, -O3) | Süre |
|---|---|
| sortByIntField, Aşama 0 öncesi | ~34 ms |
| sortByIntField, tanımlayıcılarla | 33,6 – 34,8 ms (5 ölçüm) — değişim yok |
| v1 `--jit` | ~720 ms |

### Kararlar
1. Struct değer tiplerinin de tanımlayıcısı var (`kind = 4`), ama hiçbir başlıkta görünmez;
   sadece alan tablolarında gömülü struct'ın yerleşimini anlatır (heap gezgini struct içindeki
   referansları bulabilsin diye).
2. Tanımlı her obj/struct tipinin tanımlayıcısı kullanılmasa da üretilir (debugger her tipi
   bulabilsin). Dizi tanımlayıcıları kullanıldıkları/alan tipinde geçtikleri yerde üretilir.
3. Alan tablosu, `FieldDesc[N]` ile aynı yerleşime sahip düz bir struct global olarak üretilir;
   LightIR'a iç içe aggregate sabiti eklemek gerekmedi.
4. Debug denetimi doğum + ölüm anında yapılır (kayıt tablosu tutmaz): sızıntı 0 olduğundan her
   nesne ölür, dolayısıyla her nesnenin başlığı canlıyken en az iki kez doğrulanmış olur.
   10M nesnelik testte bile ek bellek gerektirmez. Bozuk başlık → çıkış 102.
5. Tanımlayıcı sembolleri dışa açık (`desc.<Tip>`): `.saqut_debug` eşlemesi ve testler adıyla bulur.

---

## Aşama 1 — HeavyIR debug etiketleri ✅ TAMAMLANDI

### Sözdizimi
Etiketler semantik satırlardan tamamen ayrı, üst seviye `debug` satırlarıdır (parser 5. geçişte
okur; geçiş 1–4 atlar). Değerler sadece `"metin"`, tip adı, sayı veya bayraktır; parser çıkarım yapmaz.
```
debug type Panel name "Panel" kind "class"          ; görünen ad, görünen tür (serbest metin)
debug field Panel.children name "kids"              ; alanın görünen adı
debug func @Panel_rect name "Panel.rect" owner Panel kind "method" self 0
debug var @Panel_area $t1 artificial                ; frontend geçicisi: debugger'da görünmez
debug var @main $none name "empty"                  ; kaynak adı IR adından farklı
```
Printer tip/alan etiketlerini tip tanımlarından sonra, func/var etiketlerini ilgili fonksiyondan
hemen sonra yazar. Görünen tür metni (`class`, `record`, `abcd`…) backend için anlamsızdır.

### Doğrulama
- Parser: tanımsız tip / alan / fonksiyon / değişken / sahip tip, aynı hedefe iki etiket, boş metin,
  bilinmeyen anahtar → `satır:sütun` hatası.
- Verifier: self indeksi parametre aralığında, self parametresinin tipi sahip tip, self varsa owner zorunlu.

### Test sonuçları
| Test | Sonuç |
|---|---|
| `saqut test` normal / ASan | HeavyIR 159/159, LightIR 15/15 (ikisi de) |
| Yeni etiketli program `panel.hir` (class Panel, metotlar, yapay değişken, string/array/opt) | ✓ |
| Etiket eklenen programlar: `list.hir`, `structs.hir` | ✓ |
| print → parse → print (etiketler dahil) | her `.hir` için ✓ |
| **KRİTİK: etiketler silinince** (her `tests/hir/*.hir`): etiketsiz metin etiket içermiyor, indirgenmiş LightIR metni birebir aynı, program çıktısı + çıkış kodu birebir aynı | 17 programın hepsinde ✓ |
| Negatif: `tests/neg-hir/dbg_*.hir` (10 dosya) | ✓ |

### Kararlar
1. Etiketler ayrı satırlarda: silinmeleri semantik metne dokunmaz; kritik test bu yüzden net.
2. Kritik test sadece çıktıyı değil **indirgenmiş LightIR metnini** de karşılaştırır (debug kapalıyken):
   etiketlerin koda sızmadığının yapısal kanıtı.
3. Fonksiyon IR adı (`@Panel_rect`) linkage name olarak kalır; görünen ad (`Panel.rect`) sadece etiket.
4. self parametresinin tipi sahip tipin kendisi olmalı (opt veya başka tip kabul edilmez).

### Ortam
- lldb 23.1.5 kuruldu (Aşama 3 bağımlılığı), llvm-dwarfdump 23.1.5 mevcut.

---

## Aşama 2 — DWARF üretimi ✅ TAMAMLANDI

### Yapılanlar
- **LightIR debug tip modeli** (`lir::DIType`: basic / struct|class / pointer / flexarray; üye ofsetlerini
  LLVM DataLayout hesaplar), fonksiyon etiketleri (görünen ad, sahip, self, dönüş/parametre tipleri),
  değişken etiketleri (tip, kaynak adı, yapay), global `section`. Metin biçimi: `!N = ditype …`,
  `debug func|var …`; print/parse tur testi debug açık indirgemeyi de kapsar.
- **LLVM tarafı** (`backend/Lowering.cpp`): kendine referans veren tipler için geçici composite +
  `replaceTemporary`; metotlar sahip sınıfın kapsamında, `DW_AT_name` = görünen ad, `DW_AT_linkage_name`
  = IR adı; self = yapay object pointer; yapay değişkenler DWARF'a yazılmaz; parametreler Clang gibi
  yığın yuvası + `dbg.declare`.
- **HeavyIR indirgemesi** (`LowerOptions::debug`): tip eşlemesi (tablo: `docs/heavyir-debug.md`),
  derleyici ara değişkenleri otomatik yapay, `.saqut_debug` v1 (tip ve fonksiyon tabloları).
- **String baytları NUL ile biter** (len saymaz): lldb `char[]` üyeyi metin olarak gösterir.
- **AOT**: `saqut build x.hir [-g] [-O0..3] [-o çıktı]` → object (`backend::emitObject`, PIC) +
  `libsaqutrt.a` (`c++ … -Wl,-O0`). C `main` köprüsü: `rt_aot_init` → `saqut_main` → `rt_aot_finish`
  (sızıntı kontrolü JIT ile aynı; `SAQUT_RT_CHECKS=1` desc denetimi).
- **JIT**: ORC + GDB JIT arayüzü (`--debug`); lldb'de `settings set plugin.jit-loader.gdb.enable on`.

### Doğrulama (elle, Aşama 3'te otomatikleşecek)
| Kontrol | Sonuç |
|---|---|
| 17 test programının AOT `-g` derlemesi, `llvm-dwarfdump --verify` | hepsi "No errors" |
| JIT + lldb, `panel.sqt:11` breakpoint | `Panel.area(self=…)` içinde durdu; `bt` → `main at panel.sqt:23` |
| frame variable | `*title` → `bytes = "ana"`; `*kids` → len/cap/data, `parray 2`; `*root` alanları görünen adlarla (`kids`); `empty = NULL`; yapay `$t1` listede yok; `self` listede yok ama adıyla erişilir |
| finish | `Return value: 1200` (JIT ve AOT) |
| AOT + lldb | aynı sonuçlar; `next` satır satır ilerliyor |
| `saqut test` | 176/176 |

### Kararlar
1. **DW_AT_name = tam görünen ad ("Panel.rect")**, kapsam = sahip sınıf. Deneyle doğrulandı: kısa ad ("rect")
   + sınıf kapsamı, lldb'de (dil C) sadece "rect" gösteriyor.
2. **String baytları NUL ile biter**: lldb esnek `char[]` üyeyi NUL'a kadar metin olarak gösterir (deneyle
   doğrulandı). Nesne başına +1 bayt; `len` değişmez.
3. **`-Wl,-O0` ile linkleme**: sistem `c++`'sı ld'ye `-O1` geçiriyor; GNU ld string sonek birleştirmesi
   yapınca `.debug_str_offsets` girdileri başka string'lerin ortasına düşüyor (geçerli ama
   `llvm-dwarfdump --verify` reddediyor). Kanıt: object tek başına 0 hata, `-Wl,-O0` veya gold ile 0 hata.
4. obj başlığı (`__rc`, `__desc`) DWARF'ta yapay üye olarak görünür: debugger nesnenin gerçek yerleşimini görür.
5. `opt<T>` için ayrı bir DWARF tipi yok: hedefin pointer tipiyle aynı (null = `NULL`).
6. `.saqut_debug` v1 fonksiyon tablosunu da içerir (görünen tür "method"/"static" DWARF'a sığmaz).
7. lldb'nin yerleşik biçimlendiricileri bazı adları sahiplenir (ör. "Rect" → macOS CGRect özeti); test
   programında tip adı `Bounds` seçildi. Bu bir lldb davranışı; frontend'in bilmesi gereken bir not.

---

## Aşama 3 — Testler ✅ TAMAMLANDI

`saqut test` artık `src/driver/DebugTests.cpp`'yi de çalıştırır (normal + ASan derlemesinde).

| Test | Sonuç |
|---|---|
| lldb ve llvm-dwarfdump/llvm-readelf **zorunlu**: yoksa açık mesajla FAIL (atlanmaz) | ✓ — yokluk yolu `SAQUT_TEST_HIDE_TOOL=lldb` ile sınandı: "lldb bulunamadı: … ZORUNLU bağımlılık" → paket BAŞARISIZ |
| `docs/heavyir-debug.md` tablosunda her HeavyIR tip türünün satırı (`typeKindName` ile 10 tür) | ✓ — bir satır silinince test yakaladı |
| 17 programın AOT `-g -O0` ve `-g -O2` derlemesi (34 binary) `llvm-dwarfdump --verify` | 34/34 "No errors." |
| Debug bayrağı: `-g` ile `.saqut_debug` + `__saqut_debug` + `panel.sqt` CU var; `-g`'siz yok, `desc.*` yine var, program çalışır | ✓ |
| `.saqut_debug` v1 içeriği (JIT, sembolden): magic/sürüm, 2 tip + 2 fonksiyon kaydı, Panel → "class" + `desc.Panel` adresi eşleşir, `Panel.rect` → "method"/`Panel_rect`/"Panel" | ✓ |
| **lldb AOT** ve **lldb JIT** (aynı senaryo, ayrı ayrı): | |
| · `panel.sqt:21` ve `:11` breakpoint'te durur | ✓ ✓ |
| · tamsayılar (`area = 0`, `root->rect.w = 40`), opt null (`empty = NULL`) ve dolu (`some = 0x…`) | ✓ ✓ |
| · string metin olarak (`len = 3`, `bytes = "ana"`) | ✓ ✓ |
| · array len/cap ve elemanları (`parray 2 kids->data`) | ✓ ✓ |
| · obj alanları görünen adlarla (`kids`, `parent = NULL`, gömülü `rect`) | ✓ ✓ |
| · yapay değişkenler (`$t1`, derleyici geçicileri, `self`) `frame variable` listesinde yok; `*self` adıyla erişilir | ✓ ✓ |
| · `bt`: `Panel.area(self=…)` ← `main at panel.sqt:23` | ✓ ✓ |
| · `finish`: `Return value: (long) … = 1200` | ✓ ✓ |
| · `next` adım dizisi = 24 25 26 27 | ✓ ✓ |
| Toplam | LightIR 15/15, HeavyIR 176/176, debug 77/77 (normal ve ASan) |

### Bulunan ve düzeltilen sorunlar
1. **JIT'te `next` host çağrısının üzerinden atlayamıyordu** (24'ten sonra programın sonuna koşuyordu).
   lldb `step` günlüğüyle teşhis: ±2 GB ötedeki host fonksiyonuna yapılan çağrı, JIT belleğindeki
   sembolsüz bir PLT stub'ından (`jmp *[GOT]`) geçiyor; lldb stub'ı çerçeve sanıp yanlış dönüş adresine
   koşuyordu. Çözüm: **debug modunda JIT büyük kod modeliyle** derlenir (uzak çağrılar `movabs + call reg`,
   stub yok). Ayrıca debug açıkken fonksiyonlara asenkron unwind tablosu (`uwtable`) eklenir.
2. lldb'nin yerleşik "Rect" biçimlendiricisi tip adıyla çakışıyordu → test tipi `Bounds`. (Sonradan çözüldü: tüm tipler `saqut` ad alanında; test tipi `Rect`'e geri alındı. Bkz. docs/reports/frontend0.md Adım 0.)

### Performans (sortByIntField, 5000 eleman)
| Mod | Süre |
|---|---|
| Aşama 0 öncesi, JIT -O3 | ~34 ms |
| Şimdi, JIT -O3 | 33,0 – 34,6 ms (5 ölçüm) |
| JIT -O3 `--debug` (DWARF + büyük kod modeli + desc denetimi) | 30,0 – 30,8 ms |
| AOT -O3 (sürecin tamamı) | 0,02 s |
| v1 `--jit` | ~720 ms |

### Kararlar
1. Debug testleri tek bir zengin program (`panel.hir`) üzerinde, AOT ve JIT için aynı lldb betiğiyle;
   beklenen metinler sırayla aranır (rastgele eşleşmeyi önler).
2. DWARF doğrulaması her programın hem -O0 hem -O2 `-g` derlemesinde yapılır.
3. Yokluk yolu, aracı kaldırmadan sınanabilsin diye yalnızca teste özel `SAQUT_TEST_HIDE_TOOL` ortam değişkeni.
