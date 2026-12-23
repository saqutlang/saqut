# saQut karşılaştırmalı benchmark

Aynı 10 algoritma 6 dilde yazıldı: **saQut v1, saQut v2, C++, Rust, Go, Java**. Toplam 60 kaynak dosya var, hiçbiri dış kütüphane kullanmıyor.

Bu dosya ölçümden **önce** yazıldı: neyin, nasıl ölçüldüğünü ve sonucun nelerden etkilendiğini anlatır. Sayılar ve grafikler [RESULTS.md](RESULTS.md) dosyasındadır ve onu `run.py` üretir.

## Yanıt aranan sorular

1. saQut v2, v1'e göre ne kadar hızlı?
2. v2; C++, Rust, Go ve Java arasında nerede duruyor?
3. v2 hangi iş türünde iyi, hangisinde geride?

Tek bir "en hızlı dil" sıralaması aranmıyor. On küçük program bir dilin tamamını temsil etmez.

## Algoritmalar

| Klasör | Ne yapar | Boyut (tur başına) | Neyi zorlar |
|---|---|---|---|
| `fib` | özyinelemeli Fibonacci | fib(35), 30 milyon çağrı | fonksiyon çağrısı |
| `collatz` | en uzun Collatz zinciri | 300.000 başlangıç | 64 bit tam sayı, dallanma |
| `nqueens` | N vezir, bit maskesiyle | N = 13 | özyineleme, bit işlemleri |
| `mandelbrot` | Mandelbrot kümesi | 512 x 512, en çok 256 adım | `double` hesabı, bellek yok |
| `nbody` | 5 cisimli yerçekimi | 500.000 adım | `double`, `sqrt`, nesne alanları |
| `matmul` | matris çarpımı | 400 x 400 | dizi erişimi, SIMD |
| `sieve` | Eratosthenes eleği | 10 milyon | büyük diziye atlayarak yazma |
| `mergesort` | elle yazılmış birleştirmeli sıralama | 1 milyon `int` | dizi okuma ve yazma, dallanma tahmini |
| `hashmap` | elle yazılmış açık adresli tablo | 2 milyon ekleme, 2 milyon arama | rastgele bellek erişimi |
| `binarytrees` | ikili ağaç kurma, sayma, bırakma | 20 ağaç, 2,6 milyon düğüm | küçük nesne ayırma ve geri verme |

İlk beşi **CPU yoğun**, son beşi **bellek yoğun** sayılır.

### Her algoritma neden ve neyden etkilenir

- **fib:** İş çok az, çağrı çok. Çağrı maliyetini, satır içine açmayı (inlining) ve fonksiyon girişine konan denetimleri ölçer. Go yığın sınırını, saQut v2 thread kesmesi için bir bayrağı her çağrıda denetler. Bir derleyici özyinelemeyi birkaç kat açarsa fark büyür; bu, dilin değil derleyicinin başarısıdır.
- **collatz:** Bellek kullanmaz. Döngünün kaç kez döneceği önceden bilinmediği için dallanma tahmini ve 64 bit bölme/kaydırma belirleyicidir.
- **nqueens:** Birkaç yerel değişkenle derin özyineleme. Yazmaç kullanımını ölçer. Bir yorumlayıcı her küçük bit işlemi için ayrı komut çalıştırdığından burada çok yavaşlar.
- **mandelbrot:** Yalnız `double` toplama ve çarpma. İyi makine kodu üreten bütün diller birbirine yakın çıkmalıdır. Fark çıkarsa kod üretimine bakılmalıdır.
- **nbody:** Az sayıda nesnenin alanları sürekli okunup yazılır. Alanın değer olarak mı (C++, Rust, Go) yoksa referansla mı (Java, saQut) durduğu ve referans sayımı döngüde kalıyorsa onun maliyeti görünür.
- **matmul:** İç döngü art arda bellek okur, bu yüzden SIMD'ye uygundur. Sınır denetimi SIMD'yi engellerse süre birkaç kat artar.
- **sieve:** 10 MB'lık dizi 8 MB'lık L3 önbelleğe sığmaz. Bellek yazma hızını ölçer. v1 bir `bool`'u bir bayttan geniş saklıyorsa fazladan bellek trafiği öder.
- **mergesort:** Karşılaştırmaların sonucu tahmin edilemez, yanlış tahmin pahalıdır. Sınır denetimi her okumada ödenir. Hazır `sort` bilerek kullanılmadı; o, kütüphaneleri karşılaştırırdı.
- **hashmap:** İki dizi 32 MB tutar ve erişim sırası rastgeledir. Süreyi çoğunlukla RAM gecikmesi belirler, bu yüzden diller arasındaki fark azalır. Hazır `HashMap` aynı nedenle kullanılmadı.
- **binarytrees:** Bellek yönetiminin sınavıdır. C++ ve Rust `malloc`/`free` öder, saQut v2 buna referans sayımını ekler. Java ve Go çöp toplayıcıyla çalışır: ayırma ucuzdur, toplama çoğu zaman başka çekirdeklerde yürür. Bu yüzden burada **CPU süresine ve belleğe de** bakılmalıdır.

## Nasıl ölçülür

Her program işi **7 tur** yapar ve her tur için bir satır basar:

```text
round <tur> <sağlama> <nanosaniye>
```

`run.py` her programı ayrı süreç olarak art arda birkaç kez başlatır. Ölçülenler:

