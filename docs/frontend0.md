# frontend0 — atılacak mini frontend

**Kalıcı değildir.** Amacı gerçek `.sqt` programlarını `.sqt → HeavyIR → LightIR → LLVM` yolunda baştan sona çalıştırıp
(a) backend'de neyin eksik olduğunu ve (b) frontend'in RC (retain/release) yerleştirme sorumluluğunun pratikte ne kadar
ağır olduğunu ölçmektir. Sonuçlar: `docs/reports/frontend0.md`. Kod: `src/frontend0/`, sürücü: `src/driver/SqtDriver.cpp`.

```
saqut run   dosya.sqt [arg...]            JIT ile çalıştır (arg'lar main(string[] args)'a gider)
saqut build dosya.sqt [-o çıktı] [-g]     AOT yürütülebilir dosya
saqut run   dosya.sqt --emit-hir          üretilen HeavyIR'ı yazdır (çalıştırmaz)
saqut sqttest                             yalnızca tests/sqt ve tests/sqt-neg
```

## Dil (C tarzı, çok katı)

- Giriş: `void main(string[] args)`. Tek dosya, modül yok. İlk hatada durur; hata biçimi `dosya:satır:sütun: mesaj`.
- Tipler: `int` (i64), `float` (f64), `bool`, `byte` (u8), `string`, `T[]`, `struct` (değer), `class` (referans, yalnızca alan),
  `T?` (yalnızca class/string/dizi için; `opt<T>`). `struct` alanları referans içeremez.
- Örtük dönüşüm yok (`T` → `T?` ve `null` → `T?` hariç): `int(x)`, `float(x)`, `byte(x)`, `toString(x)` açık.
- Değişken bildirimi başlangıç değeri ister, `auto` yok, gölgeleme yasak, parametreler değişmez.
- Deyimler: `if/else`, `while`, `for`, `break`, `continue`, `return`, blok. Atama deyimdir (ifade değil). `+=`, `++`, `?:` yok.
- İfadeler: aritmetik, karşılaştırma, `&&`/`||` (kısa devre), `!`, tekli `-`, çağrı, `a.b`, `a[i]`, `s[i]` (byte),
  `new C{alan: değer, ...}` (tüm alanlar zorunlu), `new T[n]`, `s + t`, `.len`.
- `new T[n]` yalnızca sıfırlanabilir `T` için (sayılar, bool, byte, struct, `U?`); null olamayan referans elemanlar için
  yalnızca `new T[0]` + `push`.
- `T?` kullanımı: yalnızca yerel değişken/parametrede akış duyarlı daraltma (`if (x != null)`, `x == null` + return/break,
  `&&`/`||`, `while`). Alanlarda daraltma yok.
- Yerleşikler: `print`, `println`, `toString(int|float|bool)`, `push(a, x)`.
- Erişilemeyen kod ve eksik `return` derleme hatasıdır.

## RC modeli (özet; ayrıntı ve ölçümler raporda)

`docs/heavyir-lowering.md` "Sahiplik sözleşmesi" birebir: çağrı/obj_new/string_concat sonucu +1, parametre ödünç, alan/eleman
okuması ödünç, yazma taşır. Frontend:

- Referans tipli her yerel bir `opt<T>` slotudur (null olamayan referans `$değişken` HeavyIR'da başlangıç alamaz).
- İfade değerleri `Plain / Stable / Volatile / Owned`. `Volatile` (alan/eleman okuması) bir çağrı boyunca veya sonraki
  operandda bir çağrı varsa retain edilir. Sahipli geçiciler tüketildikten sonra release edilir.
- Yazma yerleri (yerel, alan, eleman, `obj_new`, `push`, `return`) sahipli değer ister: ödünç değer retain edilir.
- Atama: yeni değer → eski değeri release → yaz (alan/eleman: eski değeri oku, yaz, release).
- Kapsam sonu, `break`, `continue`, `return`: o ana kadar bildirilmiş referans yerellerin hepsi release edilir.
- `&&`/`||` blok böldüğü için kendinden önceki sahipli/ödünç `%geçici`ler `$` slotlarına taşınır (spill).

Test altyapısı: `tests/sqt/*.sqt` (JIT -O3, JIT -O0, AOT; çıktı + sızıntı sayacı + lldb senaryosu), `tests/sqt-neg/*.sqt`,
`scripts/fe0_mutation.sh` (RC kurallarını bilerek bozan mutasyon taraması, `FE0_MUTATE=N`), `scripts/fe0_rc_stats.py`.
