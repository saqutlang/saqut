# saQut v2 dil kararları (toplu)

> #309'daki 7 tur, #315, #331, #332, #333 ve 2026-12-17 sohbetlerindeki kararlar (bu belgede **tur 8** ve **tur 9**) tek yerde,
> birbirini değiştirenler son hâliyle. Kaynak sütunu kararın nereden geldiğini gösterir. Üst düzey mimari kararlar
> `HANDOFF.md` §4'te; bu belge dilin yazımı ve anlamı içindir. Burada "değişti" diye işaretli maddeler HANDOFF §4'teki
> karşılığını günceller (§4'te not var). Örnek programlar: `pseudo/syntax/`, `pseudo/callhost/`.
> Bir madde burada yoksa karar verilmemiştir: tahmin edilmez, soru yazılır.

## 1. Temel yazım

| # | Kural | Kaynak |
|---|---|---|
| 1.1 | Tip her zaman yazılır; `auto` ve tip çıkarımı yok. `let a = 5;` hata. (Tek istisna: generic çağrıda tip argümanı, 7.3.) | #309 t1/1 |
| 1.2 | Değişken `let isim : tip = değer;`, değişmez `const isim : tip = değer;`. `const`'a atama hata. Başlatıcı zorunlu; başlatıcısız yalnız yerel `let` ve kesin atama kuralıyla (her yolda okunmadan önce atanmalı). | #309 t1 ek2, HANDOFF #10 |
| 1.3 | `const` sığdır: yalnız bağ değişmez. `const a : int[]` ise `a[0] = 1` serbest, `a = b` hata. | tur 8 |
| 1.4 | Toplu tanım virgülle: `let x : int = 5, y : int = x + 1;` (soldan sağa). | #309 t1/3 |
| 1.5 | Komutlar `;` ile biter; `}` ile biten bloktan sonra gerekmez; değer olarak kullanılan `if`/`for`/`switch` bildirimin parçası olduğundan sonunda `;` ister. | #309 t2/4 |
| 1.6 | `if`, `while`, `for`, `switch` koşulu parantezli. | #309 t2/5 |
| 1.7 | Ternary `a ? b : c` yok; `?` yalnız hata iletme. | #309 t1 ek2 |
| 1.8 | `++`/`--` yok (`+= 1`). Bileşik atama yalnız `+= -= *= /= %=`. | #311 |
| 1.9 | `let` yalnız komut olarak ve `for` başlığında yazılır. `if let` yok. | tur 8 |
| 1.10 | Sayı sabitleri: onluk, `0x` onaltılık (büyük `0X` yok), `0.07e+3`. Baştaki sıfır (`007`), `_`, `0b`, `0o` hata. `char` tipi yok. | #309 t2/3, #311 |
| 1.11 | Kaçışlar: `\n \t \r \\ \" \xHH`; `{{`/`}}` düz parantez. String içine değer gömme (`"{x}"`) PARKING'de. | #311, #309 t2/3 |

## 2. Tipler ve sayılar

| # | Kural | Kaynak |
|---|---|---|
| 2.1 | Sayı tipleri: `byte` (u8), `int` (i32), `uint` (u32), `long` (i64), `ulong` (u64), `double` (f64). `float`, `decimal` yok. | #309 t2/2 |
| 2.2 | Diğer temel tipler: `bool`, `string` (değiştirilemez UTF-8), `void` (yalnız dönüş). | HANDOFF #5 |
| 2.3 | Örtük dönüşüm yok. İşaretli/işaretsiz karışık işlem hata. İki tarafın tipi birebir aynı olmalı. | #309 t2/2 |
| 2.4 | Tam sayı sabitinin tipi bağlamdan gelir; sığmıyorsa hata. Bağlam yoksa `int`, noktalı sabit her zaman `double`. Kesirli sabit tam sayıya yazılamaz. | #309 t3/2 |
| 2.5 | `as` operandı bağlam almaz: `4294967295 as ulong` hata (sabit önce `int`). | tur 8 |
| 2.6 | Aritmetik taşma, sıfıra bölme, dizi sınır aşımı **panic**; kapatılamaz. | HANDOFF #13 |
| 2.7 | Kaydırma: miktar ≥ bit genişliği panic; işaretli `>>` aritmetik (işaret biti çoğalır). | tur 8 |
| 2.8 | Tekli `-` yalnız işaretli tam sayı ve `double`; `~` yalnız tam sayı; `!` yalnız `bool`. | #312 |
| 2.9 | Öncelik (düşükten yükseğe): `??` · `||` · `&&` · `== !=` · `< <= > >=` · `|` · `^` · `&` · `<< >>` · `+ -` · `* / %` · `as` · tekli · sonek. `|` `^` `&` karşılaştırmadan sıkı bağlanır (C'den farklı). Karşılaştırmalar zincirlenmez. | #311 |
| 2.10 | `&&`, `||` kısa devre yapar; işlenenler soldan sağa değerlendirilir. | #312 |

## 3. `as` dönüşümü (tur 8 ile değişti)

Düz `as` **panic vermez**; işlemcinin en ucuz yaptığı somut, belgelenmiş davranışı uygular. Niyet farklıysa `as<mod>` yazılır.

| # | Kaynak → hedef | Düz `as` | Kaynak |
|---|---|---|---|
| 3.1 | Genişletme (`byte → int`, `int → long`, `uint → ulong`, tam sayı → `double`) | değer korunur | #309 t3 |
| 3.2 | Tam sayı daraltma ve işaret değişimi (`int → byte`, `long → int`, `int → uint`) | alt bitler alınır: `300 as byte == 44`, `-1 as uint == 4294967295` (`x & 0xFF…` gibi) | tur 8 |
| 3.3 | `double → int/uint/long/ulong` | kesir atılır (sıfıra doğru, `-7.9 → -7`); sığmayan değer sınıra yapıştırılır; `NaN → 0` | tur 8 |
| 3.4 | `double → byte` | **derleme hatası**; `x as int as byte` yazılır | tur 8 |
| 3.5 | `string → sayı` | JS `parseInt`/`parseFloat` gibi: baştaki geçerli kısım alınır (`"12x" → 12`), hiç rakam yoksa `0`. Katı ayrıştırma için `int.parse(s) : Result<int>` (12.2) | tur 8 |
| 3.6 | Mod `as<wrap>` | alt bitler (düz `as` ile aynı; açık niyet için kalır). Yalnız tam sayılar | #309 t3, tur 8 |
| 3.7 | Mod `as<clamp>` | sınıra yapıştırır (`300 → 255`, `-1 → 0`). Yalnız tam sayılar | #309 t3 |
| 3.8 | Modlar `as<truncate|round|floor|ceil>` | `double → tam sayı`; `round` .5'i sıfırdan uzağa; sığmayan sınıra, `NaN → 0` (panic yok) | #309 t3, tur 8 |
| 3.9 | `promotion` modu yok; `double → double` kırpma `Math.trunc(x)`. | #309 t3 |

HANDOFF #13'teki "daraltma taşması panic" maddesi `as` için kalkmıştır; diğer panic'ler (2.6) aynen geçerli.

## 4. Fonksiyonlar

| # | Kural | Kaynak |
|---|---|---|
| 4.1 | C++ tarzı: `DönüşTipi isim(p : tip, q : tip) { }`; dönüş yoksa `void`. `fn` yazımı kaldırıldı. `inline` yok. | #309 t2/1 |
| 4.2 | İç içe fonksiyon tanımı yok. | #311 |
| 4.3 | Parametre ödünçtür (çağıran sahibi). Parametreye atama serbest ve yalnız yerel bağı değiştirir; çağıranın değişkeni değişmez. | #332 |
| 4.4 | İç blokta gölgeleme serbest; fonksiyon gövdesinin üst düzeyi parametre kapsamındadır (`let p` ile parametre `p` yeniden tanımlanamaz). | #332 |
| 4.5 | Aşırı yükleme: aynı ad, farklı parametre listesi. Seçim yalnız tam eşleşme; örtük dönüşüm ve "en iyi eşleşme" yok; birden fazla aday `ambiguous call`. Çıplak sabit `int`/`double`; aşırı yüklemeli çağrı argümanında bağlam yok. | #309 t7 |
| 4.6 | Yalnız dönüş tipiyle ayrılan iki fonksiyon hata (2.0.2'de yeniden konuşulacak, #330). | #309 t7 |
| 4.7 | Değişken sayıda parametre: `...isim : T[]`, son parametre, bir kez; sıfır argüman boş dizi; hazır dizi `...arr` ile; sürüm 2.0.1 (#329). | #309 t6 |
| 4.8 | `main`: `int main()` ya da `void main()`. Giriş dosyasında **ya** `main` **ya** üst seviye kod bulunur, ikisi birden hata. | #312, tur 8 |

## 5. Lambda (tur 8 ile değişti; HANDOFF #43 ve #309 tur 4'ün yerine)

| # | Kural | Kaynak |
|---|---|---|
| 5.1 | Yazım: `DönüşTipi(p : tip) { ... }`; parametresiz `int() { ... }`. Parametre tipi zorunlu. | #309 t3/3 |
| 5.2 | Fonksiyon tipi `bool(int)` (dönüş önce) **yalnız parametre tipi** olarak yazılabilir. | #309 t3/4, tur 8 |
| 5.3 | Lambda yalnız bir çağrının **argümanı olarak, yerinde** oluşturulur. Alan fonksiyon onu çağırabilir ya da başka bir fonksiyona argüman olarak **iletebilir**. | tur 8 |
| 5.4 | Başka hiçbir kullanım yok: `let`'te tutulamaz, `return` edilemez, alana/diziye konamaz, generic argümanı olamaz. | tur 8 |
| 5.5 | İsimli fonksiyon değer olarak verilemez (`apply(xs, multiply)` hata); gerekirse lambda ile sarılır. | tur 8 |
| 5.6 | Lambda dış yerelleri doğrudan okur ve yazar (gizli struct/RC yok); `const` yerele yazmak hata. | #309 t4 |
| 5.7 | Fonksiyonların veri olarak saklanması 2.7'de yeniden konuşulacak. | tur 8 |
| 5.8 | Uygulama: yakalanan yereller çağıranın yığınında bir ortamda durur; lambda = fonksiyon adresi + ortamın adresi. HIR'a kaçamayan yığın referansı mekanizması eklenir (heap yok, RC yok). | tur 9 |

## 6. Kontrol akışı ve ifadeler

| # | Kural | Kaynak |
|---|---|---|
| 6.1 | `if/else if/else`, `while`, klasik `for(;;)`, `break`, `continue`, `return`. | #312 |
| 6.2 | `if`, `switch`, `while`, `for` ifade olabilir; değer `yield` ile verilir. | #309 t1/8 |
| 6.3 | Değerli `if`: `else` varsa ve her dal `yield` ediyorsa tip `T`; **`else` yoksa tip `opt<T>`** (koşul yanlışsa `null`). Dalların tipi aynı olmalı; dallardan biri `opt<T>` ise sonuç `opt<T>`. Dal `yield` yerine `return`/`break`/panic ile çıkabilir. | #309 t1/8, tur 8 |
| 6.4 | Değerli `switch`: `default` varsa ya da enum'un bütün değerleri yazılmışsa tip `T`, değilse `opt<T>`. | tur 8 |
| 6.5 | Döngü ifadesi: her `yield` diziye bir eleman ekler; 0 tur boş dizi; `break` toplamayı bitirir. Tip `T[]`. | #309 t1/8, t5/5 |
| 6.6 | `switch (x) { case 1: ...; case 2, 3: ...; default: ...; }` — düşme (fallthrough) yok, her `case` kendi komutlarını çalıştırır. Enum üzerinde switch bütün değerleri ele almak zorunda (`default` ya da tüm değerler). | tur 8 |
| 6.7 | for-each: `for (const e : T in dizi)` / `for (let e : T in dizi)`. `T` dizinin eleman tipiyle birebir aynı; indeks yok; `let e` yerel kopya (diziye geri yazmaz); döngü sırasında dizinin boyu değişirse panic; frontend klasik `for`'a indirger. | #309 t5 |
| 6.8 | Atama ve bildirimde hesaplanan tip hedef tiple birebir aynı olmalı; tek örtük adım `T → opt<T>`. | #309 t3/2, tur 8 |

## 7. Struct, class, enum, generics

| # | Kural | Kaynak |
|---|---|---|
| 7.1 | `struct Ad { alan : tip; }`: yalnız alan; metot ve varsayılan değer yok. Struct **referans** tipidir: atama ve parametre aynı nesneyi paylaşır, alan yazma her yerde görünür. | #309 t2/7, #315 |
| 7.2 | Struct sabiti yalnız isimli: `{x = 1, y = 2}`; tip bağlamdan gelir (bildirim, parametre, dönüş, alan, dizi elemanı). Sıra serbest. `opt` olmayan her alan zorunlu; verilmeyen `opt` alan `null`. Sıralı `{1, 2}`, eksik/fazla/yinelenen/bilinmeyen alan hata. | #309 t2/7, #315 |
| 7.3 | Nominal: aynı alanlı farklı struct'lar birbirine atanamaz. Struct'ta `==` hata. Demet (tuple) yok; birden çok değer isimli struct ile döner. | HANDOFF #48, #309 t1 düzeltme, #315 |
| 7.4 | Alanlar referans içerebilir (string, dizi, struct). Kendine referans yalnız `opt` üzerinden: `next : opt<Node>`; döngü kurulabilir. `weak` yok; döngü RC ile serbest kalmaz (belgelenmiş sızıntı). | tur 8 (HANDOFF #40 değişti) |
| 7.5 | Class: C#/Java örnek alınır. Alanlar `public`/`private` (varsayılan private), `public { }` / `private { }` grupları, alan varsayılan değeri serbest. Yapıcı `Ad(p : tip) { this.x = p; }`; yapıcının sonunda her alan atanmış olmalı. Nesne `new Ad(...)`. `new` yalnız class için. | #309 t1/2-3, tur 8 |
| 7.6 | Kalıtım: `class Dog extends Animal implements Pet`. Tekli kalıtım + interface. Metotlar varsayılan non-virtual; `virtual` ve `override` zorunlu. Backend sınıf bilmez (HANDOFF #42). | HANDOFF #42, tur 8 |
| 7.7 | Generics: `class Box<T>`, `T first<T>(items : T[])`. Çağrıda tip argümanı argümanlardan çıkarılır (`first(xs)`); argümandan çıkmayan yerde (ör. `new Box<int>()`) açık yazılır. Monomorphization (HANDOFF #41). | tur 8 |
| 7.8 | Enum: `enum Color { Red, Green = 2 }`; erişim `Color.Red`; `c as int`; `int → enum` `Color.from(n) : Result<Color>`. Örtük enum↔int yok. | HANDOFF #49-50, tur 8 |
| 7.9 | Class ayrıntıları: taban yapıcı `super(...)` ile çağrılır; interface metodu gövdesiz `string speak();`; niteleyici sırası `public virtual string f()`; alana erişimde `this.` zorunlu; erişim düzeyleri `private` (varsayılan), `protected` (alt sınıflar), `public`. | tur 9 |
| 7.11 | Yapıcının varsayılan erişimi `public`; alan ve metotlar varsayılan `private` kalır. Bir sınıfta tek yapıcı. | #309 (2026-12-18) |
| 7.10 | Generic kısıtı tanımda yazılır: `int countEqual<T : Equatable>(...)`. Kısıtsız `T` üzerinde `==`/`<` hata. Yerleşik kısıtlar: `Equatable` (`==`, `!=`), `Comparable` (`<`, `<=`, `>`, `>=` ve `Equatable`). Kısıtı karşılamayan tip argümanı çağrı yerinde hata. | tur 9 |

## 8. Null ve hata

| # | Kural | Kaynak |
|---|---|---|
| 8.1 | Null olabilen tek tip `opt<T>`; `int?` yok. `null` yalnız `opt` beklenen yere yazılır. | HANDOFF #4, #309 t1 ek2 |
| 8.2 | `x ?? y`: `x` `opt<T>` (ya da `Result<T>`) olmak zorunda; sonuç `y`'nin tipi (`y` `T` ise `T`, `opt<T>` ise `opt<T>`). Solu hiç null olamayan `??` hata. Tek katman açar. | #309 t1/6, tur 8 |
| 8.3 | `x else { ...; yield y; }`: `??`'nin blok hâli; blok `yield` ya da `return`/`break`/panic ile biter. | #309 t1/7, tur 8 |
| 8.4 | Alan yolunda daraltma yok: `if (a.b != null)` sonrası `a.b` hâlâ `opt`. | #309 t1/11 |
| 8.5 | Hata dönen fonksiyon `Result<T>` döndürür; `return Error("mesaj")` hata, düz `return değer` başarı. `Result` olmayan fonksiyon `Error` döndüremez. | #309 t1/5 |
| 8.6 | `?` hatayı yukarı iletir (fonksiyon `Result` dönmeli). `catch e { ...; yield v; }` hatayı karşılar; `e.message : string`. Hata değeri yerleşik `Error { message : string }`. | #309 t1/6-7, tur 8 |
| 8.7 | Panic yakalanmaz; try-catch yok. `Result<opt<T>>` sırası stdlib'de kullanılır. | HANDOFF #14, #309 t1/6 |

## 9. Diziler

| # | Kural | Kaynak |
|---|---|---|
| 9.1 | `T[]` (iç içe `T[][]`). Dizi referans tipidir. | #333, #315 |
| 9.2 | Sabit `[1, 2, 3]`; eleman tipi bağlamdan; `[]` yalnız tipi belli yerde; `[1, 2.0]` hata. | #333 |
| 9.3 | `a[i]`, `a[i] = v`; indeks `int`; sınır dışı panic. | #333 |
| 9.4 | n elemanlı dizi: `T.create(n)` sıfır/boş ile dolu (`int.create(256)`, `bool.create(n)`, `string.create(n)` boş string'lerle); `T.create(n, değer)` verilen değerle. Negatif `n` panic. Referans elemanlı tiplerde (struct, dizi, class) `create` derleme hatası (aynı nesne paylaşılırdı). | tur 8 (#331 kapandı) |

## 10. Yerleşik üyeler (callhost)

| # | Kural | Kaynak |
|---|---|---|
| 10.1 | Yerleşik üyeler `x.ad(...)` ile çağrılır; derleyicinin tek bir tablosunda (tip → üye → imza) durur; sonuç tipi tablodan gelir (generics gerekmez). Bilinmeyen üye "available: ..." önerisiyle hata. | #333, tur 8 |
| 10.2 | Tipin üyeleri (static): `int.parse(s) : Result<int>` (her sayı tipi için), `int.max`, `int.min`, `T.create(...)` (9.4). | tur 8 |
| 10.3 | Dizi: `length` (yazılamaz), `push`; ayrıca `pop`/`first`/`last` (`opt<T>`), `insert`, `removeAt`, `indexOf` (`opt<int>`), `contains`, `sort`/`reverse` **yerinde**, `slice`/`concat`/`map`/`filter` **yeni dizi**, `fill`, `clear`, `find`, `findIndex`, `any`, `all`, `count`, `forEach`, `reduce`, `sortBy`, `join` (string[]). | #333, tur 8 |
| 10.4 | String: harf = Unicode **kod noktası** (👍 tek harf; ten rengi/bayrak/aile emojileri birden çok kod noktasıdır). `length`, `at`, `slice`, `indexOf` kod noktası sayar. Runtime string başlığında bayt uzunluğunun yanında kod noktası sayısı da tutulur: `length` O(1); sayı = bayt ise (ASCII) indeks O(1). Bayt sayısı `byteLength`. "Bulunamadı" `null` (`opt<int>`). | tur 8 |
| 10.5 | Matematik bir modüldür: `import { abs, sqrt } from "math";` | tur 8 |
| 10.6 | `toString()` her tipte. Sayı, bool, string kesin ve kısaltmasız. Dizi ve struct sığ: içteki dizi/struct tip adıyla görünür (`[1, 2, int[]]`, `Point{x = 1, y = 2}`); ilk 100 eleman, sonra `... N more`; sınır `toString(n)` ile değiştirilebilir. | tur 8 |
| 10.7 | `print(string)` ve `print(int)` yerleşik; diğer tipler `toString()` ile yazdırılır. | #312 |

## 11. Modüller

| # | Kural | Kaynak |
|---|---|---|
| 11.1 | Dosya = modül; varsayılan private; `export` fonksiyon, struct, class, enum, `let`, `const` önüne gelir. `public`/`private` yalnız class içinde. | HANDOFF #45, #309 t2/1 |
| 11.2 | `import { ad, diğer as takma } from "dosya.sqt";` Yıldızlı/isimsiz import yok; export edilmemiş ad ya da aynı adın iki kez gelmesi hata. | #309 t2/6 |
| 11.3 | Döngüsel import serbest; global başlatıcılar arasında döngü hata. | HANDOFF #46 |
| 11.4 | Üst seviye kod yalnız giriş dosyasında ve `main` ile birlikte değil (4.8). | HANDOFF #47, tur 8 |

## 12. Eşzamanlılık

Thread gönderimi (`move`, `copy`, `share`, `mutex<T>`) HANDOFF #29–#34'te; `copy`'nin ifade konumu ve thread sözdizimi
bu turda konuşulmadı. 2.0 frontend'i bunları uygulamaz.

## Açık kalanlar

- `longint` adı: sohbette geçti; dilde tip `long` (2.1). Değişecekse ayrı karar.
- `copy` ifade konumu (#315 sorusu).
- String'de grafem düzeyi (`graphemes()`), ileride.
- Generics ayrıntıları: generic interface; kullanıcı interface'inin kısıt olarak kullanılması.
