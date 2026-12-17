# Tutarsızlıklar

> Belgeler, issue'lar ve kod arasında birbirini tutmayan yerler. Karar değildir; her satır, hangi kaynağın
> düzeltileceğine karar verilince kapanır. Kapanmış kararlar için tek kaynak `HANDOFF.md` §4; burada yazılan
> hiçbir şey onu değiştirmez. Kaynak çelişkileri için eski liste: `CONFLICTS.md`.
> Açılış: 2026-12-17 (v2 dalı, 0c1d1d8).
>
> **Kapananlar (2026-12-17, tur 8, `LANGUAGE.md`):** I5 (§5), I7 (§3: düz `as` kesri atar, panic yok), I10 (1.2),
> I11 (7.5 yapıcı var), I12 (`if let` yok), I14 (§3), I18–I22 (2.5, 2.7, 2.8, 1.10). Kalanlar belge/kod düzeltmesi bekliyor.

## A. Süreç ve belgeler

| # | Nerede | Ne yazıyor | Neyle çelişiyor | Önerilen düzeltme |
|---|---|---|---|---|
| I1 | #315 yorumu ("#312'den devreden") | Derleyici mutasyon numaraları 13–19 boş | #332 bu numaraları kullandı (`scripts/compiler_mutation.sh`: 13–19); boş olanlar 23 ve 29, sonrası 36+ | #333/#315 yeni mutasyonları 36'dan başlatsın; #315 yorumu güncellensin |
| I2 | #306 "Sonraki yerel ajan işine notlar (devam)" | HANDOFF §2 ve §4'e yeni maddeler eklensin (yalnız Linux, pil dahil stdlib, tek ikili, ajan dostu iç gözlem, MCP düşük öncelik, AOT ayrıntıları) | `HANDOFF.md` §4 hâlâ 50. maddede bitiyor; bu maddeler yok | Ayrı bir belge commit'iyle işlensin |
| I3 | `HANDOFF.md` §5 "Mevcut durum (2026-12-14)" | Sıradaki iş kalıcı frontend; test sayıları HeavyIR 331, Builder 149 | #311, #312, #332 kapandı; #306'daki son sayılar: sqt 221, hir 332, debug 93, lir 15 | §5 güncellensin ya da "#306'ya bakın" diye kısaltılsın |
| I4 | `HANDOFF.md` §1 | "her adımda normal + ASan + mutasyon betiği koşar" | `CLAUDE.md`: ASan + mutasyon + fark/fuzz issue sonunda bir kez; #306: tam tarama birkaç işte bir | §1 `CLAUDE.md` ile aynı hâle getirilsin |
| I5 | `HANDOFF.md` §4 #43 | `fn` tipi birinci sınıf pointer, yakalama taşımaz; closure = struct + fn | #309 tur 4: lambda dış yerelleri doğrudan kullanır, kaçamaz; tur 4'ün notu "HANDOFF'ta #43 güncellenmeli" diyor | #43'e "#309 tur 4 ile değişti" notu eklensin |
| I6 | Repo kökü | `build-asan-mutation/` izlenmiyor ama `.gitignore`'da da yok (`git status`: `??`) | Diğer derleme dizinleri yok sayılıyor | `.gitignore`'a eklensin |

## B. Dil kararları (#309) kendi içinde ve kodla