| Ölçü | Tanım | Ne işe yarar |
|---|---|---|
| **Kararlı süre** | ilk 2 tur atılır, kalan 5 turun ortancası; sonra süreçlerin ortancası | ana karşılaştırma |
| **İlk tur** | ilk turun süresi | JIT ısınması (en çok Java) |
| **Toplam süre** | sürecin başından sonuna | kullanıcının beklediği süre |
| **Başlangıç** | toplam süre eksi turlar | v1 ve v2'de derleme, Java'da JVM açılışı; veri hazırlığı da buraya girer |
| **CPU süresi** | bütün çekirdeklerdeki süre | arka planda çalışan GC ve JIT thread'leri |
| **En yüksek bellek** | sürecin en büyük RSS değeri (`VmHWM`) | bellek bedeli |

C++, Rust ve Go önceden derlenir ve derleme süreleri ölçülmez. saQut kaynaktan çalıştığı için derleme süresi "Başlangıç" içinde görünür.

Genel sonuç, C++'a oranların **geometrik ortalamasıdır**. Aritmetik ortalama tek bir uç sonuca kapılırdı.

## Adil olması için

- **Aynı algoritma, aynı veri.** Rastgele sayılar her dilde aynı üreteçten gelir (`x = x * 48271 mod 2147483647`, 64 bit).
- **Aynı sonuç.** Her turun sağlama toplamı altı dilde aynı çıkmazsa `run.py` o algoritmayı geçersiz sayar.
- **Silinemeyen iş.** Her turun girdisi ya tur numarasına ya da önceki sonuca bağlıdır; derleyici turları birleştirip atlayamaz.
- **Hazır yapı yok.** Sıralama ve hash tablosu elle yazıldı, çünkü ölçülen şey dilin kendisi.
- **Olağan yazım.** `unsafe`, elle SIMD, bellek havuzu ve çoklu thread kullanılmadı. Rust'ta ve Go'da sınır denetimi açıktır, C++'ta `vector[]` denetlemez.
- **Taşma tanımlı.** 32 bit taşma her dilde sarar; C++'ta bunun için işaretsiz sayı, Rust'ta `wrapping_*` kullanılır.
- **Veri hazırlığı** (rastgele sayı üretimi) süre dışında tutulur.

### Derleme ayarları

| Dil | Komut |
|---|---|
| saQut v1 | `saqut run --jit` (ayrıca yorumlayıcı: `saqut run`) |
| saQut v2 | `saqut run` (varsayılan `-O3`, işlemciyi kendisi tanır) |
| C++ | `clang++ -O3 -march=native -ffp-contract=off` |
| Rust | `rustc -C opt-level=3 -C target-cpu=native -C codegen-units=1` |
| Go | `GOAMD64=v3 go build` |
| Java | `java -Xshare:auto` (varsayılan G1, varsayılan yığın) |

C++ için clang seçildi, çünkü v2 ve Rust da LLVM kullanır; böylece fark arka uçtan çok dilden gelir. `-ffp-contract=off` olmadan C++ çarpma ile toplamayı birleştirir ve `double` sonuçları öbür dillerden sapar.

## Bilinen sınırlar

- Tek makine ve tek işlemci mimarisi (x86-64). Başka işlemcide sıralama değişebilir.
- v1'in saati milisaniye duyarlıdır; bu yüzden kısa turlarda v1 değeri ±1 ms oynar.
- v1'de hazır boyutlu dizi kurulamaz, diziler `push` ile doldurulur. Bu fark dilin kendisinden gelir ve ölçüme dahildir.
- v1'in JIT'i bazı `double` fonksiyonlarını derlerken çöküyor ("stack smashing", MIR kütüphanesinin yazmaç ayırıcısı). `nbody`'nin sağlama değeri bu yüzden altı dilde de enerjiden değil, konumların toplamından hesaplanır.
- Green thread, kanal, metin işleme ve dosya erişimi ölçülmez. v1 ile v2'nin bunlardaki yapıları doğrudan karşılaştırılamaz.
- v2 beta aşamasındadır. Sonuçlar yalnız `RESULTS.md` içinde özeti (SHA-256) yazan ikili için geçerlidir.
- Süreler makine boşken alınmalıdır. `run.py` her ölçümde başka programların kullandığı CPU'yu da kaydeder: yük yüksekse bekler, ölçüm bozulursa yineler, yine de sınırı aşanları `RESULTS.md` içinde listeler.

## Çalıştırma

```sh
python3 run.py --check     # derler, sağlama toplamlarını karşılaştırır
python3 run.py             # tam ölçüm, RESULTS.md ve grafikler
python3 run.py --only fib,sieve --langs v2,cpp
```

Gerekenler: clang++, rustc, go, java, Python 3 ve grafikler için matplotlib. saQut ikilileri depoda yoktur. v2'yi deponun kökünde derleyip yolunu verin:

```sh
SAQUT_V2=../build/saqut python3 run.py --langs v2,cpp,rust,go,java
```

v1'i de ölçmek için kaynağını yan klasöre alıp Release olarak derleyin; `run.py` onu `toolchain/v1-build/` içinde arar (başka yer için `SAQUT_V1`):

```sh
git worktree add ../../saqut-v1 origin/v1
cmake -S ../../saqut-v1 -B toolchain/v1-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build toolchain/v1-build --target saqut
```

## Klasör düzeni

```text
algorithms/<ad>/v1.sqt  v2.sqt  main.cpp  main.rs  main.go  Main.java
notes/        ölçüm sırasında bulunan v1 JIT çökmesinin küçük örneği
run.py        derleme, ölçüm, rapor
plot.py       grafikler
results/      ham ölçümler (JSON) ve grafikler
```