| # | Nerede | Ne yazıyor | Neyle çelişiyor | Önerilen düzeltme |
|---|---|---|---|---|
| I7 | #309 tur 3 madde 1 | `7.5 as int` → panic (kesirli); yani kipsiz double → tam sayı `as` geçerli, kesir varsa panic | #332 uygulaması kipsiz double → tam sayıyı **derleme hatası** sayıyor (`converting double to int needs a mode`; mutasyon 34 tersini yakalıyor). `pseudo/syntax/03-arithmetic.sqt` bunu gösteriyor | Hangisi geçerli, karar verilmeli; sonra ya tur 3 metni ya `CastRules.cpp` düzeltilir |
| I8 | #309 tur 7 madde 1 örneği | `void print(string s) { }` (C tarzı parametre) | Tur 2: parametre `isim : tip`; ayrıştırıcı da bunu istiyor | Örnek `void print(s : string)` olarak düzeltilsin |
| I9 | #309 tur 1 düzeltmesi (demet iptali) | `return DivisionResult { quotient: a / b, remainder: a % b };` | Tur 2 madde 7: sabit yalnız `{alan = değer}`, tip adı yazılmaz; ayrıştırıcı bunu uyguluyor | Örnek `return {quotient = a / b, remainder = a % b};` olsun |
| I10 | #309 tur 1 madde 10 | `let limit : const int = 10;` | Tur 1 ek 2: `const limit : int = 10;` | Tur 1 madde 10'daki örnek düzeltilsin (zaten "yazım kesin değil" notu var) |
| I11 | #309 tur 1 madde 2 | `let p : Point = new Point(1, 2);` | Yapıcı (constructor) yazımı karar verilmedi; ayrıştırıcı "constructor declarations are not supported yet" diyor | Örnek "yapıcı kararı bekliyor" diye işaretlensin |
| I12 | #309 tur 1 madde 11 | `if let v : Node = a.next { ... }` yazımı | Ayrıştırıcı: "the `if let` binding is not supported yet (its spelling is undecided)" | Yazım ya karara bağlanmalı ya tur 1'deki örnek "öneri" diye işaretlenmeli |
| I13 | #309 tur 2 madde 7 | Verilmeyen `opt` alan null olur, diğer alanlar zorunlu | #315 adım 1.3: "bütün alanlar yazılmalı (eksik … = hata)"; `opt` istisnası yazılmamış | #315'e "opt alanlar hariç (opt gelince)" notu eklensin |
| I14 | #309 tur 2 madde 2 | "açık sarma (`wrapping_add` vb.) ileride" | HANDOFF #13 `*_wrap` diyor; #309 tur 3 ve #332 `as<wrap>` kipini getirdi | `wrapping_add` / `*_wrap` ifadeleri tur 3'e göre güncellensin |
| I15 | #309 tur 2 madde 1 | `void main(args : string[]) { }` | Derleyici: "main must be `int main()` or `void main()` without parameters"; `args` için issue yok | `args` hangi iş kapsamında gelecek, yazılsın |

## C. Kod içi metinler

| # | Nerede | Ne yazıyor | Neyle çelişiyor | Önerilen düzeltme |
|---|---|---|---|---|
| I16 | `src/frontend/ParserPrimary.cpp` dizi sabiti tanısının ipucu | "build the array with `new` and assign the elements" | #309 tur 1 madde 2: `new` yalnız class için; diziyi `new` ile kurmanın yolu yok | #333'te tanı kalkınca birlikte gider; o zamana kadar ipucu yanlış yönlendiriyor |
| I17 | #333 adım 1.4 | "`s.length` (bayt sayısı değil karar yoksa: UTF-8 BAYT uzunluğu…)" | Cümle kendi içinde çelişiyor (hem "bayt değil" hem "bayt") | Karar listesinde: uzunluk birimi (bayt / kod noktası) |

## D. Yazılı kararı olmayan ama uygulanmış davranışlar

Bunlar çelişki değil; kodda var, belgede yok. Karar verilince `docs/`'a işlenmeli.

| # | Davranış | Kaynak |
|---|---|---|
| I18 | Kaydırma miktarı ≥ bit genişliği panic veriyor (`shift amount is not less than the bit width`) | #312 uygulaması |
| I19 | İşaretli sayıda `>>` aritmetik (`-8 >> 1 == -4`) | #312 uygulaması |
| I20 | `as` operandı bağlam almıyor: `4294967295 as ulong` derleme hatası (sabit önce `int` sayılıyor) | #309 tur 3 "bağlam yoksa int" kuralının sonucu; açıkça yazılmamış |
| I21 | Büyük harfli `0X` öneki hata (`0X` prefixed numbers do not exist) | #311 adım 2 |
| I22 | İşaretsiz tipte tekli `-` hata (`negation needs a signed integer or double`) | #312 uygulaması |
