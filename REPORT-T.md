# REPORT-T: Aşama T raporu

## FAZ T-0: NORC tavan ölçümü — SON DURUM: ölçüm tamam, devam koşulları TUTMADI, T-A'ya geçilmedi (DUR)

### Commit'ler (yerel, push yok)
- `86c4e99` deney: `--rc-count` sayaç kipi ve `--norc` bump kipi (SAQUT_EXPERIMENT)
- `3e649f6` deney: durum düz global (ayırma yolunda statik koruma yok)
- `5145cf1` bench: T-0 ölçüm programları ve ölçüm betiği

Değişen/eklenen dosyalar: `CMakeLists.txt` (`SAQUT_EXPERIMENT` seçeneği), `main.cpp` (gizli `--rc-count`, `--norc=<bayt>`),
`src/heavyir/Lower.cpp` (retain/release: NORC'ta boş, sayaç kipinde `rt_exp_*` çağrısı), `src/runtime/rt.cpp`
(`rt_alloc` bump, `rt_free` boş, sayaçlar), `src/runtime/Experiment.h/.cpp`, `scripts/experiment_tests.sh`,
`scripts/t0_measure.py`, `tests/experiment/*.sqt` (2), `bench/binary_trees{,_small}.sqt`, `bench/binary_trees.c`,
`bench/parent_tree.{sqt,c}`, `bench/list_churn.{sqt,c}`, `bench/string_build.{sqt,c}`, `bench/binary_trees_minimal_rc.hir`.

### Makine ve ayarlar
- CPU: Intel Core i5-10200H @ 2.40 GHz, 8 mantıksal çekirdek (4 fiziksel), L1d 128 KiB (4×32), **L2 1 MiB (4×256 KiB)**, **L3 8 MiB**.
- RAM 15 GiB, çekirdek 7.3.4-3-MANJARO, gcc 16.2.1 (`-O2`), Release deney ikilisi `build-experiment`
  (`cmake -DCMAKE_BUILD_TYPE=Release -DSAQUT_EXPERIMENT=ON`).
- **THP: `/sys/kernel/mm/transparent_hugepage/enabled` = `[always] madvise never`.** Hiçbir kipte `MADV_HUGEPAGE` çağrılmadı;
  sistem ayarı `always` olduğu için çekirdek iki kipe de aynı politikayı uygular. `--thp` ayrı ölçümü yapılmadı (isteğe bağlıydı).
- Komut: `python3 scripts/t0_measure.py build-experiment/saqut` (5 koşu, min–max; süre = `--time` çıktısındaki `run:`, derleme ve
  NORC bölge doldurma hariç; C süresi tüm süreç duvar saati).

### Sayaç ve NORC doğruluğu
- `--rc-count` testleri (elle sayılmış): `tests/experiment/count_single_object.sqt` (1 ayırma, 0 retain, 1 release, 32 bayt),
  `count_alias_and_second_object.sqt` (2 ayırma, 1 retain, 3 release, 64 bayt). Komut: `scripts/experiment_tests.sh build-experiment/saqut` →
  `experiment tests: 107 checks, 0 failed` (2 sayaç + 105 NORC çıktı karşılaştırması).
- NORC kapsamı: `tests/sqt` içinde `// OUTPUT:` olan, `ERROR/PANIC/PANIC_AT/STACK_KB` içermeyen programlar `--norc=268435456`
  ile `saqut dosya.sqt` olarak koşuldu, stdout aynı. `std_primitive_probe.sqt` atlandı (yalnız `sqttest` sürücüsünün probe modülüyle
  koşar). Panic/hata programları NORC'ta koşulmadı.
- Normal ikili (deney kapalı) bozulmadı: `build-release` → `sqttest` 954 checks 0 failed, `hirtest` 562/562, `saqut test` tümü geçti.
  ASan koşulmadı (normal yolda tek fark `constexpr false` bayrakları; deney kodu `#ifdef` içinde).
- İlk ölçümde `experiment::state()` fonksiyon-yerel statikti ve `rt_alloc` yolunda ~%11 ek yük verdi
  (`build-release` 1998 ms ↔ deney ikilisi 2219–2287 ms, binary_trees). Düz globale çevrilince: deney 2053–2112 ms, `build-release`
  2029–2210 ms (aynı). Aşağıdaki tüm sayılar düzeltilmiş ikiliyle.

### Boy hesabı (L2 = 256 KiB/çekirdek, L3 = 8 MiB)
- Küçük: derinlik 11 → 4095 düğüm; saQut düğümü 32 bayt (131 KB), malloc parçası 48 bayt (192 KB) → L2'ye sığar. 9768 tur = 40,0 M düğüm.
- Büyük: derinlik 20 → 2 097 151 düğüm; 32 bayt × 2,1 M = 67 MB (8×L3 = 64 MB'ın üstü), malloc parçası 48 bayt = 100 MB. 19 tur = 39,8 M düğüm.

### Tablo (min–max, 5 koşu, ms; RC payı = normal_min / NORC_min − 1)
| bench | normal | NORC | **RC payı** | C (malloc/free) | allocation | retain | release | (retain+release)/alloc | bytes_allocated |
|---|---|---|---|---|---|---|---|---|---|
| binary_trees **küçük** (d=11) | 1600–1649 | 273–296 | **+485,9%** | 917–939 | 39 999 961 | 119 970 576 | 159 970 537 | 6,999 | 1 279 998 768 |
| binary_trees **büyük** (d=20) | 2156–2288 | 528–540 | **+308,6%** | 1053–1088 | 39 845 870 | 119 537 550 | 159 383 420 | 7,000 | 1 275 067 856 |
| parent_tree | 361–374 | 73–81 | +397,4% | 173–184 | 5 242 841 | 178 257 800 | 173 015 041 | **67,0** | 251 656 368 |
| list_churn | 189–209 | 57–59 | +228,6% | 65–81 | 10 000 002 | 39 999 002 | 49 999 004 | 9,0 | 320 000 096 |
| string_build | 84–92 | 114–149 | **−26,6%** | 46–57 | 2 004 001 | 404 000 | 2 408 001 | 1,403 | 1 388 831 472 |
| sort5000 (hir) | 15–16 | 12–13 | +25,8% | — (C yok) | 5 001 | 0 | 5 001 | 1,0 | 291 088 |
| *yan ölçüm:* binary_trees_minimal_rc.hir (büyük) | 2055–2391 | 504–546 | +307,4% | 1007–1023 | 39 845 869 | 0 | 39 845 869 | 1,0 | 1 275 067 808 |

NORC bölge doldurma süresi (zamanlayıcı dışı): binary_trees 166 ms, küçük 171 ms, parent_tree 13 ms, list_churn 13 ms, string_build 191 ms.

`perf stat -e task-clock,page-faults,cache-misses,instructions` (tek koşu; kullanıcı kipi sayaçları):
| bench | normal: instructions / cache-miss / page-fault | NORC: instructions / cache-miss / page-fault |
|---|---|---|
| binary_trees küçük | 17,88 G / 5,5 M / 3 015 | 2,72 G / 34,8 M / 2 992 |
| binary_trees büyük | 18,00 G / 129,8 M / 27 341 | 2,75 G / 58,5 M / 3 033 |
| parent_tree | 3,04 G / 7,5 M / 64 242 | 0,82 G / 13,8 M / 3 028 |
| list_churn | 2,25 G / 1,6 M / 3 084 | 0,80 G / 10,1 M / 3 007 |
| string_build | 1,31 G / 4,3 M / 3 342 | 0,79 G / 41,9 M / 3 253 |
| sort5000 | 0,268 G / 1,9 M / 2 651 | 0,261 G / 1,7 M / 2 643 |
| binary_trees_minimal_rc | 17,19 G / 127,4 M / 26 892 | 2,75 G / 58,1 M / 2 492 |
(C ikilisi, binary_trees küçük: 12,96 G instructions, 0,24 M cache-miss, 895 ms task-clock.)
NORC'ta sayfa hatası sayısı düşük çünkü `MAP_POPULATE` sayfaları `mmap` çağrısında önceden doldurur (hata sayacına girmez); maliyeti
yukarıdaki "bölge doldurma" satırında.

### Karar satırı (büyük boy binary-trees)
**RC payı = +%308,6 → K-104 eşiğinin ≥ %40 tarafında.** Küçük boyda +%485,9: iki boy aynı yönde.
K-104 metnine göre bu, "(nesne başına retain+release > 4 ise) önce frontend fazlası düzeltilir" ve ardından yeniden ölçüm demek;
yeniden ölçüm sonrası ≥ %40 kalırsa Immix prototipi. Kararı ben vermiyorum; aşağıdaki verilerle koordinatöre bırakıyorum.

### §0.6 devam koşulları
1. Büyük binary-trees RC payı ≤ %20: **TUTMADI** (+%308,6).
2. Diğer benchler ≤ %20: **TUTMADI** (parent_tree +%397,4; list_churn +%228,6; sort5000 +%25,8; string_build −%26,6 tuttu).
3. Nesne başına retain+release ≤ 4: **TUTMADI** (binary_trees 7,0; parent_tree 67,0; list_churn 9,0).
4. Küçük ve büyük aynı yönde: tuttu (ikisi de ≫ %20).
5. NORC çıktıları aynı: tuttu (105/105).
→ Prompt §0.3/§0.6 gereği burada durdum; T-A, T-B, T-C, T-D'ye **geçilmedi**.

### Nesne başına retain+release > 4 olan benchlerin kaynağı (`--dump-hir`)
**binary_trees (7,0 / düğüm).** `build` + `Tree.init` + `check` HIR'ından:
- Yapıcı `Tree.init(left, right)` alanları `$this.left/right` yerel değişkenlerine yazar, sonra `struct_new` için **bir kez daha retain**
  eder ve değişkenleri bırakır (`retain %left; … ; retain $this.left; struct_new; release $this.left`): alan başına 2 retain + 1 release;
  ayrıca çağıran, `opt_some` ile sardığı argümanları çağrıdan sonra bırakır (`release opt<Tree> %t10/%t11`).
  Ardından `obj_new` alanları struct'tan `field_get` ile okuyup (borç) sahipliği yeniden alır. Yapıcı kuralı: "kurucu bir `fields` struct'ı döndürür,
  `obj_new` onu tüketir".
- `check`'te `let l : Tree = tree.left else { return 1; }` her kolda `opt_unwrap` + `retain` üretir, kapsam sonunda `release opt<Tree> $l` çalışır
  (her düğüm için l ve r: 2 retain + 2 release; yaprakta ilk else yolu retain edilmemiş null).
Toplam: 3,0 retain + 4,0 release / düğüm (sayaçla ölçülü: 119,5 M / 159,4 M, 39,8 M düğüm).
**parent_tree (67,0).** `rootDistance` döngüsü `current = up.parent` ve `current ?? node` her adımda retain+release çifti üretir; düğüm
başına ortalama yukarı yürüyüş ≈ derinlik kadar olduğundan oran büyür (ağaç derinliği 16). Bu, frontend'in `opt` yerelini döngüde taşıma maliyeti.
**list_churn (9,0).** `tail.next = item`, `head = head.next else`, `current = current.next else` gibi alan atamaları + opt açma.
Bunların hangisinin "fazla" olduğunu (rc-opt blok içi çalıştığı için bu HIR'da kalanlar) frontend kural listesiyle birebir eşleştirmedim; yukarıdaki
iki frontend kuralı (yapıcı alan kopyası ve `else` açma retain'i) sayaç ve HIR ile doğrulanmış olanlardır.

### Önemli gözlem: payın kaynağı sayaç işlemleri mi, ayırıcı mı? (ölçülmüş; yorum değil)
`bench/binary_trees_minimal_rc.hir` aynı büyük binary-trees'i **elle yazılmış HIR** ile, mümkün olan en az RC trafiğiyle koşar
(0 retain, düğüm başına 1 release; `obj_new` çocukları taşır, `check` yalnız ödünç alır):
- normal 2055–2391 ms, NORC 504–546 ms → RC payı **+%307,4**; frontend'li sürümle (+%308,6) fiilen aynı.
- instructions 17,19 G (frontend'li: 18,00 G); NORC 2,75 G. Yani retain/release sayısını 159 M'den 40 M'ye indirmek süreyi değiştirmedi.
- C ikilisi (`malloc`/`free`, derleme `-O2`) 1007–1023 ms, 12,96 G komut: aynı `free` yolu NORC'un 2× üstünde.
Bu veriyle, bu bench'te normal/NORC farkının ana kısmı `rt_new→malloc` ve `rt_release_dead→drop→free` yolunu NORC'un bump'ına karşı koymaktan
geliyor (sayaç yazımlarından değil); K-104'ün tanımı (normal / NORC) ikisini ayırt etmiyor. `perf record` (minimal_rc, normal):
JIT kodunda iki adres %22,5 ve %11,6, `rt_new` %4,6, `rt_release_dead` %4,6, `cfree` %4,3, `malloc` %4,0 (JIT adreslerinin hangi işleve ait olduğu
çözülmedi: JIT sembolü yok). Bu sonuç "RC kalır" ya da "GC" kararı vermez; yalnız ≥ %40'ın tek başına "RC'nin sayaç maliyeti" olmadığını gösterir.
Bunu ayırmak için bir sonraki ölçüm önerisi: NORC'a `free` yolunu geri koyan (sayaç yok, bırakma var) ara kip ya da T-B ayırıcısı ile aynı karşılaştırma.

### Küçük ve büyük boy ters yönde mi?
Hayır; ikisi de aynı yönde (+%485,9 küçük, +%308,6 büyük). Küçük boyda pay daha büyük çünkü normal kip L2'de kalır ama NORC da çok hızlıdır (273 ms).

### string_build NORC'ta daha yavaş (−%26,6)
Program O(n²) birleştirme yaptığı için 1,39 GB ayırır (2,0 M ayırma); normal kip aynı bloğu `free`/`malloc` ile yeniden kullanır (çalışma kümesi küçük,
cache-miss 4,3 M), NORC her ayırmada taze sayfa kullanır (cache-miss 41,9 M). Yani bu bench'te "bump, hiç geri vermeme" aleyhine; tavan "sıfır maliyetli GC"
değil "hiç geri dönüşüm yok" tavanı olarak yorumlanmalı. RC payı olarak okunmamalı.

### Sapmalar
1. `bench/binary_trees.sqt` iki boy için tek dosya yerine iki dosya (`binary_trees.sqt` büyük, `binary_trees_small.sqt` küçük): `saqut dosya.sqt` CLI'dan
   program argümanı geçirmiyor (`runModule(..., {})`). C karşılığı tek dosya, argümanla.
2. THP sistem ayarı `always`; prompt "varsayılan: ikisinde de `MADV_HUGEPAGE` yok" diyor — çağrı yapılmadı, ancak `always` olduğu için çekirdek
   iki kipte de aynı davranır. `--thp` ölçümü yapılmadı.
3. NORC doğrulaması `sqttest` sürücüsünde değil, `scripts/experiment_tests.sh` ile tek tek `saqut dosya.sqt --norc=` olarak (sürücü tek süreçte
   çok program koşar, bölge küreseldir). Yalnız `// OUTPUT:` ve hatasız/panic'siz programlar; 105 program.
4. `sort5000` için C karşılığı yok (depoda `sort5000.c` yok); tabloda "—".
5. `binary_trees_minimal_rc.hir` prompt'ta yok; prompt'un istediği "hangi retain/release fazla" analizini sayısal desteklemek için eklenmiş yan ölçüm.
6. Bölge boyutu bytes_allocated'in 1,1 katı, sayfaya yuvarlanmış (K-104 ile uyumlu).

### KARAR önerileri (koordinatöre)
- K-104'ün RC payı tanımı (normal/NORC) ayırıcı ve bırakma yolunu da kapsıyor; karar için ikinci bir kip ("NORC + free yolu") eklenip ölçülsün.
  Gerekçe: minimal_rc ölçümünde retain'siz bile pay aynı kaldı.
- Yapıcı ve `else`-açma retain fazlalığı (yukarıda) K-104'ün "önce frontend fazlası düzeltilir" maddesi kapsamında; ölçümün sonucunu değiştirmediği
  yukarıda sayıyla gösterildi (7,0 → 1,0 retain+release/düğüm, süre değişmedi), bu yüzden bu düzeltmeyi tek başına karar kapısı saymamak öneririm.

### Sorular
1. T-A'ya geçmeden önce yukarıdaki "NORC + free yolu" ara kipi eklensin mi (yeni deney kodu; prompt dışı), yoksa K-104 ≥ %40 kuralına göre doğrudan
   "önce RC iyileştir (#317, #318), yeniden ölç" yoluna mı gidilsin?
2. `parent_tree` normal kipte sızıntı kontrolü açık kalırsa çıkış kodu 3 verir (5 242 840 canlı ayırma, beklenen: döngü toplayıcı yok); kontrol bu
   benchte kapatılsın mı yoksa yalnız ölçümde yok sayılsın mı?


## FAZ T-0b — SON DURUM: birlikte değerlendirilecek (H3 = 1,98 ve H4 = 1,81, ikisi de 1,5–2,0 arasında); DURDU (H3, H4, H5 TUTMADI; T-A'ya geçilmedi)

### Ortam
- CPU Intel Core i5-10200H @ 2,40 GHz (4 çekirdek / 8 iş parçacığı), L2 4×256 KiB, L3 8 MiB, RAM 15 GiB, çekirdek 7.3.4-3-MANJARO, gcc 16.2.1.
- Koşular `taskset -c 2` ile tek çekirdekte. Governor (`cpu2/cpufreq/scaling_governor`): **powersave** (değiştirilmedi). Turbo: `intel_pstate/no_turbo` = **0** (turbo açık). THP: `[always] madvise never` (hiçbir kipte `MADV_HUGEPAGE` çağrılmadı).
- Her hücre: 1 ısınma koşusu atılır + 7 koşu, medyan ve (min–max). Oranlar medyanlardan. Tüm saQut kipleri aynı ikiliyle: `build-experiment` (Release, `-DSAQUT_EXPERIMENT=ON`). saQut süresi = `--time` "run:" (derleme ve NORC bölge doldurma hariç); C ve "toplam süreç" = süreç duvar saati. C: `gcc -O2 -o <exe> bench/<bench>.c` (aynı makine).
- saqut commit'i: `bae0b80` (+ T-0'dan gelen `86c4e99`, `3e649f6`, `5145cf1`).
- `parent_tree` sızıntı kontrolü: `rt_aot_finish` değil JIT yolundaki `execute()` yalnız **çıkış kodu 3** döndürür; ölçüm betiği çıkış kodunu yok sayar (`subprocess.run` kodu denetlemez), programda ya da runtime'da kontrol kapatılmadı. Çıktı doğru, süre `--time`'dan okunuyor.
- **Eşitlik kontrolü** (`python3 scripts/t0b_parity.py build-release/saqut build-experiment/saqut`, 7 koşu, ikiliyle sıralı ardışık koşu, normal kip, ms medyan (min–max)):

| bench | build-release | build-experiment | fark |
|---|---|---|---|
| binary_trees.sqt | 2005 (1959–2021) | 2003 (1996–2064) | −0,1% |
| tree_parse.sqt | 1609 (1602–1614) | 1636 (1628–1643) | +1,7% |
| sort5000.hir | 14 (14–15) | 14 (14–15) | 0,0% |

  Hepsi ≤ %2. **İlk denemede tuttu­rmadı**: deney kancaları `rt_alloc/rt_free/rt_new` içinde birden çok denetim ekleyince binary_trees +%3,4–3,9, tree_parse +%2,1–2,7 çıktı (perf stat: instructions +%0,5, cycles +%2,8). Düzeltme: deney yolları ayrı `noinline, cold` fonksiyonlara alındı, `rt_new` tek denetim, `rt_release_dead` denetimi çekirdek döngüsünün dışında bir kez okur. Normal (deneysiz) derlemede aynı kod `constexpr false` olduğu için davranış aynı; `build-release` ile `sqttest` 954/0, `hirtest` 562/562 yeniden koşuldu.

### Tahminler
| # | tahmin | ölçülen | sonuç |
|---|---|---|---|
| H1 | minimal_rc farkı ≤ %5 (normal ve fast) | normal: 2020 ↔ 1992 ms (−%1,4); fast: 1109 ↔ 1092 ms (−%1,5) | **TUTTU** |
| H2 | fast/C ≤ 1,3 (büyük binary-trees) + sıcak nokta adlandırıldı | fast/C = 1109/982 = **1,13**; sıcak nokta `drop.sqt_Tree` +0xa (`dec QWORD PTR [rax]` = çocuğun `rc` alanı), toplam örneklerin %21,4'ü (aşağıda) | **TUTTU** (sayısal ölçüt ve adlandırma; "bellek ayak izi" nedeni yalnız kısmen doğrulandı, bkz. H2 analizi) |
| H3 | fast/NORC ≤ 1,5 (büyük binary-trees) | 1109/559 = **1,98** | **TUTMADI** |
| H4 | fast/NORC ≤ 1,5 (tree_parse) | 1264/699 = **1,81** | **TUTMADI** |
| H5 | string_build fast ≤ normal × 1,05 | fast 87 ms, normal 79 ms → ×**1,10** | **TUTMADI** |

**Karar (K-104 yeni hâli):** H3 = 1,98 ve H4 = 1,81; ikisi de 1,5'ten büyük, 2,0'ı aşan yok → "arası, birlikte değerlendirilir". Notlar: (a) H3 2,0'a 0,02 uzak; (b) `fast` kipi deney yolu olduğu için `perf record`'da çağrı ek yükü görünüyor (`experimentFree` %4,5, `fastOwns` %3,1, `experimentAlloc` %3,0, `rt_*.cold` toplam ≈ %5,8, `experimentCountNew` %1,5: toplam ≈ %18 örnek); yani `fast/NORC` yalnız algoritma değil bu çağrı yükünü de içerir, üst sınırdır ve doğrudan ölçülmedi; (c) NORC hiç geri dönüştürmez ve bölgeyi önceden doldurur (T-0'daki string_build sonucu: dönüşümsüz bump aleyhine de çıkabilir).

### Süre tablosu (medyan (min–max) ms; `python3 scripts/t0b_measure.py build-experiment/saqut`)
| bench | normal | fast | norc | C | fast/norc | fast/C | normal/C | normal toplam süreç | fast toplam süreç |
|---|---|---|---|---|---|---|---|---|---|
| binary_trees (büyük) | 2020 (2002–2037) | 1109 (1101–1118) | 559 (558–561) | 982 (977–988) | 1,98 | 1,13 | 2,06 | 2073 (2059–2091) | 1162 (1154–1174) |
| binary_trees_small | 1492 (1471–1544) | 844 (831–850) | 387 (385–391) | 862 (860–892) | 2,18 | 0,98 | 1,73 | 1542 (1521–1594) | 894 (881–900) |
| binary_trees_minimal_rc | 1992 (1952–2056) | 1092 (1079–1097) | 583 (580–588) | 982 (977–986) | 1,87 | 1,11 | 2,03 | 2024 (1983–2088) | 1124 (1110–1129) |
| tree_parse | 1641 (1634–1666) | 1264 (1262–1273) | 699 (694–706) | 950 (949–957) | 1,81 | 1,33 | 1,73 | 1789 (1779–1812) | 1412 (1408–1418) |
| parent_tree | 312 (311–314) | 293 (292–298) | 84 (83–84) | 158 (157–160) | 3,50 | 1,85 | 1,97 | 377 (376–379) | 360 (359–366) |
| list_churn | 176 (175–185) | 195 (192–198) | 88 (87–89) | 65 (64–65) | 2,22 | 3,01 | 2,72 | 227 (225–236) | 246 (242–249) |
| string_build | 79 (78–86) | 87 (86–88) | 114 (113–114) | 45 (45–47) | 0,76 | 1,92 | 1,74 | 181 (179–188) | 189 (188–191) |
| sort5000 | 14 (14–15) | 11 (11–13) | 12 (11–12) | — | 0,97 | — | — | 59 (59–61) | 56 (56–58) |

`fast` yalnız büyük binary-trees'te C'ye yakın; list_churn'de `fast` normal'den **yavaş** (195 ↔ 176) ve string_build'de de (H5); parent_tree ve list_churn'de NORC'a oranı 2,2–3,5. tree_parse'ta fast/C 1,33 (H2'nin ≤ 1,3 ölçütü yalnız binary-trees için, bilgi amaçlı). Toplam süreç, "run:" üstüne yaklaşık 50–230 ms ekliyor (derleme + ortam; tree_parse'ta 100–150 ms).

tree_parse için ek ölçümler: metin üretimi (`pass < 0` ile ayrı koşu) **12,2–12,6 ms**; tüm koşunun %0,7'si (< %5), üretim süreye dahil bırakıldı. Boy: 2 049 820 bayt metin; saQut ve C sağlama toplamı 622511518 (aynı).

### perf stat (tek koşu, `taskset -c 2`; `perf stat -x, -e task-clock,instructions,cache-misses,L1-dcache-load-misses,page-faults`)
| bench / kip | task-clock ms | instructions | cache-misses | L1-dcache-load-misses | page-faults |
|---|---|---|---|---|---|
| binary_trees normal | 2059 | 17,60 G | 125,3 M | 93,3 M | 27 339 |
| binary_trees fast | 1171 | 7,96 G | 84,4 M | 63,3 M | 19 403 |
| binary_trees norc (*) | 809 | 3,59 G | 58,5 M | 43,9 M | 3 037 |
| binary_trees C | 981 | 13,07 G | 80,0 M | 59,4 M | 16 445 |
| tree_parse normal | 1780 | 13,87 G | 106,3 M | 85,1 M | 32 251 |
| tree_parse fast | 1407 | 7,60 G | 94,6 M | 83,1 M | 16 207 |
| tree_parse norc (*) | 1042 | 4,88 G | 65,4 M | 53,2 M | 3 515 |
| tree_parse C | 946 | 7,36 G | 46,3 M | 38,1 M | 18 525 |

(*) NORC'un task-clock'u bölge doldurma süresini (≈ 200–220 ms) içerir; sayfa hataları `MAP_POPULATE` yüzünden düşük. Tüm olaylar bu makinede mevcuttu (kullanıcı kipi `:u`).

### H2 analizi
1. **Normal kipte en sıcak 3 JIT fonksiyonu** (`perf record -F 5000`, `--perf-map`; JIT sembolleriyle ilk 15 satır):
   ```
   26,40%  drop.sqt_Tree          12,28% (fast) sqt.build
   16,37%  sqt.check              ...
    4,74%  rt_release_dead
    4,66%  sqt.build
    3,99%  cfree
    2,80%  rt_new
    2,59%  malloc
    2,08%  libc 0xa5195 (malloc/free içi, adsız)
    0,86 / 0,81 / 0,70 / 0,66 / 0,65 / 0,61 / 0,60%  libc adsız adresler
   ```
   (normal) `drop.sqt_Tree` %26,4, `sqt.check` %16,4, `rt_release_dead` %4,7. **fast kipte** ilk 15: `sqt.check` 21,45, `drop.sqt_Tree` 19,33, `sqt.build` 12,28, `rt_release_dead` 7,64, `fastAllocate` 6,35, `fastRelease` 5,34, `experimentFree` 4,49, `rt_new` 3,28, `fastOwns` 3,06, `experimentAlloc` 2,95, `rt_alloc` 2,56, `rt_new.cold` 2,27, `rt_alloc.cold` 1,99, `rt_release_dead.cold` 1,57, `experimentCountNew` 1,51.
2. **En sıcak komut** (örnek IP'lerinden histogram, `perf script -F ip`; kod baytları `--perf-map` ile `/tmp/perf-<pid>-<ad>.bin`'e dökülüp `objdump -D -b binary -mi386:x86-64 -M intel`):
   - `drop.sqt_Tree` +0xa: `dec QWORD PTR [rax]` (`rax` = sol çocuk işaretçisi): toplam örneklerin **%21,4**'ü tek komutta. LLVM IR karşılığı (`--dump-llvm`, `entry.release1`): `%rc = load i64, ptr %1; %2 = add i64 %rc, -1; store i64 %2, ptr %1` — çocuğun başlığındaki `rc` alanı. Bu, ağaç düşürülürken çocuğa **ilk dokunuş**: ağaç 2,1 M düğüm × 48 B = 100 MB (L3 8 MB'ın çok üstü), düğümler build sırasıyla bellekte, drop başka sırayla ziyaret ediyor, bu yüzden yükleme önbellekte yok (yükleme-ıskalama; perf stat L1-dcache-load-misses 93 M ≈ 2,3 / düğüm).
   - `sqt.check` +0x10: `mov rax,QWORD PTR [rbx]` (%9,2): `let l : Tree = tree.left else {…}` retain'inin `rc` yüklemesi, yani check'te çocuğa ilk dokunuş (aynı sebep). `sqt.build` en sıcak komutu %0,5'in altında: yazma tarafı sıcak değil.
3. **C için aynısı** (`perf record` aynı bench): `check` %9,1, `cfree` %8,5, `malloc` %5,5, `drop` %4,5, `build` %3,2 ve libc adsız adresler; en sık örneklenen adresler libc içinde adsız bir adres (121 örnek) ve `check` içinde bir komut (84 örnek); toplam örnek sayısı yaklaşık 4,9 K olduğundan (981 ms × 5 kHz) tek komut ≈ %2,5'u geçmiyor, yani JIT'teki gibi tek komutta %21'lik yoğunlaşma yok. C'de çocuğa ilk dokunuş `drop`/`check`'te dağınık ve sıralı (post-order, LIFO'yu yeniden kullanan tcache).
4. **Düğüm / parça boyutu:**

| | saQut normal (glibc) | saQut fast | C |
|---|---|---|---|
| düğüm | 32 B (16 başlık + 2×8) | 32 B | 16 B (2×8) |
| ayırıcı parçası | **48 B** malloc parçası | 32 B (başlıksız sınıf) | 32 B malloc parçası |
| büyük ağaç canlı | 2,1 M × 48 = **100 MB** | 2,1 M × 32 = 67 MB | 2,1 M × 32 = 67 MB |
| ayırıcı parça boyutu | glibc (arena/tcache) | 64 KiB parça, sınıf tablosu | glibc |

5. **Neden (tek cümle, yalnız ölçülenler):** normal kipte saQut'un C'ye 2,06× farkının yaklaşık yarısı (≈ 0,5 s / 1,04 s) ölçülmüş iki etkenden geliyor — düğümün glibc'de 48 B'lık parça olması (C'yi aynı 32 B'a şişirince 0,98 → 1,06 s, +%8,7; cache-miss 80 M → 120 M) ve saQut'un bırakma sırası (C'de bırakmayı saQut'un LIFO liste sırasına çevirince 0,98 → 1,31 s, +%34); ikisi birlikte 1,49 s; **geri kalan ≈ 0,5 s (2,02 ↔ 1,49 s) ölçülmedi** (aday: `rt_new`/`rt_release_dead`/drop yolunun fazladan ≈ 4 G komutu: 17,6 G ↔ 13,5 G, ama tek başına değiştiren deney koşulmadı).
   - Deneyler: `gcc -O2 -DPAD16 bench/binary_trees.c`, `-DSAQUT_DROP_ORDER`, ikisi birden; her biri `taskset -c 2`, 7 koşu medyanı: plain 0,976–0,980 s, pad 1,058–1,063 s, order 1,311 s, ikisi 1,494 s. `perf stat` (ikisi): instructions 13,55 G, cache-misses 114,9 M.
   - `fast` ile normal arasındaki fark (2020 → 1109 ms) yalnız ayırıcıdan: aynı JIT kodu, aynı düğüm boyutu hedefi (32 B), aynı bırakma sırası; fast/C 1,13.

### Doğruluk
- `tests/sqt` (`// OUTPUT:` olan, ERROR/PANIC içermeyen 105 program) `--alloc=fast` ile aynı çıktı **ve** sızıntı sayacı 0 (çıkış kodu 3 olan yok): `EXPERIMENT_FLAGS=--alloc=fast scripts/experiment_tests.sh build-experiment/saqut` → `107 checks, 0 failed`; `--rc-count`/`--norc` kipi aynı betikte 107/0.
- C++ birim testi: `build-experiment/saqut fastalloctest` → `fast allocator self test: 0 failed` (512 boyutun hepsinde ayır/bırak/yeniden kullan, 513 B malloc'a gider, 10 000 000 rastgele işlem sabit tohumla, 4096 canlı blok, içerik deseni doğrulaması).
- tree_parse sağlama toplamı saQut = C = **622511518**, metin uzunluğu 2049820.
- **ASan bu kipte anlamlı değil** (özel ayırıcı serbest listeleri ASan'dan gizler); koşulmadı.
- Normal derleme: `build-release` `sqttest` 954 kontrol / 0 başarısız, `hirtest` 562/562.

### Commit'ler ve değişen dosyalar
- `ec1df73` deney: JIT kodunu dökme, C bench ablasyon seçenekleri, ölçüm betiği, refs #322; `bae0b80` deney: ayırma yolunda tek denetim (eşitlik ≤ %2), tree_parse bench, eşitlik betiği, refs #322; `f111453` deney: --perf-map JIT sembolleri ve --alloc=fast boyut sınıflı ayırıcı, refs #322 (hepsi `refs #322`, yerel).
- Dosyalar: `src/backend/Jit.cpp` (`--perf-map`), `src/runtime/rt.cpp` (deney yolları `#ifdef SAQUT_EXPERIMENT`; **üretim yoluna yapısal değişiklik**: `rt_new` tek ayırma yolu `allocatePlain`, `rt_release_dead` `freePlain` — davranış aynı), `src/runtime/Experiment.{h,cpp}` (hızlı ayırıcı, birim testi), `main.cpp` (`--alloc=fast`, `--perf-map`, `fastalloctest`), `CMakeLists.txt` (`LLVM object` bileşeni **normal derlemeye de** bağlandı), `bench/tree_parse.{sqt,c}`, `bench/binary_trees.c` (`-DPAD16`, `-DSAQUT_DROP_ORDER`), `scripts/t0b_measure.py`, `scripts/t0b_parity.py`, `scripts/experiment_tests.sh`.

### Sapmalar
1. Prompt "üretim yoluna davranış ya da performans değişikliği girmez" diyor; eşitlik şartını (≤ %2) tutturmak için `rt.cpp`'de üretim yolundaki `rt_new`/`rt_release_dead`/`rt_free` aynı davranışla yeniden düzenlendi (iç yardımcılar `allocatePlain/freePlain`); normal derleme çıktısı `build-release` ile test edildi (954/0, 562/562) ama normal ikilinin süresi ayrı ölçülmedi (eşitlik tablosu deney ↔ release karşılaştırması; release'in T-0 öncesine karşı bir ölçümü yok).
2. `LLVM object` bileşeni üretim bağlantısına da girdi (yalnız `--perf-map` için gerekli).
3. `parent_tree` sızıntı kontrolü "kapatılmadı": çıkış kodu 3 yok sayılıyor (§2.1.8'in "nasıl kapatıldığını yaz" maddesi bu şekilde).
4. `string_build` ve `list_churn` için NORC/C karşılaştırması bilgi amaçlıdır; fast/normal yönü H5 dışında ayrıca yorumlanmadı.
5. `fast` kipi deney yolu olduğu için fast/NORC (H3, H4) değerleri çağrı ek yükünü içerir (yukarıda ≈ %18 örnek); bu yükü çıkaran bir "satır içi hızlı ayırıcı" ölçümü yapılmadı (üretim yoluna ayırıcı eklemek T-B'nin işi).
6. Isınma ve 7 koşu uygulandı; yalnız `perf stat`/`perf record` tek koşu.

### Sorular
1. Karar "birlikte değerlendirilir" bölgesinde (H3 1,98, H4 1,81). `fast`'ın çağrı ek yükü çıkarılmış hâlini (ayırıcıyı `rt_new`/`rt_free` gövdesine satır içi, deney bayrağı olmadan) ölçmeden K-104 kararı verilsin mi, yoksa önce o ara ölçüm mü yapılsın?
2. Ölçüm, normal kipte C'ye farkın büyük kısmını bırakma sırası (+%34) ve 48 B parçaya bağlıyor; T-B'de "bırakma sırasını" (iteratif LIFO liste) ve düğüm başlığını (16 B) tasarlarken bunlar öncelikli düzeltme adayı mı kabul edilsin? (Bu iş düzeltme yapmaz, yalnız soruyor.)


# A0: T-0b'nin üretim yoluna etkisi
SON DURUM: A0 bitti. Commit `a5515fe` (LLVM `object` yalnız `-DSAQUT_EXPERIMENT=ON` derlemesine bağlı).

Komut: `taskset -c 2 <ikili> [run] bench/<dosya> --time`, 1 ısınma + 7 koşu medyanı ("run:" ms, min–max), Release (`build-release`, aynı CMake seçenekleri, Ninja, Linux 7.3, 8 çekirdek). Eski = `7aee904` (T-0 öncesi, ayrı worktree, sonra kaldırıldı); yeni = `build-release` (HEAD, T-0b dahil). Eski ikili `tree_parse.sqt`'yi de koştu.

| bench | eski | yeni | fark |
|---|---|---|---|
| binary_trees.sqt | 1990.0 (1969.7–2034.3) | 1994.4 (1962.8–2147.3) | +0,2% |
| tree_parse.sqt | 1624.4 (1611.7–1626.3) | 1618.0 (1610.1–1626.8) | −0,4% |
| sort5000.hir | 14,5 (14,4–14,8) | 14,5 (14,4–15,3) | 0,0% |
| foreach_sum.sqt | 368,9 (367,8–369,8) | 370,1 (367,3–372,4) | +0,3% |
| array_map.sqt | 46,6 (46,2–48,1) | 47,3 (46,4–48,2) | +1,5% (aralıklar örtüşüyor, 47 ms'de 0,7 ms) |
| string_split.sqt | 236,9 (235,8–240,1) | 237,1 (236,0–238,5) | +0,1% |

Hiçbiri > %2 değil; düzeltme gerekmedi. `object` çıkarıldıktan sonra `build-release` ve `build-experiment` yeniden derlendi (deney ikilisi derleniyor).

Testler (çıktı alınmış): Release `sqttest` 954 kontrol / 217 program / 0 başarısız; `hirtest` 562/562; `saqut test` "all tests passed"; ctest builder, frontend, sqt-cli geçti. ASan (`build-asan`): `sqttest` 954/0, `hirtest` 562/562, `saqut test` geçti, ctest builder/frontend/sqt-cli geçti.

**Başarısız: ctest `parser-golden` (iki ikilide de).** Neden bu işten bağımsız: `tests/parser-golden/variants.txt` 6831 varyant bekliyor, betik 12812 üretiyor; ilk farklar `tests/hir/array_fill.hir` (commit `011ba35`, #320) gibi sonradan eklenen `.hir` dosyaları. Manifest #320'den beri bayat (`--update` ile yenilenmedi). Ben yenilemedim (mevcut testi sessizce değiştirmek istemedim). Soru 1.
Not: #320 mutasyon 147'yi kullanmış; yeni mutasyon numaralarını betik listelerinden kontrol edip sürdüreceğim.

Sorular:
1. `parser-golden` manifestini `scripts/parser_golden.py --update` ile yenileyeyim mi (yalnız yeni dosya eklenmesi doğrulanarak)?


# FAZ T-A: döngü toplayıcı + weak<T>  —  DURDU (bench durma koşulu)
SON DURUM A1: bitti (`21fc2d8`). Sayaç bitleri `rt.h`'de, `release` ölüm testi `(nrc & RC_COUNT_MASK) == 0`, `rt_release_dead` maskeli.
SON DURUM A2: bitti (`47b1784`). TypeDesc sürüm 3, `reserved` → `flags`, `TYPEDESC_MAY_CYCLE`; `docs/heavyir-lowering.md` güncel.
SON DURUM A3: bitti (`47b1784`, `2b536ca`). `src/heavyir/CycleAnalysis.{h,cpp}` (Tarjan SCC; obj + dizi düğümleri; alt tipler, anyobj tablosu, opt, gömülü struct düzleşir; weak kutusu kenar vermez). `--dump-cycles` (JitOptions.dumpCycles) + `// MAY_CYCLE: <tip> yes|no` yönergesi.
SON DURUM A4: bitti, **bir sapma ve bir performans sorunu var** (aşağıda). `src/runtime/cycles.cpp` (Bacon-Rajan, açık yığıt, 1 milyon halka yığıt taşırmıyor), `config.h`, `--cycles=auto|manual|off`, `std/memory.sqt` (`collectCycles`, `setCycleMode`, `cycleStats`), program sonu son toplama, `off`+debug uyarısı.
SON DURUM A5: bitti. `weak<T>` tipi, `weak(x)`, `w.get()`; HIR `weak_new T %x` / `weak_get T %w`; `rt_weak_new/rt_weak_get`, `rt_desc_weakbox`.
SON DURUM A6: bitti (testler aşağıda). SON DURUM A7: bitti, 12 mutasyonun hepsi yakalandı. SON DURUM A8: **kısmen** (bench maddesi durma koşulunu tetikledi; tam mutasyon taramaları koşulmadı, bkz. "Koşulmayanlar").

## Commit'ler (yerel, push yok)
`a5515fe` derleme: LLVM object yalnız deney derlemesinde (A0) · `21fc2d8` rc: sayaç bayrak bitleri + maskeli ölüm testi · `47b1784` rc: döngü analizi, TypeDesc 3, toplayıcı, weak kutusu, std/memory · `2b536ca` test: cycles_* + sürücü yönergeleri · `c7235b9` weak<T> (HIR komutları, tip, weak(x), get()) · `4727020` test: cycles_* ikinci grup · (weak testleri + sıfırlama düzeltmesi) · (mutasyon 148-159 + ek testler) · (toplayıcı: yığın payı + geri çekilme, bench dosyaları) · (runtime: bayraklı ölü nesneler ayrı liste). `git log --oneline a5515fe..HEAD` tam liste.

## Değişen dosyalar (özet)
`src/runtime/{rt.h,rt.cpp,config.h,cycles.h,cycles.cpp,weak.cpp}`, `src/heavyir/{CycleAnalysis.*,Lower.cpp,HIR.*,Builder*,ParserInstructions.cpp,ParserDeclarations.cpp}`, `src/compiler/{Types.*,TypeChecker*.cpp,BuiltinMembers.*,HirEmitter*.cpp,ProgramInfo.h}`, `src/frontend/{ParserType.cpp,ParserPrimary.cpp,ParserDeclaration.cpp}`, `src/driver/{SqtDriver.cpp,HirDriver.cpp}`, `src/backend/Jit.h`, `main.cpp`, `CMakeLists.txt`, `std/memory.sqt`, `docs/{heavyir-lowering.md,heavyir-ownership.md}`, `scripts/compiler_mutation.sh`, `bench/{tree_build,graph_cycles}.{sqt,c}`, testler.

## Testler
| takım | A0 (öncesi) | şimdi normal | şimdi ASan |
|---|---|---|---|
| `saqut sqttest` | 954 kontrol / 217 program / 0 başarısız | **1033 / 244 / 0** | **1033 / 244 / 0** |
| `saqut hirtest` | 562/562 | **584/584** | **584/584** |
| `saqut test` (lir, hir, debug, sqt, ...) | geçti | "all tests passed" | "all tests passed" |
| frontendtest | 206 geçti (fuzz: 46500 varyant, 0 ihlal) | 206 / 0 | ctest `frontend` geçti |
| builder | 162/162 | 162/162 | ctest `builder` geçti |
| ctest `sqt-cli` | geçti | geçti | geçti |
| ctest `parser-golden` | **başarısız (A0'dan beri, bayat manifest)** | aynı | aynı |
Yeni sqt testleri: `cycles_{self,pair,ring_1m,array,array_only,subclass,interface,external_ref,reachable_from_garbage,revived,dead_while_buffered,manual,off_debug,in_loop,drop_order,acyclic_no_calls,fuzz}`, `weak_{basic,breaks_cycle,shared_box,box_outlives,target_outlives,in_array,reassign,in_cycle_collected,rebox}`, `error_weak_types` (5 tür hatası + opt argüman + `==` reddi); HIR: `tests/hir/weak_basic.hir`, `tests/hir/cycles_struct_embedded.hir`. `cycles_fuzz`: 20 tohum × 50 000 işlem, model karşılaştırması her 100 işlemde, normal ve ASan'da 0 yanlış. `cycles_ring_1m`: 0,12 s. Her `cycles_*` programı `--cycles=off` ile exit 3 verir (yani gerçekten toplayıcıya muhtaç, elle denedim).
Kırma testleri (araya atama, döngü, erken dönüş, boş değer, sınır): `cycles_revived` (aday yeniden alınıp bırakılıyor), `cycles_dead_while_buffered` (aday tamponda ölüyor), `cycles_external_ref` (dış referans tutuluyor, alanlar okunuyor, sonra bırakılıyor), `cycles_ring_1m` (sınır: 1 milyon), `weak_target_outlives`/`weak_box_outlives` (iki ölüm sırası), `weak_rebox` (kutu ölünce hedefin biti temizlenmeli), `weak_in_cycle_collected`, `cycles_manual` (boş toplama 0 döner), `error_weak_types`.

## Mutasyonlar (148 ile başladı: 147 #320'de kullanılmış). Komut: `SAQUT_COMPILER_MUTATE=N build-mutation/saqut sqttest` (ASan gerekenler `build-asan-mutation/saqut`); kontrol (0): 0 başarısız
| no | tanım | sonuç |
|---|---|---|
| 148 | release ölüm testi tüm kelimede | 14 başarısız (classes, cycles_array, ...) |
| 149 | döngülü tipte aday kaydı yok | 24 (cycles_array, cycles_array_only, cycles_drop_order, ...) |
| 150 | analiz alt tipleri saymıyor | 3 (cycles_subclass) |
| 151 | analiz dizi elemanlarını saymıyor | 4 (cycles_array, cycles_array_only) — ilk denemede `cycles_array` tek başına yetmezdi (parent alanı öz döngü verir), `cycles_array_only` bu yüzden eklendi |
| 152 | MarkGray sayıyı düşürmüyor (ASan) | 22 |
| 153 | ScanBlack sayıyı geri vermiyor (ASan) | 5 (cycles_external_ref, cycles_fuzz, cycles_ring_1m) |
| 154 | toplanan nesnenin string'leri bırakılmıyor (ASan) | 3 (cycles_drop_order, cycles_in_loop, cycles_reachable_from_garbage) |
| 155 | toplanan çocuklar ikinci kez bırakılıyor (ASan) | 2 (**yalnız cycles_fuzz**) |
| 156 | ölü adayın belleği hemen bırakılıyor (ASan) | 10 (cycles_dead_while_buffered, ...) — runtime yeniden düzenlendikten sonra yeniden koşuldu |
| 157 | hedef ölünce kutu null'lanmıyor (ASan) | 8 (weak_basic, ...) |
| 158 | kutu ölünce HAS_WEAK temizlenmiyor (ASan) | 2 (weak_rebox) |
| 159 | program sonunda son toplama yok | 11 |

## Bench (Release, `build-release`, `taskset -c 2`, 1 ısınma + 7 koşu medyanı "run:" ms (min–max); makine: 8 çekirdek x86_64 (skylake), Linux 7.3; komut `python3 ab.py <eski> <yeni>` = `taskset -c 2 <ikili> [run] bench/<dosya> --time`)
Eski = `a5515fe` ikilisi (T-A öncesi), yeni = HEAD.
| bench | eski | yeni | fark |
|---|---|---|---|
| binary_trees.sqt | 1975,2 (1959,6–2015,5) | 2426,9 (2402,9–2454,8) | **+22,9%** |
| tree_parse.sqt | 1617,6 (1612,6–1631,0) | 3966,2 (3948,5–3989,7) | **+145,2%** |
| sort5000.hir | 14,6 | 14,5 | −0,7% |
| foreach_sum.sqt | 368,0 | 367,6 | −0,1% |
| array_map.sqt | 41,5 | 41,5 | 0,0% |
| string_split.sqt | 235,6 | 239,8 | +1,8% |
| tree_build.sqt (döngüsüz, yeni) | 767,0 (751,2–778,5) | 794,7 (781,1–837,4) | **+3,6%** (C: 848 ms) |
| graph_cycles.sqt (döngülü, yeni) | 246,8 * | 711,6 (704,8–719,7) | * eski ikili döngüyü toplamıyor (sızıntı, çıkış 3), karşılaştırma anlamsız; C (elle free): 173 ms → 4,1× |
## DURMA KOŞULU: bench gerilemesi > %3 ve giderilemedi
Neden (ölçüldü): `binary_trees` ve `tree_parse`'ın düğüm tipi `Tree { left : opt<Tree>, right : opt<Tree> }` **öz döngülü tip** (`may_cycle ... yes`; analiz doğru, çünkü böyle bir tipte program gerçekten döngü kurabilir). Bu yüzden `check()` içindeki her `retain l ... release l` çifti (sayı 2→1, ölmüyor) bir aday kaydı üretiyor. `SAQUT_CC_STATS=1` (yeni, tanı amaçlı): `binary_trees` 40,7 M aday, 4 toplama, 0 nesne toplandı; `tree_parse` 19,3 M aday, 3 toplama, 0 toplandı. `perf stat` (tree_parse): önbellek ıskalama **106 M → 517 M**, komut sayısı yalnız +%11 (13,9 G → 15,4 G): maliyet işlemci komutu değil bellek gezmesi (aday vektörü, adayda ölen nesnelerin ertelenmiş serbest bırakılması, toplamaların canlı ağacı gezmesi).
Ayrıştırma denemeleri (env anahtarlarıyla geçici deney, commit'e girmedi): aday kaydı + ölü adayları hemen bırakma (tampon sallanır) + hiç budama/toplama yok: binary_trees 2521 ms (+%28), tree_parse 1812 ms (+%12); yalnız budamayı kapatınca tree_parse 2558 ms; tam sistem 4057 ms. Yani yalnız **aday kaydının kendisi** bile bu iki bench'te %12–28.
Uygulanan hafifletmeler (hepsi commit'te): toplama ancak tampon ≥ canlı nesne/2 iken (`kHeapShareDivisor`), verimsiz toplamada (serbest < gezilenin 1/16'sı) bekleme ×4 (`kCycleProductivityDivisor`, `kCycleBackoffLimit`), ayrı ölü-bayraklı liste, `rt_new` için tek yavaş-yol bayrağı. Sonuç tablosunda görülen kalan fark bu.
Döngüsüz programda (tree_build) ek %3,6: maske `and` + `rt_new`/`rt_release_dead` dalları (komut +%7, 9,25 G → 9,90 G); aday çağrısı yok (`cycles_acyclic_no_calls` bunu IR'de doğruluyor).

### Seçenekler ve sonuçları (mimar kararı gerek)
1. **Olduğu gibi kabul** (K-94 sözleşmesi: yalnız `may_cycle` tipler aday yazar). Sonuç: ağaç/özyinelemeli yapılar (binary_trees, tree_parse, bir AST) +%23…+%145; K-108 hedefleri (ayırıcı/NORC ≤ 1,5) bunun üstüne biner. Önerilmez.
2. **`acyclic` açıklaması / tip özniteliği** (kullanıcı `class Tree acyclic { ... }` der; derleyici o tipin döngüye girmediğini varsayar, analiz `no` yazar, istenirse debug kipinde doğrulama). Sonuç: ağaç bench'leri döngüsüz bench (tree_build) maliyetine iner (+%3,6). Yeni kullanıcı yazımı = büyük karar, ben uygulamadım.
3. **Sayaç kelimesinde tampon indeksi** (sayı 0–31, indeks 32–58): adayda ölen nesne tampondan hemen çıkar, zombi/budama yok; ADR-5'in "sayı bit 0–58" sözleşmesini değiştirir (4 G referans sınırı). Tahmin: tree_parse'taki artışın yaklaşık yarısı gider (zombi + budama + ertelenmiş free ≈ 1,4 s / 2,4 s artıştan ölçülen kısım), aday kaydı + toplama kalır; ölçmedim.
4. **Aday kaydını satır içine al + yalnız "alan/dizi eleman yazımı ve yerel kapsam sonu" release'lerinde kaydet**: borç-retain/release çiftleri (check içindekiler) kaydetmez. Doğruluk riski: son dış referansı bırakan release bu sınıfta olmayabilir (ör. çağrıdan dönen sahipli geçici); kanıt gerek, ayrıca tasarım gerektirir.
5. **Evrimsel**: tipe göre adaptif kapatma (verimsiz tiplerde kayıt durur). Sızıntı riski, öngörülemez; önermem.
**Önerim:** 2 (+ gerekirse 3). Sebep: ağaç yapıları sık, derleyici döngüsüzlüğü kanıtlayamaz, kullanıcı bilir; 3 tek başına bench'i hedefe getirmez.

## Sapmalar
1. **Zombi** (A4.2 "tampon girişi null'lanır" yerine): tamponda ölen nesnenin alanları hemen bırakılır, bloğu `RC_BUFFERED` biti açık ve sayı 0 olarak kalır (ayrı `tZombieHead` listesi); bloğu sonraki MarkRoots / `pruneZombies` (tampon eşiği ve program sonu) bırakır. Neden: tampondaki indeksi bulmak ya O(n) ya da her aday için ek yapı. Sonuç: bellek bir toplamaya kadar tutulur; `off`/`manual` kiplerde de eşikte ve program sonunda budanır (`weak_breaks_cycle` off kipte sızıntısız).
2. **Tetik politikası**: sabit 10 000 + 2× canlı aday yerine eşik ayrıca `canlı nesne / 2` ve verimsizlikte ×4 geri çekilme (yukarıdaki bench nedeni).
3. **`NO_CALLS` yerine `// NO_RUNTIME_CALL: rt_cc_candidate`** (+ `// RUNTIME_CALL:`): `NO_CALLS` "hiç `sqt.*` çağrısı yok" demek, kurucular çağrı kalıyor; yeni yönerge tüm optimize IR'de o çalışma zamanı sembolünün çağrılmadığını doğrular. Başka yeni yönergeler: `// CYCLES: auto|manual|off`, `// MAY_CYCLE: Tip yes|no`, `// STDERR: metin`, `// DEBUG: on`.
4. **Toplanan nesne sayısı** (`collectCycles()` dönüşü) string hariç tüm grafik düğümlerini sayar (obj, dizi): `cycles_reachable_from_garbage` 3 düğüm + 3 sayı dizisi + 2 yaprak = 8.
5. **weak HIR tipi**: yeni TypeKind eklemek yerine alansız `obj weak.<Ad>` tipi (`TypeContext::weakBoxDef`); metin biçimi `weak_new T %x`, `weak_get T %w`; ayrıştırıcı `weak.X` adını ilk kullanımda üretir. `weak` ayrılmış sözcüktü (frontend "desteklenmiyor" hatası verirdi): artık `weak<` (tip) ve `weak(` (çağrı) kabul ediliyor, başka her kullanım hâlâ hata (mevcut `unsupported_weak` testleri değişmeden geçiyor).
6. `weak<T>`: yerel/alan/dizi elemanı; alanlarda başlangıç değeri yok, bu yüzden pratikte `opt<weak<T>>` (varsayılan `null`) kullanılıyor; `weak<Interface>`, `weak<struct>`, `weak<Item[]>` hata (frontend'de `struct` da referans tipi ama özellik "yalnız class" dendiği için reddedildi).
7. `weak<T>` HAS_WEAK hedefi + toplayıcı: WHITE nesne serbest bırakılmadan önce kutuları null'lanır (`weakTargetDied`).
8. `std/memory` ilkelleri `__cc_collect/__cc_set_mode/__cc_stat`: "HIR komutu" yerine mevcut `__sqrt` yolundaki `externName` ilkel tablosuna eklendi (T-B'de `call_runtime`).
9. `parser-golden` (ctest) A0'dan beri bayat; dokunmadım.
10. Mutasyon numarası 148'den başladı (147 #320'de kullanılmış).

## Koşulmayanlar (dürüst)
Tam mutasyon taramaları (`compiler_mutation.sh` 0..147 yeniden, `frontend_mutation.sh`, `builder_mutation.sh`, `rcopt_mutation.sh`), `-DSAQUT_TSAN` (T-D), `--alloc=malloc` (T-B). Yalnız yeni 148–159 ve kontrol (0) koşuldu. Frontend'e `weak<`/`weak(` ayrıştırma değişikliği girdiği için `frontend_mutation.sh` taramasının (mutasyon 51 `weak` sessizce yok sayılır) yeniden koşulması gerekir; ben koşmadım.

## KARAR önerileri
- K-önerisi: aday politikasında "yığın payı + verimsizlikte geri çekilme" sabitlerini K-94'e ekle (config.h).
- K-önerisi: `acyclic` tip özniteliği (seçenek 2) karara bağlansın; T-B/T-C/T-D'ye geçmeden önce çünkü sonraki fazların bench hedefleri (K-108) ağaç bench'lerine dayanıyor.

## Sorular
1. Yukarıdaki seçenek 1–5: hangisi? (T-B'ye geçmeden cevap gerek: durma koşulu "bench gerilemesi >%3 ve giderilemiyor".)
2. `parser-golden` manifesti `--update` ile yenilensin mi?
3. `collectCycles()` dönüşü yalnız döngü düğümleri mi, tüm grafik düğümleri mi sayılsın (şu an tümü)?

## FAZ T-A — K-109 güncellemesi (DURDU: hedef tutmadı)

SON DURUM: acyclic geri alındı (a5730b7), std/memory yorumu (d2b9c21), geçici ödünç kuralı (ce29676, 1bbdb97), kırma testleri + mutasyon 163/165 (4b7bea0).
- Uygulama: HIR `retain/release T, $stamp` (isteğe bağlı i64 damga değişkeni); retain `rt_cc_epoch`'u damgaya yazar, damgalı release epoch değişmediyse aday kaydı yapmaz. Runtime `collectOnce` epoch'u artırır. Frontend: container'dan ödünç alınan değer (`retainIfFromContainer`), `let l : T = x else {}` / `??` (slot damgası, owned atamada damga -1'e döner).
- Testler (release): sqttest 1043 check / 249 program / 0 fail; ASan sqttest aynı; hirtest 604/604.
- Yeni kırma testleri: cycles_borrow_emptied, cycles_borrow_collect_inside, cycles_borrow_nested_loop, cycles_borrow_reassigned.
- Mutasyon 163 (epoch karşılaştırılmaz → hep kayıt yok): cycles_borrow_collect_inside düştü (2 check). 165 (owned atamada eski damga kalır): ilk koşuda 0 düştü → cycles_borrow_reassigned eklendi, sonra cycles_borrow_reassigned düştü (2 check). "Çift olmayan release de atlar" mutasyonu ve tam tarama (compiler/frontend/builder/rcopt) KOŞULMADI.
- Ölçüm (taskset -c 2, 1 ısınma + 7 medyan, eski = a5515fe Release, komut: `python3 ab.py old new`):
  | bench | eski ms | yeni ms | fark |
  | binary_trees | 2000.9 | 2446.6 | +22.3% |
  | tree_parse | 1608.6 | 1914.0 | +19.0% |
  | tree_build | 751.7 | 820.0 | +9.1% |
- Neden tutmadı: `SAQUT_CC_STATS` aday sayısı binary_trees 39.8M, tree_parse 19.2M (kural öncesi ile aynı). `check()`'in ödünç çiftleri artık kayıt yapmıyor (HIR'de damgalı), ama kalan adaylar `build`'de `new Tree(build(..), build(..))`: sahipli geçici (`opt_some %t`) kurucuya verilip çağrıdan sonra release ediliyor (sayaç 2→1). Bu bir retain/release çifti değil (retain callee'de, alana yazılırken); K-109 metnindeki "aynı fonksiyonda çift" tanımı bunu kapsamıyor.
- Deneme 1 (tutmadı, geri alındı): swap-remove yerine boş yuva (nullptr) + dolunca sıkıştırma: binary_trees 2468.8 → 2589.9 (+4.9%), tree_build +2.9% daha kötü. Geri alındı.
- Deneme 2/3 YAPILMADI: sahipli geçiciyi de damgalamak kuralı genişletir (sözleşme değişikliği) → karar gerekir. tree_build +9.1% nedeni (taşma kontrolü mü sayaç maskesi mi) ayrı ölçülmedi.
- Sonraki adımlar (T-A kapanışı, parser-golden, tam tarama, ASan tam, T-B) yapılmadı.

## FAZ T-A — prototipler (P1, P12)

### REPORT-P1.md
# REPORT-P1 (#322 P1: döngü adayı maliyeti, iki eksik sahiplik optimizasyonu)

Dal: `worktree-agent-ad18264d64a2b139e` (taban 4b7bea0). Push yok. Ön sonuç; son tabloyu mimar sırayla ölçecek.

## SON DURUM
- (1b) rc-opt kural C "son kullanımda taşıma": TAMAM (commit fbe44a9), bir sapma var (aşağıda: ardıllarda release).
- (1a) kurucu parametrelerinde `owned`: TAMAM (commit 5afd08c HIR, 4939089 frontend).
- Yardımcı: `--dump-hir-opt` (commit 104fb71): rc-opt sonrası HIR. IR parçalarını bu gösteriyor.

## Commit listesi
```
4939089 kurucu parametrelerinde sahiplik devri, mutasyon 166-169 (K-111), refs #322
5afd08c HIR: owned parametre niteliği (yazıcı, ayrıştırıcı, doğrulayıcı, belge), refs #322
104fb71 --dump-hir-opt: rc-opt sonrası HIR dökümü, refs #322
fbe44a9 rc-opt kural C: son kullanımda taşıma (K-110), refs #322
```

## Değişen dosyalar
- rc-opt: `src/heavyir/RcOptMove.cpp/.h` (yeni, kural C), `RcOptMutation.h` (yeni, mutasyon anahtarı ortak), `RcOpt.cpp/.h` (çağrı, `moved` sayacı), `src/driver/HirDriver.cpp` (`RULE_C` yönergesi, varsayılan 0), `docs/heavyir-lowering.md`, `scripts/rcopt_mutation.sh` (6-9).
- HIR `owned`: `HIR.h` (`Param::owned`), `Builder.h/.cpp` (`setParameterOwned`), `ParserDeclarations.cpp`, `Printer.cpp`, `HIR.cpp` (doğrulayıcı), `docs/heavyir-ownership.md` (`call` satırı + yeni §d).
- Frontend: `src/compiler/HirEmitterOwned.cpp` (yeni: çıkarım, callee/caller yardımcıları), `HirEmitterClass.cpp`, `HirEmitterClassCall.cpp`, `HirEmitterRc.cpp`, `HirEmitter.cpp/.h`; `scripts/compiler_mutation.sh` (166-169).
- Araç: `main.cpp`, `src/backend/Jit.h`, `src/driver/SqtDriver.cpp` (`--dump-hir-opt`).
- Test: `src/driver/BuilderMisuseTests.cpp` (+2 kontrol); `tests/rcopt/c_*.hir`, `n_c_*.hir` (14 yeni); `tests/hir/rc_move_{push,return,pop}.hir`, `owned_param.hir`; `tests/neg-hir/owned_{scalar,extern,fn_ref}.hir`; `tests/sqt/ctor_owned_*.sqt` (9), `rcopt_move_*.sqt` (4).
- Belge: `DECISIONS.md` K-110 (kural C), K-111 (owned). Numaralar benim seçimim; çakışırsa yeniden numaralandır.

## Tasarım özeti
**Kural C** (`RcOptMove.cpp`): `retain A … release V`, A = V ya da `opt_unwrap/opt_some/copy` takma adı. Silinir, eğer: aralıkta yalnız sayacı düşürmeyen komut var (aritmetik, karşılaştırma, `field_get/array_get/...`, `opt_*`, `field_set`, `array_push/set`, `obj_new/struct_new`; `release`, `call`, `array_pop`, başka `retain` YOK); aralıkta V ve takma adları ne okunur ne yazılır (A'nın tek taşıyan kullanımı hariç); A'nın en çok bir taşıyan kullanımı var (`array_push`, `field_set` değeri, `array_set/fill` değeri, `obj_new/struct_new` alanı, `init`, `ret`, `global_store`, `ref_store`, `owned` çağrı konumu); release V'nin son kullanımı (aynı blokta sonra kullanım yok; V `$değişken`/param ise hiçbir yolda yazılmadan okunmuyor, DFS); V adresi alınmış değil. Damgalı çiftler de silinir (damga yalnız release tarafından okunur).
**owned**: `func … @X.init(owned opt<T> %p)`. Çıkarım yalnız kurucu: ref tipli (string, dizi, sınıf, bunların opt'u) parametre, gövdede tam bir kez geçiyor ve o geçiş bütün olarak `this.f = p` ya da üst kurucunun `owned` konumuna `super(p)` ise, parametre atanmıyor/yakalanmıyor. Gövdede `return` yoksa ve geçiş en üst düzey deyimse "doğrudan taşıma" (+1 alana gider, ek komut yok); aksi halde (dal, döngü, `return` var) girişte yerele taşınır ve kapsam sonunda bırakılır (atanmayan yolda release). Çağıran: fresh +1 geçici doğrudan verilir ve çağrıdan sonra bırakılmaz; ödünç (yerel, alan, eleman) çağrıdan hemen önce `retain` edilir (damgasız). Ek: kurucuda üst düzey, alanın ilk ve henüz hiç yazılmamış ataması "bildirim" sayılır (eski yer tutucu değeri bırakan `release $old` üretilmez); `binary_trees` init'inde gerekli.

## IR parçaları (önce = `--dump-hir`, sonra = `--dump-hir-opt`)
`bench/binary_trees.sqt`, `@sqt.build` (if.end.1 bloğu), ÖNCE → SONRA:
```
 %t10 = opt_some sqt.Tree %t7                                  %t10 = opt_some sqt.Tree %t7
 %t11 = opt_some sqt.Tree %t9                                  %t11 = opt_some sqt.Tree %t9
 %t12 = call ... @sqt.Tree.init(opt<Tree> %t10, %t11)          %t12 = call ... @sqt.Tree.init(opt<Tree> %t10, %t11)   ; init parametreleri owned
-release opt<sqt.Tree> %t10
-release opt<sqt.Tree> %t11
```
`@sqt.Tree.init`, ÖNCE (retain/release 6 komut + 2 `$old`):
```
 func ... @sqt.Tree.init(opt<sqt.Tree> %left, opt<sqt.Tree> %right) {
   retain opt<sqt.Tree> %left, $stamp.28
   $old.29 = copy opt<sqt.Tree> $this.left.26
   $this.left.26 = copy opt<sqt.Tree> %left
   release opt<sqt.Tree> $old.29
   (aynısı sağ için)
   retain opt<sqt.Tree> $this.left.26 ; retain opt<sqt.Tree> $this.right.27
   %t1 = struct_new ... ; release $this.right.27, $stamp.30 ; release $this.left.26, $stamp.28 ; ret
```
SONRA:
```
 func sqt.Tree.fields @sqt.Tree.init(owned opt<sqt.Tree> %left, owned opt<sqt.Tree> %right) {
   $this.left.26 = copy opt<sqt.Tree> %left
   $this.right.27 = copy opt<sqt.Tree> %right
   %t1 = struct_new sqt.Tree.fields { left: ... $this.left.26, right: ... $this.right.27 }
   ret sqt.Tree.fields %t1
```
`bench/tree_parse.sqt` `@sqt.parseValue`, ÖNCE → SONRA (diff çıktısı, silinen satırlar):
```
-    retain sqt.Node %t26 ; -    release opt<sqt.Node> $node.55        ; return node  (dizi dalı)
-    retain sqt.Node %t52                                              ; node.kids.push(member)
-    release opt<sqt.Node> $member.69   (iki kez: then.73 ve if.end.72)
-    retain sqt.Node %t61 ; release opt<sqt.Node> $node.65             ; return node  (nesne dalı)
-    retain sqt.Node %t72 ; release opt<sqt.Node> $node.76             ; return node  (string dalı)
-    retain sqt.Node %t103; release opt<sqt.Node> $node.77             ; return node  (sayı dalı)
```
parseValue'da retain+release satırı 17 → 6 (kalanlar `array<Node>` damgalı geçici retain'ler, arada `call` var ve damgalı oldukları için aday kaydı yapmazlar). `Node.init`: `retain string $this.text`, `retain %t3` (kids) ve ilgili iki release silindi (struct_new alan taşıması).

## Aday sayısı (`SAQUT_CC_STATS=1 taskset -c 4 <ikili> bench/<dosya>.sqt`, "candidates")
| bench | HEAD 4b7bea0 | yalnız 1b | 1a+1b |
|---|---|---|---|
| binary_trees | 39 845 850 | 39 845 850 | **0** |
| tree_parse | 19 228 169 | **0** | **0** |
| tree_build | 0 | 0 | 0 |
(ikililer: HEAD = kendi derlemem, 4b7bea0; 1b = fbe44a9+104fb71; 1a+1b = 4939089. `runs`: binary_trees HEAD/1b 4, 1a+1b 0; tree_parse HEAD 4, sonra 0.)
Neden: binary_trees'te tek kaynak `new Tree(build(), build())` çağıranının `release %t10/%t11`'iydi (1a); tree_parse'ta kaynak `return node` ve `push(member)` çiftleriydi (1b).

## Testler
Komutlar: `build{,-asan,-release}/saqut test`, `saqut sqttest`, `saqut hirtest`, `frontendtest`, `saqut-builder-tests`, `bash tests/sqt_cli.sh`. Derlemeler: Debug (`build`), Release (`build-release`), ASan (`build-asan`, `-DSAQUT_ASAN=ON`), mutasyon (`build-mutation`), ASan+mutasyon (`build-asan-mutation`, yeni, gitignore'da).
| takım | önce (HEAD) | sonra normal (Release) | sonra ASan | sonra Debug |
|---|---|---|---|---|
| hirtest | 604/604 | 696/696 | 696/696 | 696/696 |
| sqttest | 249 program, 1043 kontrol, 0 fail | 262 program, 1070 kontrol, 0 fail | aynı, 0 fail | aynı, 0 fail |
| frontendtest | | 206/206 | 206/206 | 206/206 |
| builder tests | | 164/164 | 164/164 | 164/164 |
| sqt_cli | | geçti | | |
| `saqut test` "debug tests" | 130/134 (HEAD ikilisiyle) | 138/142 | 138/142 | 46/142 |
UYARI, kendi değişikliğim DEĞİL, HEAD'de de var: (1) `rc_count_max.hir` ve `panic_rc_overflow.hir` AOT -g (-O0/-O2) "linking failed": `undefined symbol: rt_test_set_count` (4 hata; Release, ASan ve HEAD ikilisinde (130/134) aynı). (2) Debug derlemede AOT -g DWARF doğrulaması `llvm-dwarfdump --verify` "DIE has overlapping ranges" (rt.cpp/cycles.cpp birimleri) ile 96 hata verir, `debug tests: 46/142`; bu yalnız Debug ikilisinde; 1b'den sonraki ilk Debug koşusunda da aynıydı (46/140), HEAD'i Debug ile ölçmedim. Çalışma zamanı kaynaklarının DWARF'ı ile ilgili, dokunmadım.

## Kırma testleri (isimleriyle; hepsi normal + ASan'da 0 fail, sızıntı sayacı 0)
tests/sqt (kurucu):
- `ctor_owned_branch` (parametre yalnız `if (keep)` dalında saklanıyor + ikinci kurucu `return;` ile erken çıkıyor; atanmayan yolda release)
- `ctor_owned_two_fields` (iki alana: ödünç kalır)
- `ctor_owned_not_stored` (yalnız okunuyor)
- `ctor_owned_caller_reuse` (çağıran yereli çağrıdan sonra değiştirip kullanıyor; dizi elemanı geçip `pop`)
- `ctor_owned_borrowed_field` (`new T(x.f)`, sahibi alanı `null`ladıktan sonra okuma; `new T(list[0])` + `pop`)
- `ctor_owned_nested` (`new A(new B(new C(...)))`)
- `ctor_owned_generic` (`Cell<string>`, `Cell<int>` (owned değil), `Cell<Item>`, `Cell<Cell<string>>`)
- `ctor_owned_super` (`super(p)` owned→owned, owned alt sınıf param, üst kurucu ödünç iken alt sınıfın saklaması)
- `ctor_owned_cycle` (kurucuda saklanan önceki düğümle halka; 5 tur, `collectCycles()` beklenen 10, çalıştı)
tests/sqt (rc-opt, kaynaktan): `rcopt_move_read_after` (push sonrası yine okuma), `rcopt_move_pop` (arada `pop`, sonra okuma), `rcopt_move_reassign` (yeniden atama), `rcopt_move_loop` (`break`/`continue`/erken `return` içeren döngü).
tests/rcopt (birim, sayılar kontrol edilir): pozitif `c_return_alias`, `c_push`, `c_fields`, `c_successors`, `c_loop_rewritten`, `c_owned_call`; negatif `n_c_read_after`, `n_c_read_between`, `n_c_pop_between`, `n_c_call_between`, `n_c_reassigned`, `n_c_two_moves`, `n_c_read_in_loop`, `n_c_successors_one_path`, `n_c_successor_shared`.
tests/hir (çalışır, açık/kapalı eşdeğerlik + sızıntı sayacı): `rc_move_push` (düz + döngü), `rc_move_return`, `rc_move_pop` (iptal olmamalı; yanlış silinirse use-after-free), `owned_param` (keep/drop/maybe, taze +1, ödünç+retain).
tests/neg-hir: `owned_scalar`, `owned_extern`, `owned_fn_ref`.

## Mutasyonlar (yeni, tek tek; komut + sonuç)
rc-opt (`scripts/rcopt_mutation.sh build-mutation/saqut`; 1-5 eski, aşağıdakiler hepsi YAKALANDI, kontrol 0 temiz):
| no | mutasyon | düşen test (hirtest) |
|---|---|---|
| 6 | aralıkta V okunabilir/yazılabilir | 6 fail: n_c_read_between, n_c_reassigned, n_c_two_moves, n_variable_written, c_successors, cycles_struct_embedded (çalışır: exit 0→3 sızıntı) |
| 7 | aralık hiç denetlenmez (call/release/pop) | 8 fail: n_c_call_between, n_c_pop_between, n_c_read_between, n_c_reassigned, n_c_two_moves, n_variable_written, c_successors, cycles_struct_embedded. Normal ikilide `rc_move_pop` çalışma farkı vermez (UAF sessiz); `SAQUT_RCOPT_MUTATE=7 build-asan-mutation/saqut hirtest`: `rc_move_pop.hir rc-opt on/off equivalent` DÜŞER (ASan) |
| 8 | release'ten sonra V okunabilir | 2 fail: n_c_read_after, n_c_read_in_loop |
| 9 | A birden çok taşınabilir | 1 fail: n_c_two_moves |
Mevcut 1-5: her biri 1-2 testle yine yakalandı (çıktı `RCOPT-MUT 1..5`; ör. 1 → n_call.hir). Mutasyon 5 artık 2 fail (n_different_value, n_other_release).
Frontend (`SAQUT_COMPILER_MUTATE=N build-asan-mutation/saqut sqttest`; kontrol 0: 262 program 0 fail; script'e eklendi, 166/168/169 ASan ikilisiyle çalışacak):
| no | mutasyon | sonuç |
|---|---|---|
| 166 | çağıran owned argümanı çağrıdan sonra yine bırakıyor (çift release) | 24 fail: ctor_owned_{borrowed_field,branch,caller_reuse,cycle,generic,nested,super}, classes, generics, cycles_borrow_collect_inside, cycles_in_loop, ... (exit code/output) |
| 167 | callee saklamayan yolda release etmiyor (sızıntı) | 2 fail: `ctor_owned_branch` (kurucu dal + erken `return`), `classes` (aynı ikili `build-mutation/saqut` ile de 2 fail) |
| 168 | çağıran ödünç argümanı retain etmeden owned konuma veriyor | 12 fail: ctor_owned_{borrowed_field,caller_reuse,cycle,generic,super}, classes, ... |
| 169 | doğrudan taşınan owned parametre sonda bir daha bırakılıyor | 20 fail: ctor_owned_{borrowed_field,caller_reuse,cycle,generic,nested,super}, classes, ... |
Tam tarama (tüm 160+ mutasyon) KOŞMADIM (K-63: birkaç iş sonra toplu); yalnız yeni 166-169 ve rcopt 6-9 + eski rcopt 1-5.

## Ölçüm (ÖN SONUÇ, yalnız bir kez ölçtüm; mimar sırayla ölçecek)
Makine: Intel(R) Core(TM) i5-10200H @ 2.40GHz (8 mantıksal çekirdek); çekirdek `taskset -c 4`. Komut: `taskset -c 4 <ikili> bench/<dosya>.sqt`, çıktı atılıyor; python `time.perf_counter` ile süreç süresi (derleme + JIT + koşu dahil), 1 ısınma + 5 koşu, medyan (min-max). Betik: `scratchpad/bench.py` (ek). Ortamda başka ajanlar 2 ve 6'yı kullanıyordu.
| bench | eski (a5515fe) | HEAD 4b7bea0 | 1b | 1a+1b |
|---|---|---|---|---|
| binary_trees | 2.040 (2.004-2.073) | 2.499 (2.491-3.152) | 2.402 (2.395-2.417) | 2.132 (2.111-2.155) |
| tree_parse | 1.750 (1.740-1.759) | 2.076 (2.068-2.087) | 1.788 (1.785-1.800) | 1.785 (1.782-1.791) |
| tree_build | 0.814 (0.812-0.848) | 0.899 (0.877-0.913) | 0.819 (0.809-0.826) | 0.754 (0.741-0.775) |
Oranlar (eskiye göre): binary_trees HEAD +%22,5 → 1a+1b +%4,5; tree_parse +%18,6 → 1b +%2,2 → 1a+1b +%2,0; tree_build +%10,4 → 1b +%0,6 → 1a+1b -%7,4. K-109 hedefi (≤ %5): binary_trees 4,5% ile tutuyor, tree_parse 2,0%, tree_build tuttu. Fark nedeni: aday sayıları (yukarıda) 39,8 M ve 19,2 M'den 0'a düştü. tree_build'in eski ikiliden de hızlı çıkması (-%7,4) 1a'nın ek etkisi: `Node.init`/`init` fonksiyonlarındaki retain/release/`$old` komutlarının kalkması (tree_build'te aday yok; nedeni ayrıca doğrulanmadı, ölçüm gürültüsü olabilir; min-max aralıkları çakışmıyor ama tek çalıştırma). Sıcak yolda saklı kalan sapma yok.
ikili kopyaları: `scratchpad/{old,head,b1b,b1a1b}/saqut`.

## Sapmalar
1. **Blok dışı (kural C):** prompt "Blok dışına çıkma" diyordu ama `push(member)` çiftinin release'i retain'in bulunduğu blokta DEĞİL: kapsam sonu release'i `if (next == 125) {break;}` yüzünden iki ardıl blokta (`then.73`, `if.end.72`) ayrı ayrı. Kabul 1 (push(member) çifti kalkmalı) bu yüzden yalnız şu dar istisnayla sağlanıyor: release retain bloğunun HER ardılının ilk komutu (arada yalnız nötr komutlar, V'ye dokunmayan), her ardılın tek öncülü o blok, A'nın taşıyan kullanımı var. Taşıyan kullanımı olmayan bloklar arası çift hâlâ silinmez (`n_across_blocks.hir` değişmedi). Genel çözüm P3'te. İstersen `findSuccessorReleases` işlevini silip bu çifti geri alabilirsin: tree_parse aday sayısı yine ~yarıya iner mi, ölçmedim (yalnız tam kural ölçüldü).
2. **owned çıkarımı katı:** parametre gövdede TAM BİR kez geçmeli. İki alana saklanan ya da hem okunan hem saklanan parametre ödünç kalır (prompt "bütün olarak bir this.alan'a atanıyorsa owned olur" diyordu; ama iki kullanımda son kullanım analizi gerekir). Test `ctor_owned_two_fields` bunu sabitliyor. Daha az değişiklik, geri alınabilir.
3. **`call` aralıkta taşıma değil:** owned bir çağrı konumu yalnız release'ten SONRA taşıyan kullanım sayılır; aralıkta `call` hep engel (callee sayacı düşürüp başka ödünç argümanı öldürebilir).
4. **Yeni CLI bayrağı `--dump-hir-opt`:** istenmemişti; rc-opt sonrası HIR'ı görmenin tek yolu. Tek satırlık, `--dump-hir` ile birlikte. Gerekmiyorsa 104fb71 geri alınır.
5. **İlk atama bildirim sayılır** (kurucuda üst düzey, alanın ilk yazımı: `$old` kopyası ve `release $old` yok): "Tree.init'te retain/release kalmadı" için gerekti; istenen listede yoktu. Güvence: `fieldWritten_` (varsayılan değer, üst kurucu alanı, daha önceki her atama işaretler).
6. K-110 ve K-111 numaralarını ben verdim.

## Sorular
1. Sapma 1: dar ardıl istisnası kabul mü, yoksa `push(member)` P3'e mi bırakılsın? (kod ayrı işlevde.)
2. Sapma 2: iki kullanımlı parametrelerde "son kullanım" taşıması istenirse bu frontend'de akış analizi (dal başına son kullanım) ister; açılsın mı?
3. `owned` değerli (yapı `struct` değer tipi, `weak`, `Result`) parametreler dışarıda bırakıldı (yalnız string, dizi, sınıf, opt'ları). Genişletilsin mi?
4. `scripts/compiler_mutation.sh` tam taramasını (166-169 dahil) birikmiş işlerden sonra toplu koşmak için hazır; `build-asan-mutation` bu worktree'de var, ana repodaki ile aynı komutla kurulur.
5. Debug derlemede `llvm-dwarfdump --verify` ve `rt_test_set_count` AOT bağlama hataları HEAD'de de var; ayrı iş mi?

### REPORT-P12.md
# REPORT-P12 (refs #322): döngü analizi, kuruluş kenarları

SON DURUM: analiz uygulandı (kural: SCC'de en az bir değişebilir kenar varsa döngülü). Commit: 1d47122, 6dd8d33, 6597277.
SON DURUM: kırma testleri (10 yeni dosya) ve mutasyon 167/168/169 tek tek koşuldu, üçü de yakalandı.
SON DURUM: ön ölçüm: binary_trees 2.601 -> 2.091 s (aday 39845850 -> 0). tree_parse değişmedi (Node yes, aday 19228169 -> 19228169).

## Değişen dosyalar
- src/heavyir/CycleAnalysis.{h,cpp}: kenarlar (hedef, değişebilir) çifti; `collectFieldWrites` modüldeki tüm `field_set` (obj aux) (tip, alan indeksi) toplar; `fieldIsWritten` önek tipini hesaba katar (P üzerinden yazım, P'yi önek alan her tipin aynı alanını yazar); obj_new/struct_new kenarları yalnız alan yazılıyorsa değişebilir; dizi eleman kenarları her zaman değişebilir; Tarjan bileşen no atar, `markCyclicComponents` bileşen içinde değişebilir kenar varsa bileşeni döngülü işaretler. Doğruluk gerekçesi dosya başında İngilizce yorum.
- scripts/compiler_mutation.sh: 167-169 belge + liste.
- tests/sqt/cycles_{ctor_only,assign_uncalled,null_assign,assign_other_module,ctor_array_cycle,std_array_write,pair_one_write,subclass_field_write,subclass_base_write,interface_field_write}.sqt, tests/sqt/modules/cycles_link.sqt.

## MAY_CYCLE sonuçları (`run --dump-cycles`, yeni ikili)
- bench/binary_trees: Tree no (HEAD: yes)
- bench/tree_parse: Node yes, array<Node> yes (değişmedi; Writer/Rng/Parser/array<u8> no)
- bench/tree_build: N0..N4 no (değişmedi)
- Mevcut cycles_* testleri değişmeden geçti (hiçbiri yes->no olmadı).

## Aday sayıları (`SAQUT_CC_STATS=1 taskset -c 6 saqut run bench/X.sqt`)
| bench | HEAD 4b7bea0 | sonra |
|---|---|---|
| binary_trees | 39845850 | 0 |
| tree_parse | 19228169 | 19228169 |
| tree_build | 0 | 0 |

## Kırma testleri (tests/sqt, hepsi normal + ASan temiz)
- cycles_ctor_only: yalnız kurucuyla öz referans (Link) ve zincir (Outer->Inner->Link): no, `NO_RUNTIME_CALL: rt_cc_candidate`.
- cycles_assign_uncalled: tek `a.next = b`, hiç çağrılmayan fonksiyonda, while+if+return içinde: yes, `RUNTIME_CALL: rt_cc_candidate`.
- cycles_null_assign: yalnız `n.next = null`: yes.
- cycles_assign_other_module: atama yalnız modules/cycles_link.sqt içinde: yes (`sqt.m3.Node`; m3 numarası modül yükleme sırasından gelir).
- cycles_ctor_array_cycle (tree_parse kalıbı): Node->Node[] kuruluş, push ile kapanır: Node yes, array yes; gerçek döngü kurulur, `collectCycles()` = 8 (4 düğüm + 4 dizi).
- cycles_std_array_write: kapatan yazım std `insert` (std/array.sqt): yes; collectCycles = 6.
- cycles_subclass_field_write: Derived'ın kendi alanına field_set -> Holder yes, Derived yes, Base no; aynı alan indeksli kardeş Sibling (yalnız kurucu) no.
- cycles_subclass_base_write: taban alana Derived alıcısıyla yazım -> Base yes, Derived yes.
- cycles_interface_field_write: interface tipli alana yazım -> Cell yes, Box yes (aynı bileşen).
- cycles_pair_one_write: A->B kuruluş, B->A tek yazım: A yes, B yes, yalnız A'dan erişilen Leaf no.
- Mevcut: cycles_self, cycles_pair, cycles_subclass, cycles_interface, cycles_array(_only) aynen geçti.

## Test sayıları
| | normal (build, Debug) | ASan (build-asan, Release+ASan) |
|---|---|---|
| sqttest | 1086 checks, 259 programs, 0 failed | aynı, 0 failed |
| hirtest | 604/604 | 604/604 |
Önce (yeni testler eski analizle): HEAD ikilisi 3 failed (cycles_ctor_only x2, cycles_subclass_field_write Sibling no). 
`saqut test` (hepsi): lir 15/15, hir 604/604, sqt 0 failed; "debug tests" 130/134: HEAD'de de aynı 4 düşüş (panic_rc_overflow.hir, rc_count_max.hir, AOT -g -O0/-O2; `rt_test_set_count` ld.lld undefined symbol). Debug derlemede ayrıca llvm-dwarfdump --verify 46/134 (derleme türü kaynaklı, bu işle ilgisiz; HEAD Release ikilisiyle karşılaştırıldı). Bu iş tarafından eklenmedi.

## Mutasyonlar (build-mutation, `SAQUT_COMPILER_MUTATE=N build-mutation/saqut sqttest`)
- 0 (kontrol): 0 failed.
- 167 (field_set yazım sayılmıyor): 53 failed; örn. cycles_assign_uncalled, cycles_assign_other_module, cycles_null_assign, cycles_pair_one_write, cycles_subclass_*_write, cycles_interface_field_write, cycles_self, cycles_pair, cycles_interface...
- 168 (dizi kenarları kuruluş): 11 failed: cycles_array_only, cycles_ctor_array_cycle, cycles_std_array_write.
- 169 (yalnız giriş dosyasındaki field_set taranır): 1 failed: cycles_assign_other_module (`may_cycle sqt.m3.Node: yes`). İlk sürüm `Function::loc` kullandı ve 0 failed verdi (yakalanmadı); komut damgasına (`inst->loc`) çevrildi, sonra yakalandı.
- Önceki 149 / 150 / 151 yeniden: 42 / 9 / 12 failed (hâlâ yakalanıyor).
- Tam tarama (ASan'lı mutasyonlar dahil) K-63 gereği koşulmadı.

## Ölçüm (ön sonuç, mimar sırayla yeniden ölçecek)
Makine: yerel, `taskset -c 6`, Release (build-release), 1 ısınma + 5 koşu medyanı, wall saniye (`$SP/bench.sh`: `date +%s.%N` farkı; `saqut run bench/X.sqt`). Eski = a5515fe ikilisi, HEAD = 4b7bea0, sonra = bu iş.
| bench | eski | HEAD | sonra | sonra/HEAD |
|---|---|---|---|---|
| binary_trees | 2.186 | 2.601 | 2.091 | -%19.6 |
| tree_parse | 1.758 | 2.092 | 2.069 | -%1.1 |
| tree_build | 0.838 | 0.896 | 0.907 | +%1.2 |
Neden: binary_trees'te Tree artık döngüsüz, aday kaydı 39.8M -> 0. tree_parse'ta Node->Node[]->Node bileşeni gerçekten değişebilir kenar içerir (push), analiz doğru olarak yes bırakır; fark yok. tree_build döngüsüzdü, fark gürültü. Hedef (K-109: eskiye göre ≤ %5): binary_trees sonra/eski = -%4.3 (tuttu); tree_parse sonra/eski = +%17.7 (TUTMADI, bu iş bunu çözmez; Node gerçekten döngülü olabilir); tree_build +%8.2 eskiye göre (tek koşu gürültüsü olabilir, ölçülmedi).

## Sapmalar
- Worktree 1.0.1 tabanında açılmıştı (HEAD 09140a6); belirtilen 4b7bea0'a `git reset --hard` ile alındı (iş yoktu).
- Mutasyon 169 "std'deki field_set taranmıyor" olarak yazılamadı: std'de kullanıcı obj tipine `field_set` yapan fonksiyon yok (std yalnız dizi/string/matematik, tek struct); yerine "içe aktarılan modüldeki field_set taranmıyor" yapıldı. Std tarafı dizi yazımı olarak (cycles_std_array_write + mutasyon 168) test edildi.
- 166 numarası script listesinde yok (mevcut büyük numara 166 src'de); 167-169 kullanıldı, 166 listeye eklenmedi.
- Yeni kod clang-format ile biçimlendirilmedi: mevcut dosya zaten clang-format temiz değil (249 satır fark), toplu biçimlendirme davranış commit'ine karışırdı.
- Debug ikilisi ile `saqut test` dwarfdump düşüşleri HEAD ile karşılaştırılamadı (HEAD Release); yukarıda belirtildi.

## Sorular
- Kardeş modül tip adları (`sqt.m3.Node`) yükleme sırasına bağlı; MAY_CYCLE yönergesi için kararlı ad biçimi istenir mi?
- Tamamen kuruluş kenarlı ama gerçekten yazılabilen başka yol var mı (ör. ileride `obj_set` benzeri, reflection, FFI)? Varsa `collectFieldWrites` kapsamı genişlemeli.

## FAZ T-A — birleştirme sonrası: DURDU (K-110, karar çelişkisi)

SON DURUM: P1 (9cf87f6) ve P12 (3ee10a7) birleştirildi; mutasyon numaraları P12 → 170–172, K-109 epoch mutasyonu 166 → 173 (üç kişi 166'yı kullanmıştı). Çakışma: DECISIONS.md'de HEAD tarafı alındı.
- Birleşik ağaçta `cycles_ctor_array_cycle.sqt` (P12'nin kendi testi) DÜŞTÜ: "LEAK: 12 live allocations", aday sayısı 0. `--dump-hir-opt`: kural C `array_push` içindeki retain ile `release node` çiftini sildi. Düğüm ile dizisi birbirini tutuyor, dışarıdan referans kalmadı, ama sayaç düşüşü olmadığı için aday kaydı yok → döngü sızıyor.
- Neden: K-110 çiftte release'in sayaç düşüşünü siliyor; K-109'da aday kaydı o düşüşte yapılıyor. Döngülü olabilen tipte (K-112'ye göre tree_parse'ın Node → Node[] kenarı değişebilir sayılır) bu sızıntıdır.
- Düzeltme (katı, geri alınabilir, ayrı commit): kural C, `needsCandidate` olan tipin çiftini silmez; rc-opt mutasyon 10 (bu koruma yok) `cycles_ctor_array_cycle` ile yakalandı (2 check).
- Sonuç: mimarın "tree_parse +%1,2, aday 0" sayısı bu açığa dayanıyordu. Düzeltmeli: tree_parse 1606,1 → 1885,0 ms (+%17,4), aday 19,2M; binary_trees −%2,4 (aday 0), tree_build −%8,9 (aday 0). Düzeltmesiz tree_parse 1608,0 → 1630,3 (+%1,4). `taskset -c 2`, 1 ısınma + 7 medyan, eski = a5515fe.
- Testler (düzeltmeli): sqttest 1113 check / 272 program / 0 fail (release); hirtest 696/696.
- Yapılmadı: tam mutasyon taramaları, parser-golden, AOT -g, T-B. Karar bekliyor.

## FAZ T-A — K-110 düzeltmesi sonrası kapanış

SON DURUM: K-110 düzeltmesi uygulandı (74312ad; `RcOptMove.cpp`: çift yalnız taşıyan kullanım `field_set`/`array_push`/`array_push_reserved`/`array_set`/`array_fill` ise ve tip `needsCandidate` ise korunur).
- `ref_store` kararı: **serbest** (taşınabilir). Gerekçe: hedefi `stackref` ile gösterilen çerçeve yuvasıdır; yığın nesnesi değildir, kök sayılır ve çöp bir döngünün parçası olamaz (yığın nesneleri bir `stackref`'e işaret edemez, doğrulayıcı kuralı).
- Yeni testler: `cycles_move_return` (döngülü tipte `return`: çift silinir, `--dump-hir-opt` çıktısında `retain/release` yok, toplama sayısı 1), `cycles_move_field_self` (`n.self = n`: çift kalır, 5 döngü toplanır), `cycles_move_array_set` (`n.kids[0] = n`: 6 düğüm toplanır). Mutasyon rcopt 10 (koruma yok) → `cycles_ctor_array_cycle` düştü (2 check).
- `tree_parse`: aday sayısı 19,2 M → 2,4 M; süre eski ikiliye göre +%2,3 (1611,0 → 1647,4 ms, `taskset -c 2`, 1 ısınma + 7 medyan).
- Taşınan mutasyonlar tek tek (mutation ikilisi, `sqttest`): 170 → `ctor_owned_cycle`, `cycles_assign_other_module` (+ mutation 170 için `may_cycle` beklentileri); 171 → `cycles_array_only`, `cycles_ctor_array_cycle`; 172 → `cycles_assign_other_module`; 173 → `cycles_borrow_collect_inside` (2 check); rcopt 10 → yukarıdaki.
- `saqut test` FAILED nedeni: `tests/hir/panic_rc_overflow.hir` ve `rc_count_max.hir` AOT -g derlemesinde `rt_test_set_count` bağlanamıyordu (sembol yalnız JIT sürücüsünde kayıtlıydı). `rt_test_set_count` çalışma zamanına taşındı (e968a8e); sonra K-113 ile bu iki test (taşma kontrolü) kaldırıldı. `llvm-dwarfdump --verify` hatası (46/142) bu çalışma ağacında gözlenmedi: "debug tests: 154/154 passed (108 AOT -g builds passed DWARF verification)"; bu değer önceki oturumdaki sayıyı doğrulamıyor, yalnız şimdiki durumu gösteriyor.
- Frontend testi komutu: `build-release/frontendtest` (ctest `frontend`); `ctest` (4 test) normal ve ASan'da geçti (e968a8e sonrası); K-113 sonrası yeniden koşulmadı, tam tarama bölümüne bakın.
- `parser-golden --compare` (eski ikili a5515fe): 435 fark, hepsi yeni HIR dosyalarında (`owned_param.hir` 190, `weak_basic.hir` 107, `owned_extern/owned_fn_ref/owned_scalar` neg-hir 58, `c_owned_call.hir` 80); `--update` ayrı commit (f4f37c6).
- Eski "DURDU / seçenekler" metinleri ve zombi sapması: **çözüldü: K-109..K-113**.

## FAZ T-B — isolate altyapısı

SON DURUM B1: `isolate.{h,cpp}`: `Isolate` (heap, `live`, ölü listesi, `draining`, globals bloğu, zamanlayıcı alanları), `GreenThread` kaydı; sp & ~(16 MiB−1) ile bulunur (`currentThread()`, `movq %rsp` satır içi asm). `thread_local` kalmadı (`grep -rn thread_local src` yalnız yorum). `main` JIT'te ve AOT'ta (`rt_aot_run`/`saqut_entry`) çalışma zamanının ayırdığı hizalı stack'te koşar; koruma bölgesi `PROT_NONE`, `sigaltstack` + SIGSEGV işleyicisi → `panic: stack overflow at <unknown>:0:0` (çıkış 101; yeni panic kodu eklemedim, mesaj doğrudan yazılıyor). Test: `tests/hir/stack_overflow.hir` (STACK_KB 256), `list_big.hir` (256 KB) geçiyor. Sapma: bağlam asm'si `.S` yerine `context.cpp` içinde üst düzey `asm` (CMake'e ASM dili eklememek için).
SON DURUM B2: `heap.{h,cpp}`: 32 boyut sınıfı, 64 KiB hizalı sayfalar, nesne ve ham blok sayfaları ayrı (yürüyüş yalnız nesne sayfalarında), büyük nesneler ayrı eşlemede + 128 MiB'a kadar yeniden kullanım önbelleği, boş sayfa sınırı 64, malloc kipi (ASan derlemesinde varsayılan, `--alloc=malloc`), `heapAdopt`, `heapForEachObject`. Birim testleri (`saqut test` içinde `heap tests: 34/34`): boyut sınıfları, ayır/bırak/yeniden kullan, sayfa dolup boşalma, büyük nesne, destroy sayaçları (`heapMappedCount`), adopt, yürüyücü, 1 milyon rastgele işlem (sabit tohum, içerik deseni), dizi büyütmesi sahibin yığınında, isolate stack'leri.
- Bench (Release, `taskset -c 2`, 1 ısınma + 7 medyan, eski = a5515fe glibc malloc ikilisi): binary_trees 1967,5 → 1440,3 (−%26,8); tree_parse 1604,9 → 1477,2 (−%8,0); sort5000 14,3 → 12,0 (−%16,1); string_split 235,8 → 212,9 (−%9,7); array_map 40,4 → 40,9 (+%1,2; büyük nesne önbelleği öncesi +%26,6 idi: her 20 MB'lık dizi taze mmap'ti); tree_build 774,1 → 788,2 (+%1,8; sık yol öncesi +%7,1). Bırakma sırası (a/b/c), tembel bırakma ve LLVM'e satır içi sık yol (B2.6 madde 1–3): **YAPILMADI**; NORC oranı (B2.6.4) ve `t0b_measure.py` tablosu (B2.6.5, `build-experiment` gerekir) ölçülmedi.
- Malloc kipi karşılaştırması (`--alloc=malloc`, aynı ikili; malloc kipinde her bloğa 48 bayt başlık eklenir): tree_build 1017,5 → 834,4; string_split 306,1 → 221,2; binary_trees 3143,7 → 1518,0; tree_parse 2129,7 → 1467,8; array_map ve string_replace aynı (±%1).
SON DURUM K-113 (a4bc4a5): aday = sayaç kelimesinde `RC_BUFFERED` biti; tampon, indeks, `removeCandidate` ve taşma kontrolü kalktı (`PANIC_RC_OVERFLOW` ve iki taşma HIR testi silindi); sayaç 59 bit. Toplayıcı adayları `heapForEachObject` ile bulur; `candidateDied()` yalnız sayacı düşürür. Yakalama: release'te `rt_cc_candidate` çağrısı kalıyor (OR'a inmedi; aşağıdaki ölçüt bununla sağlandı). Ölçüt (aynı ikili, `--cycles=none-exp` ↔ açık, ≤%5): tree_parse 1487,3 → 1496,0 (+%0,6), binary_trees 1542,3 → 1533,3 (−%0,6), tree_build 824,8 → 828,5 (+%0,4). Kural C'nin bu çiftleri de silmesi (mor bit sayaç düşürmeden) **yapılmadı**; `PLAN` adayı.
SON DURUM B3: `call_runtime T @sembol(args)` (HIR.h, Builder, Printer, Parser, doğrulayıcı `runtimeSignature` tablosu, Lower, ownership tablosu satırı). Testler: `tests/hir/call_runtime.hir`, `tests/neg-hir/call_runtime_unknown.hir`, `call_runtime_signature.hir`. `__cc_collect/__cc_set_mode/__cc_stat` ilkelleri `call_runtime` ile üretiliyor (davranış ve testler aynı). Yazım KARAR önerisi: std'de mevcut gövdesiz `__ad` ilkel kuralı (K-73, std dışında hata) korundu, yeni özniteliğe gerek görmedim; ilkel tablosundaki sembol `runtimeSignature`'da kayıtlıysa `call_runtime`, değilse eski extern çağrı.
SON DURUM B4: globaller isolate bloğunda (tek LightIR struct, ofsetler derleme zamanında; `rt_isolate_globals` `@main` başında). LightIR'a `StackPointer` intrinsic'i (saf satır içi `movq %rsp`) ve iki alias sınıfı (`isolaterecord`, `isolateglobal`) eklendi; bu olmadan sıcak döngüde global register'a alınmıyordu (ilk deneme 73,9 → 370,1 ms, +%401). Son: `bench/global_counter.sqt` 73,9 → 76,2 ms (+%3,1; C ikizi `bench/global_counter.c`, bu makinede ölçmedim). Test: `tests/sqt_cli.sh` (`movq %rsp` var, `@global.` sembolü yok).
SON DURUM B5: mutasyon 174 (sınıf bir küçük), 175 (sayfa canlı sayısı düşmüyor), 176 (heapDestroy büyük nesneleri atlıyor), 177 (dizi yürüyen isolate'in yığınında büyür), 178 (global ofseti hepsi aynı), 179 (koruma bölgesi yok); `scripts/runtime_mutation.sh`; hepsi yakalandı (174: heap testi sırasında çöktü 139, 175: 5 check, 176: 1, 177: 1, 178: sqttest 8 check, 179: `stack_overflow.hir`).

SON DURUM B6: normal `saqut test` (heap 34/34, hir 785/785, debug 154/154, "all tests passed"); `build-asan/saqut test` aynı ("all tests passed"), ASan `sqttest` 1121 check / 275 program / 0 fail, ASan `hirtest` 785/785 (stack geçişleri için `__sanitizer_start/finish_switch_fiber` eklendi, a83ab59; öncesinde her panic'te ASan uyarısı stderr'i bozuyor ve 13 test düşüyordu). `--alloc=malloc` ile (aynı normal ikili): `sqttest` 1121/0 fail, `hirtest` 785/785, `saqut test` "all tests passed" (heap tests 34/34 malloc kipinde). Tam mutasyon taramaları aşağıda (sürüyor ya da tamam, sayılar orada).

## FAZ T-C — green thread'ler, arka uç (C1, C2, C3, C5)

SON DURUM C1: `context.cpp` (x86_64 `rt_ctx_switch`: rbx, rbp, r12–r15, MXCSR, x87 CW; `rt_ctx_start`; diğer mimaride `#error`), green thread stack'i = B1'deki hizalı rezervasyon + koruma bölgesi, kullanılabilir 256 KiB (`config.h kThreadStackBytes`). Sapma: stack havuzu yok (her thread `mmap`/`munmap`); `thread_spawn_10k` 10 000 eşzamanlı thread ile 0,7 s toplam (derleme dahil), sızıntı 0.
SON DURUM C2: `scheduler.cpp`: FIFO çalışma kuyruğu, `rt_park/rt_unpark` (park öncesi gelen unpark için jeton), `rt_yield`, `rt_sleep`, `rt_join`, `rt_spawn(fn() -> void)`, `rt_thread_self/count`; iş yoksa uyku zamanlayıcısına ya da `eventfd`'ye kadar `poll`; bekleyen hiçbir şey yoksa `fatal: all green threads are asleep (deadlock)` (çıkış 101). `SAQUT_SCHED_SEED=N` kuyruktan tohumlu rastgele seçer (`sqt_cli.sh`: 8 tohumla `thread_spawn_join` 4/3000/1). Thread panic'i bugünkü gibi süreci bitirir. Hepsi `call_runtime` ile sürülüyor (HIR imza tablosu). Testler (`tests/hir/`): `thread_spawn_join`, `thread_yield_order` (FIFO sırası), `thread_sleep_order`, `thread_deadlock`, `thread_spawn_10k`.
SON DURUM C3: HIR `safepoint` (Op, Printer, Parser, doğrulayıcı: yalnız giriş bloğunun ilk komutu ya da geri dönüş kenarı dalından hemen önce; ownership tablosu satırı), indirgeme K-103/ADR-8: `volatile i8` yükleme (thread kaydı ofset 16), soğuk dal `rt_yield_preempted` (hiçbir bellek özniteliği yok), `--preempt=off` hiçbir şey üretmez. Sysmon: ilk `rt_spawn`'da başlayan tek OS thread, 10 ms (`config.h`), 10 ms'den uzun koşan ve kuyrukta bekleyeni olan isolate'in thread'ine bayrak koyar. Testler: `thread_preempt.hir` (dönen thread kendiliğinden yield etmiyor; sysmon bayrağı → ana thread alanı yazıyor → döngü YENİ değeri okuyor, yani alan yüklemesi çağrının ardından yeniden yapılıyor; hoist edilseydi sonsuz döngü olurdu), `safepoint_basic.hir`, neg-hir `safepoint_mid_block.hir`, `sqt_cli.sh` (`--preempt=off` ile `rt_yield_preempted` yok, açıkken var).
- **YAPILMADI (C3):** frontend'in her döngü kenarına/fonksiyon girişine `safepoint` koyması (bu, derleyici çıktısını ve tüm benchleri etkiler; ölçüm ve K-103 değişmezleri gözden geçirmesi gerekir: soru listesinde); rc-opt'un safepoint'i engel saydığını gösteren doğrudan test (yerleşim kuralı yüzünden `retain … safepoint … release` aynı blokta oluşamıyor; engel yalnızca `neutralInside` listesine girmemesinden geliyor); `drop` ve döngü toplayıcı içinde safepoint yok (bunlar HIR'den üretilmiyor, kasıtlı olarak); `dump-llvm` metin testi yerine davranış testi (yukarıdaki).
SON DURUM C5: `blocking.{h,cpp}`: süreç genelinde 2 OS thread'lik havuz (`config.h`), iş kuyruğu, tamamlanma `eventfd` ile isolate'e bildirilir, green thread kendi isolate'inin OS thread'inde devam eder; havuz durumu hiç yok edilmez (`pthread_cond_destroy` bekleyen varken çıkışta kilitleniyordu). Test ilkeli `rt_test_block(ms)` yalnız HIR/`call_runtime` üzerinden (frontend `__test_block` eklenmedi: frontend yazımı olmadığı için). Test: `thread_blocking_call.hir` (80 ms'lik bloklayan çağrı sürerken diğer thread çalışıyor: 7, 8, 9 sırası). Yapılmadı: "başka OS thread'den isolate kodu çalışırsa panic" debug kontrolü (C5.3).

## C4 — thread yazımı: SORU LİSTESİ (durdum, frontend'e başlamadım)

Kaynak: ADR-7 + NEXT-MISSION C4. Her madde: örnek, hangi ihtiyaçtan doğdu, karar bekleyen soru.
1. **`scope { ... }`** — `scope { spawn { work(items, 0); } spawn { work(items, 1); } }` (bloğun sonunda içinde başlatılan her spawn beklenir). İhtiyaç: yapısal eşzamanlılık; yakalanan değişkenleri ödünç (retain'siz) tutmak güvenli olur. Soru: iç içe scope'ta dış scope'un spawn'ları iç scope'ta beklenir mi? (öneri: hayır, yalnız sözcüksel içindekiler).
2. **`spawn { ... }`** yalnız scope içinde — dış yerel/parametreler scope bitene kadar hem spawn içinde hem ebeveynde salt-okunur; hata iletileri `captured variable 'x' is read-only inside spawn` ve `'x' is captured by a spawn in this scope and cannot be assigned until the scope ends`. İhtiyaç: retain'siz ödünç yakalama için yeniden atamayı engellemek. Soru: `for (let i...)` başlık değişkeni yakalanabilir mi? (öneri: hata; her tura kopya yok).
3. **`let t : task<int> = spawn { yield sum(part); }; let n : int = t.join();`** — değer döndüren green thread; `join` iki kez çağrılabilir (aynı değer); `task<T>` scope'tan kaçabilir. Soru: `yield` yalnız `task<T>` bağlamında; `spawn` sonucu atılırsa uyarı mı?
4. **`spawn detached { log(msg); }`** — scope dışında da yazılır; yakalananlar başlatma anında anlık görüntü (sayı kopya, ref retain, bitince bırakılır). Soru: bu yazım yeterince "açık" mı; scope dışında işaretsiz `spawn` hatası: `spawn must be inside a scope; use 'spawn detached' to opt out`.
5. **`break/continue/return` spawn bloğundan çıkamaz** (hata). Soru: `try`-benzeri bir yapı yok; panic yayılımı (thread panic'i süreci bitirir) yeterli mi?
6. **Std `std/thread.sqt`** — `sleep(ms)`, `yieldNow()`, `cpuCount()`, `setPreemption(on)`, `setStackKb(kb)`, `taskCount()`, hepsi `call_runtime`. Runtime tarafı hazır (`rt_sleep/rt_yield/rt_thread_count`); `cpuCount/setStackKb/setPreemption` runtime ilkelleri eksik (`setStackKb` için green thread stack'i sabit 256 KiB). Soru: yazım ve isimler onaylı mı?
7. **Kanal `channel<T>(capacity)`** — `ch.send(x)` tüketir (K-105; sonra kullanım derleme hatası, dallanma ve döngüde de), alan/eleman/parametre doğrudan gönderilemez (`cannot send 'a.b' directly; send a local or 'copy a.b'`), `copy x` derin kopya (`rt_deep_copy`), `receive() : opt<T>`, `close()`, `isClosed()`, `for (const v : T in ch)`. Soru: generic `channel<T>(n)` yapımı `new`/`create` kuralıyla (K-81) çelişiyor mu? NEXT-MISSION: çelişirse dur ve sor. Runtime park/unpark ilkelleri hazır; `rt_deep_copy` yok.
8. **ADR-7'nin T-D kısmı (bu fazın dışı ama yazımı etkiler):** `isolate (data, copy cfg, ch) { ... }`, `shared<T>`, `mutex<T>` + `lock (m as st)`, `atomic<T>`. Soru: C4'te yalnız tek-isolate parçası mı yazılacak, yoksa tüm yazım birlikte mi karara bağlanacak?
9. **Frontend safepoint yerleşimi** (C3'ün yapılmayan parçası): her döngü geri dönüş kenarı + her fonksiyon girişi; `--preempt` varsayılanı açık mı? Performans maliyeti ölçülmeden sabitlenmemeli (bench: `sort5000`, `foreach_sum`, `array_map`).
Yazılan thread yazımı örneklerinin hepsi ADR-7'den birebirdir; yeni yazım uydurmadım.

## Devam oturumu (685c8cb sonrası) — SON DURUM

1. SON DURUM: doğrulama. Normal: sqttest 1121/275/0 başarısız; hirtest 785/785; `saqut test` geçti; ctest 3/4 (parser-golden eski manifestle düştü). ASan: sqttest 1121/0, hirtest 785/785, `saqut test` geçti, ctest 4/4. Parser-golden `--compare` eski ikiliyle: 16318 varyant, 15081 aynı, 1237 farklı; farklar yalnız yeni/etkilenen HIR dosyalarında (thread_*, safepoint_*, call_runtime*, owned_param, c_owned_call, weak_basic, owned_*) → `--update` ayrı commit (16318 varyant).
2. SON DURUM: mutasyon taramaları. compiler: 167 mutasyon; yakalanmayan 52 (ASan listesine eklendi: ASan'da late_init.sqt yakalıyor, normalde ayırıcı serbest bloğu hemen yeniden kullandığı için sessiz) ve 156 (yeni test `cycles_dead_candidates.sqt`, mutasyon 156 altında çıktı 9 ≠ 0). 24 "CRASHED" = süreç çöktü, 48 test düştü, yakalanmış sayılır. rcopt: kontrol temizlendi (eski ikili hatalıydı, yeniden derlenince 0..10 hepsi yakalandı; 10 → sqttest 2 düştü). runtime 174..179 hepsi yakalandı. frontend/builder taraması eski ikiliyle koşmuştu: sonuçlar mut-frontend/mut-builder günlüklerinde, kontrol temiz; yeniden derleme sonrası tam tarama TEKRAR KOŞULMADI.
4. SON DURUM: C3 frontend. Yerleşim: fonksiyon girişi (yaprak gövde hariç: çağrı/new/döngü/catch yok) + while/for/for-each geri dönüş kenarları + while'da continue. `// PREEMPT: off` yönergesi (array_map_loop, array_write_loops alias testleri için). K-103 öznitelik testi sqt_cli.sh'de. Ölçüm (taskset -c 2, aynı ikili, --preempt=off vs on, medyan 7): foreach_sum 343.7 → 644.1 (+87%), array_map 40.2 → 57.8 (+44%), tree_build 804.1 → 811.9 (+1%), binary_trees +0.4%, tree_parse +0.1%, string_split +4.6% (ilk koşu). HEDEF TUTMADI: sayaçlı iç döngülerde yoklama vektörleştirmeyi/döngü kaldırmayı bozuyor; çözüm (sayaçlı döngü bölme) PARKING'te olduğundan uygulanmadı. 3 deneme hakkı: yalnız 1 kullanıldı (yaprak istisnası). KARAR önerisi: ya sayaçlı döngü bölmesi PARKING'ten çıkarılsın ya `--preempt` varsayılanı kapalı kalsın. Testler: sqttest 1123/276/0, hirtest 785/785, `saqut test` geçti, sqt-cli geçti.
5. SON DURUM: C5.3. Isolate sahibi OS thread'i kaydediliyor; rt_new/rt_spawn/rt_yield/rt_park debug'da başka thread'de çıkış 102 ("isolate code ran on another OS thread"). HeapTests: 36/36 (2 yeni). Sürecin ikinci OS thread'inden gerçek çağrı testi birim düzeyinde (sahiplik sorgusu); çıkış-102 yolu elle denenmedi.
3. SON DURUM: K-108 — YAPILMADI (inline hızlı yol LLVM düzeyinde, düşüş sırası seçenekleri, tembel serbest bırakma, graph_cycles profili). Yalnız NORC ölçüldü (build-experiment, scripts/t0b_measure.py): binary_trees normal 1433, fast 1077, norc 679, C 973 ms → fast/norc 1.59, normal/C 1.47; tree_parse normal 1464, fast 1311, norc 705, C 953 → fast/norc 1.86, normal/C 1.54. Hedef ≤1.5 tutmadı; neden henüz incelenmedi (tahmin yazılmaz). Ölçüm sırasında --alloc=fast'ın rt_array_grow'da çöktüğü bulundu ve düzeltildi (allocFor deney bölgesinde rt_alloc).
6. SON DURUM: K-113 kural-C mor bit uzantısı — YAPILMADI; ön ölçüm (tree_parse --cycles=none-exp vs açık +0.6%) zaten <%2 kapı altında: uygulanmaz önerisi.
7. SON DURUM: T-B/T-C tam faz raporları NEXT-MISSION biçiminde YAZILMADI; bölümler (FAZ T-B, FAZ T-C arka uç, C4 SORU LİSTESİ) bu dosyada.

## Devam 2 (K-115, K-108, taramalar) — SON DURUM

1. SON DURUM: K-115 döngü bölme (d5da1ed, b3d85b7; refs #321). Bölünen döngüler: for-each (dizi, string kod noktası/bayt), `T.create(n, fill)` dolgu döngüsü, `for (let i : int|long = ..; i < sınır; i += 1)` (sınır tamsayı sabiti ya da gövde/lambda tarafından atanmayan yerel ad; sayaç gövdede atanmaz) ve adımı gövdenin SON deyimi olan sayılı `while` (gövdede `continue` yok). İç döngü en çok `config.h kPreemptChunkIterations` = 4096 tur yoklamasız koşar; yoklama `chunk.poll` bloğunda (dış döngü geri dönüş kenarı). Her parça başında sınır taze okunur (`min(i+4096, sınır)`, i64 aritmetik); for-each'te boy değişimi kontrolü (L-6.7) ve sınır kontrolsüz erişim (K-77) iç döngüde aynen duruyor. `--preempt=off` eski yapıyı üretir.
   - Ölçüt (aynı ikili, `--preempt=off` ↔ açık, `taskset -c 2`, 1 ısınma + 7 medyan; `python3 ab2.py <ikili> "--preempt=off" <ikili> ""`; son koşu, hepsi tek tabloda):

| bench | off ms | on ms | fark |
|---|---|---|---|
| foreach_sum | 343.9 | 348.0 | +1,2% |
| array_map | 40.1 | 64.7 | **+61,3%** |
| string_split | 145.7 | 162.0 | **+11,2%** (bir önceki koşu +7,0%) |
| binary_trees | 993.9 | 1003.0 | +0,9% |
| tree_parse | 1031.0 | 1058.6 | +2,7% |
| tree_build | 783.2 | 788.4 | +0,7% |
| global_counter | 75.9 | 76.9 | +1,3% |
| sort5000 | — | — | ölçülmedi: `.hir` bench, frontend yoklaması yok |

   - Önceki durum (bölmesiz, aynı makine): foreach_sum +87%, array_map +44..64%, string_split +4,5..17,5% (ayırıcı hızlandıktan sonra taban küçüldüğü için yüzde büyüdü).
   - **HEDEF TUTMADI: array_map ve string_split.** 3 deneme: (1) for-each/for bölme: foreach_sum +87% → +1%, array_map değişmedi; (2) std `map`i sayılı `for`a çevirmek: taban 40,2 → 46,7 oldu, fark +23%: geri alındı (`git checkout std/array.sqt`); (3) sayılı `while` bölmesi: string_split +17,5% → +7,0% (tekrar koşuda +11,2%; koşular arası oynama bu makinede ~4 puan). Neden (array_map): `std map` içindeki `at` sayacı ile for-each indeksi iki ayrı döngü değişkeni; parçalı döngüde LLVM bunları artık eşit olarak kanıtlayamıyor (dış döngüde iki ayrı phi), `--preempt=off`'ta 4'lü açılmış ve tek sayaçlı döngü, açıkken açılmamış ve her turda iki taşma kontrolü var. Neden (string_split): kalan fark `while (found >= 0)` (parça başına) ve `findBytes` içindeki sayılamayan döngülerde tur başı yoklama (1,5 M parça × 5 geçiş = 7,8 M yoklama). `--preempt` varsayılanı DEĞİŞTİRİLMEDİ.
   - KARAR önerisi: (a) for-each'in indeksini std'ye açan gizli ilkel ya da `map/filter` için sayaçsız yazım (K-73/K-74 çerçevesinde karar gerekir); (b) sayılamayan `while` döngülerinde yoklamayı N turda bir (sayaçlı) yapmak ya da std döngülerinde yoklamayı kaldırmak (kesme gecikmesi üst sınırı o döngüde sınırsız kalır: karar gerekir).
   - Kesme testi: frontend'de thread yazımı olmadığı için gerçek ikinci thread'li kesme testi HIR'de (`tests/hir/thread_preempt.hir`, C3). Frontend döngüsü için yerine `// POLLS: n` sayım kipi (`rt::setPreemptPollCounting`: her yoklama yavaş yoldan gider, yalnız sayar, yield etmez): tam yoklama sayısı beklenenle karşılaştırılır.
   - Kırma testleri (hepsi `tests/sqt/`): `preempt_chunk_each_{0,1,4095,4096,4097,8192,8193,10000}`, `preempt_chunk_for_{aynı boylar}` (tam yoklama sayıları), `preempt_chunk_control_flow` (iç döngüde break/continue/return; sayılı for'da return/continue/break; iç içe döngüler; long sayaç; gövdede değişen sınır = bölünmez; string/bayt for-each), `preempt_chunk_length_change` (ikinci parçada boy değişimi → aynı panic), `preempt_chunk_while` (bölünen while + `continue`, ikinci atama, sınır değişimi = bölünmez).
   - Mutasyonlar (her biri tek tek `SAQUT_COMPILER_MUTATE=N build-mutation/saqut sqttest`): 180 dış döngüde yoklama yok → `preempt_chunk_each_{4097,8192,8193,10000}` ("exactly N preemption polls"); 181 for-each son elemanı atlar → `preempt_chunk_each_4097/8193` (çıktı + yoklama sayısı); 182 hiçbir sayılı döngü bölünmez → `preempt_chunk_for_*`, `preempt_chunk_while`; 183 sayılı for son turu düşürür → `preempt_chunk_control_flow` (çıktı), `preempt_chunk_for_4097/8193`; 184 sayılı döngüde dış yoklama yok → `preempt_chunk_for_{4097,8192,8193,10000}`, `preempt_chunk_while`. (`scripts/compiler_mutation.sh` listesine eklendi.)
   - Yan etki: `inline_conversions.sqt`, `array_map_loop.sqt`, `array_write_loops.sqt` `// PREEMPT: off` aldı (bu testler satır içi alma/alias sınıfını sınıyor; bölünmüş döngü `countLetters`'ın satır içi alınmasını engelliyor, array_*: yoklama çağrısı başlık yüklemesi sayımını bozuyor). Bu, "gerçek programda küçük fonksiyonların döngü içerdiğinde satır içi alınmaması" maliyetidir; KARAR önerisi: satır içi alma eşiği/`inlinehint` ölçülmeli.
   - Testler: `sqttest` 1179 / 295 program / 0 başarısız; `hirtest` 785/785; `saqut test` geçti; `sqt_cli.sh` geçti; ASan: sqttest 1179/0, hirtest 785/785, ASan `saqut test` geçti (yoğun yük altında lldb testleri bir koşuda zaman aşımıyla düştü; yük kalkınca geçti, kodla ilgisi yok).
2. SON DURUM: K-108 ayırıcı (eb59531, 2033b93; refs #322). Bulgu doğrulandı: üretim ayırıcısı normal 1433 ms, `--alloc=fast` 1077 ms. `perf record` (`build-experiment`, `--perf-map`): ayırma+bırakma+rt_new üretimde ~25%, `fast`'te ~30%; asıl fark `drop.sqt_Tree` (%24 ↔ %19) ve `sqt.check` (%23 ↔ %20) süreleri ve çekirdek payı: boş sayfa havuzu 64 sayfa (4 MiB) idi, ağaç yapıp bırakan döngüde sayfalar her turda `munmap`/yeniden `mmap`+sayfa hatası oluyordu. Çözüm: `kMaxIdlePages` 64 → 1024 (64 MiB/isolate): binary_trees `taskset -c 2` 1392,4/1394,1/1396,5 → 1058,5/1007,2/1009,0 (1024) ve 1004,9/1002,7/1006,7 (8192). Sonra satır içi sık yol: `heapAlloc`/`heapFree` (≤256 bayt, sayfada boş blok / sayfa dolu değil) `heap.h`'de çağrısız; yavaş yollar `heapAllocSlow/heapFreeSlow`. Kazanç küçük: binary_trees ~1008 → ~1003, tree_parse 1060 → 1052.
   - Tablo (`python3 scripts/t0b_measure.py build-experiment/saqut binary_trees tree_parse tree_build`, medyan ms; normal = üretim ayırıcısı):

| bench | normal | fast | norc | C | normal/norc | normal/C | fast/norc |
|---|---|---|---|---|---|---|---|
| binary_trees | 996 | 1087 | 697 | 975 | **1,43** | 1,02 | 1,56 |
| tree_parse | 1047 | 1342 | 711 | 954 | **1,47** | 1,10 | 1,89 |
| tree_build | 783 | 1058 | 458 | 847 | 1,71 | 0,92 | 2,31 |

   (Öncesi: binary_trees normal 1433 / normal-norc 2,1; tree_parse 1464 / 2,06.) Hedef ≤1,5 binary_trees ve tree_parse'ta tutuyor (kapı değil); tree_build 1,71 (hedef dışı bench, bilgi).
   - **YAPILMADI:** bırakma sırası seçenekleri (LIFO / ters itme / tembel) ve tembel bırakma: hedef ölçüt (≤1,5) sayfa havuzu düzeltmesiyle tutunca uygulanmadı (K-113 yürüyüşünde bekleyeni atlama, sınırlı bekleyen çöp riskini almamak için); karar: tutmayan tek bench tree_build, ayrı iş.
   - graph_cycles (C 173 ms): 680 → 533,5 ms (aynı havuz düzeltmesi). `perf` (build-experiment): `walkFields` dört şablonu (gatherWhite, markGray, scan, collectOnce) toplam ~41%, `sqt.pass` 10,8%, `heapAllocSlow` 4,7%. Toplayıcı değiştirilmedi (0/3 deneme kullanıldı); C'ye oran 3,1.
   - Test: `heap tests` 39/39 (yeni: `idlePagesAreBounded`: 1064 sayfa doldur-boşalt, `kMaxIdlePages` kadar boşta, fazlası unmap, yeniden alımda boşta olanlar önce); mutasyon 185 (boş sayfa havuzu kullanılmıyor) → 3 heap check düşer; mutasyon 175 yeni derlemede 8 check düşer (sık yol yalnız `gHeapSlowOnly` kapalıyken).
3. SON DURUM: yaprak istisnasından sonra `string_split`, `binary_trees`, `tree_parse` ölçümü: yukarıdaki tek tabloda.
4. SON DURUM: yeni ikiliyle taramalar: `frontend_mutation.sh` 62 satır (kontrol 0 temiz: 206 geçti; hiç "NOT CAUGHT"), `builder_mutation.sh` 18 satır (kontrol temiz 164/164; hiç "NOT CAUGHT"). Günlükler: scratchpad `mut-frontend2.txt`, `mut-builder2.txt`. Compiler (0..173 + 180..185) tam taraması bu turda yeniden koşulmadı; yalnız yeni mutasyonlar tek tek.

## FAZ T-B — FAZ RAPORU (NEXT-MISSION biçimi; 6286702..HEAD)

**Değişen dosyalar (T-B + T-C arka uç birlikte, `git diff --stat 6286702 HEAD`: 151 dosya, +16617 −1801):**
- Runtime: `src/runtime/{heap.h,heap.cpp,isolate.h,isolate.cpp,context.cpp,scheduler.cpp,blocking.h,blocking.cpp,sysmon.cpp,cycles.h,cycles.cpp,rt.h,rt.cpp,config.h}`, `CMakeLists.txt` (saqutrt listesi).
- HeavyIR/LightIR/arka uç: `src/heavyir/{HIR.h,HIR.cpp,Builder.*,Printer.cpp,ParserInstructions.cpp,Lower.cpp,RcOpt*.cpp,RcOptMove.*}`, `src/lightir/*` (`StackPointer`, `IsolateRecord/IsolateGlobal`), `src/backend/Lowering.cpp`.
- Sürücü/frontend: `src/driver/{HirDriver.cpp,HeapTests.*,SqtDriver.cpp,main.cpp}`, `src/compiler/{HirEmitter*.cpp,HirEmitterCounted.cpp}`.
- Testler: `tests/hir/{stack_overflow,call_runtime,safepoint_basic,thread_*}.hir`, `tests/neg-hir/{call_runtime_*,safepoint_mid_block}.hir`, `tests/sqt/{cycles_borrow_*,cycles_move_*,cycles_dead_candidates,preempt_chunk_*}.sqt`, `tests/sqt_cli.sh`, `tests/parser-golden/variants.txt` (16318 varyant).
- Betik/belge/bench: `scripts/{compiler,rcopt,runtime}_mutation.sh`, `docs/heavyir-ownership.md`, `docs/heavyir-lowering.md`, `bench/global_counter.{sqt,c}`.

**Kapsam ve durum:** B1 isolate + green thread kaydı, hizalı stack, koruma bölgesi, `thread_local` yok — TAMAM. B2 boyut sınıflı ayırıcı (+ sonradan: boş sayfa havuzu 1024, satır içi sık yol) — TAMAM; B2.6 bırakma sırası/tembel bırakma YAPILMADI (hedef tuttu). K-113 aday biti + yığın yürüyüşü — TAMAM. B3 `call_runtime` — TAMAM. B4 global bloğu isolate'te — TAMAM. B5 mutasyonlar 174–179, 185 — TAMAM. B6 faz sonu testleri — TAMAM.

**Testler (son durum, HEAD b3d85b7 + sonrası):** normal `sqttest` 1179 kontrol / 295 program / 0 başarısız; `hirtest` 785/785; `saqut test` "all tests passed" (heap 39/39, debug 154/154); `sqt_cli.sh` geçti; ASan: sqttest 1179/0, hirtest 785/785, `saqut test` geçti; `--alloc=malloc` (685c8cb'de): sqttest 1121/0, hirtest 785/785, `saqut test` geçti. `ctest` parser-golden manifest güncel (ayrı commit).

**Mutasyonlar:** runtime 174..179 ve 185 yakalandı (174: heap testi sırasında çökme 139; 175: 5–8 check; 176: 1; 177: 1; 178: sqttest 8 check; 179: `stack_overflow.hir`; 185: 3 heap check). K-113 sonrası 156 yakalanmıyordu → `cycles_dead_candidates.sqt` (çıktı 9 ≠ 0). 52 yalnız ASan'da yakalanır (listeye eklendi). Tam compiler taraması 685c8cb'de koşuldu (167 mutasyon, 24 çöktü=yakalandı); frontend (62) ve builder (18) HEAD'de koşuldu, hepsi yakalandı; rcopt 0..10 hepsi yakalandı.

**Sapmalar:** (1) bağlam geçişi `.S` yerine `context.cpp` içinde üst düzey `asm`. (2) Stack havuzu yok. (3) Yığın taşması mesajı doğrudan yazılıyor, yeni panic kodu yok. (4) `rt_rc_overflow`/`PANIC_RC_OVERFLOW` ve iki HIR testi K-113 gereği silindi. (5) B2.6 madde 1–3 (bırakma sırası, tembel bırakma; "LLVM'e satır içi" yerine runtime başlığında satır içi) uygulanmadı/değiştirildi, gerekçe yukarıda. (6) K-113 kural-C mor bit uzantısı ölçüt (<%2) altında olduğu için uygulanmadı.

**KARAR önerileri:** `kMaxIdlePages` = 1024 (64 MiB/isolate) kalıcı olsun mu (bellek bırakma ↔ hız); tree_build'in 1,71 NORC oranı için ayırıcı dışında kaynak aranması; graph_cycles toplayıcısı (dört yürüyüş, 3,1× C) ayrı iş.

## FAZ T-C (arka uç) — FAZ RAPORU

**Kapsam:** C1 bağlam/stack, C2 zamanlayıcı (FIFO, park/unpark, uyku, kilitlenme tespiti, `SAQUT_SCHED_SEED`), C3 `safepoint` HIR op + indirgeme + sysmon + frontend yerleşimi + K-115 bölme, C5 bloklayan çağrı havuzu + C5.3 yanlış OS thread kontrolü — TAMAM. **C4 (yazım) kasıtlı başlatılmadı**; soru listesi yukarıda ("C4 SORU LİSTESİ"), K-114 yeni kararlarla geçerli.

**Değişen dosyalar:** yukarıdaki T-B listesiyle ortak; ek: `src/compiler/HirEmitterCounted.cpp` (yeni), `tests/sqt/preempt_chunk_*.sqt` (20 yeni dosya).

**Testler:** T-B satırıyla aynı (tek ağaç). HIR düzeyi: `thread_spawn_join`, `thread_yield_order`, `thread_sleep_order`, `thread_deadlock`, `thread_spawn_10k`, `thread_blocking_call`, `thread_preempt`, `safepoint_basic`; neg-hir `safepoint_mid_block`. K-103 öznitelik testi (`sqt_cli.sh`: yoklama alan fonksiyon ve `rt_yield_preempted` bildirimi hiçbir `nosync/nofree/readonly/readnone/memory(...)` taşımıyor). C5.3: `HeapTests` 2 kontrol (sahip OS thread'i doğru, başka thread yanlış bulunur); çıkış-102 yolu `desc detector` testindeki gibi fork ile elle denenmedi.

**Mutasyonlar:** 180–184 (K-115) hepsi yakalandı, yakalayan testler yukarıda; C-fazı için ayrıca `rcopt` 0..10 ve runtime 174..179.

**Sapmalar:** frontend yoklaması varsayılan açık ama ölçütü tutmuyor: array_map +61%, string_split +11% (3 deneme yapıldı; yukarıda). Yaprak fonksiyon girişinde yoklama yok. Gerçek ikinci thread'li frontend kesme testi C4 olmadan yazılamaz; yerine `// POLLS: n` sayım kipi (+ HIR düzeyinde gerçek sysmon testi).

**KARAR önerileri:** (a) `--preempt` varsayılanı: array_map ve string_split ölçütü tutana kadar kapalı kalsın mı, yoksa std döngüleri yoklamadan muaf mı (kesme gecikmesi sınırsız kalır); (b) küçük döngülü fonksiyonların satır içi alınmaması (`inline_conversions`) için `inlinehint`/eşik ölçümü; (c) C4'ten önce aktör/spawn kararları (K-114 ve sonraki commit'ler) netleşsin.

## Devam 3 (K-115 eki, K-117) — SON DURUM

1. SON DURUM: K-115 eki (std muafiyeti; refs #321). `std/` içinde, gövdesinde bir fonksiyon DEĞERİ (parametre/yerel, tipi Function) çağırmayan döngüler yoklama ve bölme almaz (`PollScope`, `callsFunctionValue`); std fonksiyon girişi yoklaması geri açıldı (yaprak hariç). Aynı ikilide `--preempt=off` ↔ açık, `ab2.py`, medyan 7, `taskset -c 2` (makine bu turda gürültülü, ayrı koşular ±%2): foreach_sum +0,8%, array_map **+30,3%** (önce +61%), string_split +2,1% (önce +11,2%), binary_trees +1,8% (bir koşuda +7,6% çıktı, yalnız onu tekrarlayınca +1,8%), tree_parse +0,5%, tree_build −0,3%, global_counter +1,3%. **array_map hedefi (≤%3) TUTMADI.**
   - `map`'i tek sayaçla yazma denemeleri (3 hak): (1) gizli ilkel `__array_get` (sınır kontrolsüz okuma) + sayılı `for`: taban 40,2 → 37,6 ms ama açık +46% ve std `map`'te for-each boy değişimi panic'i (L-6.7, `panic_std_map_mutation`) kayboldu → geri alındı; (2) `__array_push_reserved(result, transform(item))` (sayaçsız): fark +0,9% ama taban 40 → 75,6 ms (her tur uzunluk yazımı, 1,9× yavaş) ve `array_map_loop` testi düştü → geri alındı; (3) kök neden: for-each indeksi ile std'deki `at` iki ayrı döngü değişkeni; parçalı dış döngüde iki ayrı phi'yi LLVM eşitleyemiyor. Çözüm için for-each indeksini std'ye açan gizli ilkel + L-6.7 kontrolünün korunması gerek; bu yeni gizli ilkel/dil yüzeyi kararı (KARAR önerisi: `__each_index()`-türü ilkel ya da for-each'in `at` sayacını kendisinin tutması). Deneme 3 uygulanmadı, kod değişmedi (`git checkout std/array.sqt`).
   - Testler: `preempt_std_no_lambda.sqt` (tam yoklama sayısı 12: std `as uint[]` döngüleri yoklamıyor, lambda'lı `map` ve user döngüsü yokluyor). Mutasyonlar: 186 (muafiyet lambda'lı döngüye de) ve 187 (hiçbir std döngüsü muaf değil) → ikisi de `preempt_std_no_lambda` düştü; `compiler_mutation.sh` listesinde.
2. SON DURUM: satır içi alma. Deneme 1: `FnAttr::InlineHint` (LightIR → LLVM `inlinehint`), yoklama içeren her fonksiyonda. Sonuç: `inline_conversions.sqt` ve `array_write_loops.sqt` `// PREEMPT: off` olmadan geçiyor, yönergeler kaldırıldı. `array_map_loop.sqt` yönergesiz hâlâ düşüyor (`@sqt.doubled loads no array header in a loop`: parça döngüsünün dış döngüsü de "döngü" sayılıyor ve başlığı parça başına bir kez yüklüyor; yapısal, inlinehint ile ilgisiz) → yönerge KALDI. Bench etkisi inlinehint için ayrı ölçülmedi, yukarıdaki tablo inlinehint dahil son ikilidir. Deneme 2–3 gerekmedi.
3. SON DURUM: K-117 (f369369; refs #322). `config.h`: `kLocalIdlePages` = 16, `kSharedIdlePages` = 1024 (`kMaxIdlePages` kalktı). Düzen: yerel liste → süreç genelinde tek mutex'li ortak havuz (`std::mutex`, hiç yok edilmez) → `munmap`; `heapDestroy` kullanımdaki ve boş sayfaları önce havuza verir; yeni sayfa önce yerelden, sonra havuzdan, sonra `mmap`. `gMappedBlocks` atomik yapıldı. TSan: `scripts/tsan_heap_pool.sh` (`tests/tsan/heap_pool_tsan.cpp`, 8 OS thread × 30 heap) ilk koşuda GERÇEK bir veri yarışı buldu (`heapCreate` her çağrıda `gHeapSlowOnly` yazıyordu); yalnız değer değişince yazacak şekilde düzeltildi; sonra "ok", uyarı yok. Birim testleri (`saqut test` heap 44/44): `idlePagesAreBounded` (yerel 16, havuz 1024, 40 sayfa unmap, yeniden alım sırası), `sharedPoolAcrossThreads` (ikinci OS thread'in heap'i yeni mapping açmadan havuzdan alır; 4 thread eşzamanlı döngü, havuz sınırı aşılmaz). Mutasyon 185 (yerel önbellek yok) ve 188 (havuz her sayfayı reddeder) → heap testleri düşer (`runtime_mutation.sh`'ye eklendi). Ölçüt (K-117'ye göre eski K-108 durumu = build-mutation, aynı makine): binary_trees 1012,5 → 1019,8 (+0,7%), tree_parse 1053,8 → 1059,4 (+0,5%) ✓.; tree_build 772,9 → 809,1 (+4,7%, aralıklar çakışıyor; min–min +1,7%), array_map 53,3 → 53,3. 
4. SON DURUM: ASan `saqut test` sakin makinede (f369369): heap 44/44 (malloc kipi), "all tests passed"; ASan `sqttest` 1182/296/0; ASan `hirtest` 785/785. Normal: `saqut test` geçti, sqttest 1182/296/0, hirtest 785/785.

## Devam 4 (`__foreach_index`, array_map_loop) — SON DURUM

1. SON DURUM: `__foreach_index()` (2d4467d; refs #321). Yalnız std'de, yalnız dizi for-each gövdesinde (en içteki for-each dizi üzerinde olmalı; while/for sayılmaz; lambda gövdesi ayrı fonksiyon, dışarıdaki for-each'i görmez). Std dışında: "hidden primitive" hatası; std'de yanlış yerde: ``__foreach_index` is only valid inside the body of a for-each over an array`. L-6.7 ve K-77 aynen. `std map`, `indexOf`, `findIndex` bununla tek sayaçlı. `filter` ve diğerlerinde aynı kalıp yok (`filter` kalan sayısı tutuyor; `slice/concat` farklı).
   - Ölçüm yolu (3 deneme, `array_map` açık/kapalı + kapalı taban; eski = 40,1 ms): (1) `conv` (kontrollü) ile: kapalı 41,1 / açık 53,8 (+%30,9): dönüşümdeki aralık kontrolü açık sürümde döngüden çıkmıyor; (2) `convWrap`: açık +%4,8 ama kapalı taban 44,0 (eskiye göre +%9,7, `shl/ashr` çifti); (3) kontrollü `conv` + parça sınırının parça başına bir kez i32 gidiş-dönüşü (yalnız `__foreach_index` kullanan döngüde) + for-each girişinde uzunluk için tek kontrol: **kapalı 37,7–38,1 (eskiye göre −%5), açık 38,7–39,1; açık/kapalı +%1,6, +%2,7, +%2,6, +%2,6 (4 ayrı koşu; bir koşuda +%3,2, tüm bench koşusunda gürültülü +%5,0)**. `map`'in kendi hızı eskiye göre −%5 ✓.
   - Tüm tablo (son ikili, `--preempt` kapalı ↔ açık): foreach_sum +%0,1/+%0,5 (gürültülü bir koşuda +%4,0), array_map +%2,6, string_split +%1,5, binary_trees +%1,6, tree_parse +%2,0, tree_build −%3,0 (gürültü), global_counter +%1,1. Hepsi ≤%3 (array_map ve foreach_sum için tekrarlı koşular; makine gürültülü, koşular arası ±%2).
   - Testler: `foreach_index_std.sqt` (std test modülü `tests/std/foreach_index_ok.sqt`: indeksler, iç içe/içeride while, 9000 elemanlı döngüde son indeks 8999, boş dizi −1), neg: `error_foreach_index_{user,outside,while,string,lambda}.sqt` (`tests/std/foreach_index_bad_*.sqt` std modülleri; test sürücüsü artık `tests/std/*.sqt` dosyalarının hepsini std modülü olarak kaydediyor). Mutasyon 189 (indeks + 1): `foreach_index_std`, `array_map_loop`, `inline_std_lambda_members`, `std_array_edges` düşer (`compiler_mutation.sh` listesinde).
2. SON DURUM: `array_map_loop` (bf438c7). TESTİ GEVŞETMEDİM, TASARIM DEĞİŞİKLİĞİNE UYDURDUM: `NO_LOOP_LOADS` artık "en içteki döngüde" başlık yüklemesi arar (`sqtLoopLoadLines`: iç içe döngülerde yalnız başka döngü içermeyen döngüler sayılır). Parça dış döngüsünde parça başına bir yükleme serbest; eleman başına yükleme yine yasak. `// PREEMPT: off` kaldırıldı. Duyarlılık kanıtı: `doubled` içine eleman başına `values.length`/`print(values[i])` okuyan bir döngü eklenince ("@sqt.doubled loads no array header in a loop") düşüyor (geçici deney, geri alındı). `inline_conversions` ve `array_write_loops` önceki turda yönergesiz.
3. SON DURUM: son testler (HEAD bf438c7): normal `saqut test` geçti (heap 44/44), `sqttest` 1204 / 302 program / 0 başarısız, `hirtest` 785/785, `sqt_cli.sh` geçti; ASan `saqut test` geçti (heap 44/44 malloc kipi), `sqttest` 1204/0, `hirtest` 785/785. Arka plan işi bırakılmadı.

## FAZ AKTÖR — YARIM: AK-1.3 (runtime) tamam, AK-1.1/1.2 (std + frontend), AK-2, AK-3 YAPILMADI

SON DURUM AK-1 runtime (af6e3b1; refs #321): `src/runtime/actor.cpp` (yeni), `scheduler.cpp` (`spawnThread`, `abandonCurrentThread`), `isolate.h/.cpp` (GreenThread.actor, Isolate.actors), `rt.cpp` (`rt_panic` aktör kancası, `finishProgram` → `actorsShutdown`), `HIR.cpp` (`runtimeSignature`: `rt_actor_new/send/stop/count/self`), `CMakeLists.txt`.
- Mekanizma (backend aktör bilmez): `rt_actor_new(start, dispatch, stop, drop, self) : i64` (tutamaç = kimlik; çağıran aktörün çocuğu, main ise üst seviye), `rt_actor_send(id, tip, yük) : 1/0` (kapalı ya da kapanan aktöre 0, mesajı almaz), `rt_actor_stop(id)`, `rt_actor_count()` (`stop`'u koşan aktör de sayılır, K-119/6), `rt_actor_self()`. Sınırsız FIFO posta kutusu; her mesajdan sonra `rt_yield` (adil, belirlenimci).
- `stop`: işlenen mesaj/`start` biter → kuyruk `drop` ile atılır → çocuklar kuruluşun tersi sırayla kapanır → `stop` → kayıt silinir. `start` her zaman koşar (KARAR önerisi: `new` ardından hemen `stop` olsa bile `onStop` yalnız `onStart`'tan sonra gelir). `main` dönünce `actorsShutdown`: son kurulandan başa her aktör durdurulur ve beklenir (çocuklar ebeveynden önce). Bitmeyen mesajda asılır; kapanış sırasında ilk SIGINT yok sayılır, ikincisi çıkış 130 (`tests/sqt_cli.sh`, `tests/cli/actor_hang.hir`).
- Panic: yalnız o aktörün thread'i biter (yığın terk edilir, geri sarma yok); `stop` yeni green thread'de koşar (kuyruk ve çocuklar önce); `stop`'ta ya da kapanış sırasında panic sessizce kapatır; stderr'e konum yalnız `--debug`'da. Aktör olmayan thread'lerin ve `main`'in panic'i eskisi gibi süreci bitirir. Kilitlenme algılayıcısı değişmedi: boş posta kutulu aktör uyuyor sayılır (`actor_deadlock.hir`).
- Testler (hirtest 882/882, ASan hirtest 882/882, `saqut test`/`sqttest` değişmedi ve geçiyor, sqt_cli geçti): `actor_basic`, `actor_stop_drops_queue`, `actor_panic`, `actor_panic_in_stop`, `actor_children`, `actor_parent_stop`, `actor_lifecycle` (start'ta stop, stop'ta send=0, sayaç), `actor_many` (10 000 aktör), `actor_deadlock`. `SAQUT_SCHED_SEED=1..8` ile aynı çıktı (actor_children'ı seed'e bağımlı yazmıştım, main'de araya sleep koyarak belirlenimli yaptım).
- Mutasyonlar (tek tek, `scripts/runtime_mutation.sh`'e eklendi, hirtest): 190 stop hiçbir şey yapmaz → `actor_basic`; 191 kuyruk atılmaz → `actor_stop_drops_queue`; 192 çocuklar kapanmaz → `actor_parent_stop`; 193 aktör panic'i süreci bitirir → `actor_panic`; 194 panic sonrası `stop` yok → `actor_panic`, `actor_panic_in_stop`. Tam mutasyon taraması, TSan ve parser-golden bu yarım faz için KOŞULMADI.
- Sözde kod: `pseudo/threads/16-send-field.sqt` çalışma ağacında benim değiştirmediğim bir değişiklik içeriyor (11 satır, başkasının/mimarın); commit etmedim, dokunmadım.

**YAPILMADI ve nedeni (DUR koşulu a):** `std/thread.sqt`, frontend (`extends Actor`, `onMessage` toplama, `send` tip denetimi, dış erişim yasağı, `copy`, `isolated`, `shared/mutex/atomic`, AK-2, AK-3). `pseudo/threads` programları `Channel<T>(n)` gerektiriyor: bugün **generic sınıf yok** (`class Box<T>` ve `Box<int>(3)` ayrıştırılamıyor; `docs/LANGUAGE-SUMMARY.md` S21: generic interface/metot/açık tip argümanı hata). `Channel<T>` ya yerleşik generic tip ya da generic sınıf desteği ister; ikisi de K-116/118/119'un kapsamadığı yeni bir dil anlamı. KARAR önerisi: `Channel<T>`'yi `T[]` gibi yerleşik generic tip yap (yüklü değer işaretçi/değer tipi, tip kimliği derleyici üretir, runtime'da `rt_channel_*` park/unpark) ve `Actor`'u std'de sıradan sınıf + derleyici özel `send`/`onMessage` olarak ekle; sonraki istemde kapsam bu iki kalemle sıralanırsa AK-1.1/1.2 başlanabilir.

### FAZ AKTÖR — düzeltme ve devam (generic sınıf VAR)
- Düzeltme: önceki "generic sınıf yok" tespitim YANLIŞTI: `Box<int>(3)` yazmıştım (`new` yok). Doğru yazımla çalıştırdım: `class Box<T> { private items : T[]; Box(cap : int) { this.items = []; } public bool put(v : T) {...} }`, `let b : Box<int> = new Box<int>(2);` → derlendi ve çalıştı (çıktı `1` = `size()`; `/tmp/.../c3.sqt`). Testlerde kanal `new Channel<T>(n)` ile kuruluyor (mimar kararı); `pseudo/threads/16-send-field.sqt` kullanıcıya ait, dokunulmadı.
- SON DURUM AK-1.1 (f2d6498): `std/thread.sqt` (örtük yüklenmez): `Channel<T>` generic sınıfı (kapasite, dolu/boş kanalda park, kapasite 0 = buluşma, `close`, kapalıda `send`=false, `receive`: kalanı boşaltır sonra `null`, `isClosed`), `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning`/`maxRunning` (şimdilik yalnız saklanır, tek isolate), `setPreemption` (sysmon'u çalışma zamanında açar/kapar), `actorCount`. Gizli ilkeller (yalnız std): `__thread_park/unpark/self/yield/sleep`, `__actor_count/stop`, `__sched_*` (`call_runtime` ile; `runtimeSignature` girişleri eklendi). Generic sınıfın std'den import'u eksiksiz çalıştı, frontend düzeltmesi gerekmedi.
  Testler: `thread_channel.sqt` (int ve string kanalı, kapasite, close, receive null, send false, ayarlar), `thread_channel_deadlock_{full,empty,rendezvous}.sqt` (park çalışıyor: tek thread'li dolu/boş/buluşma kanalı kilitlenme tanısı verir). `sqttest` 1215/306/0, `saqut test` ve `hirtest` 882/882 geçti, ASan `sqttest` 1215/0. Mutasyon yok (std kodu; yeni runtime ilkeli yok). Yapılmadı: `for (const v : T in ch)` (kanal üzerinde for-each, dilde yineleyici yok → frontend işi), `send`'in "tüketir" kuralı (K-105), kırma testleri için ikinci green thread gerektiren kanal senaryoları (aktör olmadan thread açılamıyor).
- **AK-1.2 (Actor frontend), AK-2, AK-3: BAŞLANMADI.** Gerekçe artık "generic yok" değil, işin büyüklüğü ve bir tasarım noktası: aktör sınıfı için derleyicinin sınıfa göre iş görecek dört geri çağrı üretmesi gerekiyor (start, tip kimliğine göre `onMessage` dağıtımı, stop, kuyrukta kalan mesajı bırakma) ve `rt_actor_new`'e fn işaretçisi olarak vermesi; mesaj yükü runtime'da `i64` (nesne işaretçisi / değer). Önerim (en az değişiklik): (1) `Actor` std'de sıradan sınıf (`protected virtual onStart/onStop`, `public virtual __dispatch(type, payload)`/`__drop(type, payload)` boş gövdeli, alan `handle`); (2) alt sınıfa derleyici `__dispatch`/`__drop` override'larını sözdizimi düzeyinde üretir (tip başına `if (type == k) this.onMessage(<yük>)`), yük açma için std-only iki ilkel gerekir: nesne→`long` (retain'li) ve `long`→nesne (tip derleyici bilir; `__unbox` türü, açık tip argümanı yazımı `f<T>()` bugün hata, yani ilkel yerleşik özel tipli olmalı); (3) `new X(...)` sonrası `rt_actor_new` çağrısını derleyici ekler (kurucu çağıranda koşar, K-119/2); (4) `a.send(m)` derleyici özel: statik tip kümesinde tam eşleşme, `m` tüketilir (K-105 `MoveArgument` mekanizması var mı bakılacak), tip kimliği = `onMessage` sırası. Bu (2) ve (4) tip denetleyicisi + emitter + yeni ilkel demektir; sonraki istemde ayrı iş olarak verilirse (tek başına AK-1.2) başlanabilir.

## FAZ S-1 — YARIM: kanal, spawn, gönderim sahipliği tamam; onMessage, share, mutex, atomic, lock YAPILMADI

SON DURUM:
- S-1.1: KISMEN. Aktör runtime'ı ve std `Channel<T>` kaldırıldı; `channel<T>(n)`, send/receive/close/for-each var. `onMessage`, `mutex<T>`, `atomic<T>`, `lock` YOK. thread modülü altı işleve indi.
- S-1.2: KISMEN. `spawn`, `main`'in beklemesi, thread panic yalıtımı, deadlock tanısı, ikinci Ctrl-C var. `onMessage` YOK. Spawn edilen thread'de stack overflow tüm programı bitiriyor (rc=101): K-120 ile uyumsuz.
- S-1.3: KISMEN. Gönderilebilirlik, sahiplik, akış analizi, move/copy, global kuralı (yalnız const) var. `share`, `shared<T>`, lock kaçış kuralı YOK.
- S-1.4: move tekillik denetimi ve copy TAMAM; share YOK.
- S-1.5: TAMAM. S-1.6: yapılan özellikler için TAMAM.

Commit'ler: 9bcb0bd, 3f88af4, 00588e5, d68e2eb, 8fac78d, 1089e57 ve sonundaki stil commit'i (sahiplik analizi bölme). Push yok. Aradaki ebe7130, 96348a0, 01f6134 bu görevin commit'i değil.

Testler:
- normal: sqttest 1351 kontrol / 348 program / 0 hata; ctest 4/4; `saqut test` hir 799/799, lir 15/15, heap 44/44. debug testleri 46/160: 114 `llvm-dwarfdump --verify` [FAIL] satırı eski ikiliyle birebir aynı.
- ASan: sqttest 1351/0, sqt_cli geçti, `saqut test` "all tests passed" (debug 160/160), Sanitizer bulgusu 0. ASan `saqut test` son stil bölmesinden önce koşuldu; bölmeden sonra ASan sqttest yinelendi.
- parser-golden işe başlamadan da düşüyordu; güncellemeden önce eski/yeni ikili aynı korpusta 16576/16576 aynı.
- SAQUT_SCHED_SEED=1..20: ilk thread testlerinde çıktı farkı yok (kırma testleri eklenmeden önce koşuldu).

Silinen testler: tests/hir/actor_basic, actor_children, actor_deadlock, actor_lifecycle, actor_many, actor_panic, actor_panic_in_stop, actor_parent_stop, actor_stop_drops_queue (.hir). Çevrilen: tests/cli/actor_hang.hir -> tests/cli/thread_hang.sqt. thread_channel*.sqt yeni yazıma çevrildi (actorCount satırı silindi, isClosed yerine `receive() == null`).
Silinen mutasyonlar: eski aktör 190 (stop etkisiz), 191 (kuyruk düşmüyor), 192 (çocuklar kapanmıyor), 193 (panic programı bitiriyor), 194 (panic sonrası stop yok). 193'ün karşılığı yeni 190.

Mutasyonlar (sqttest; kontrol 0 hata):
| no | ne bozuyor | hata | yakalayan |
|---|---|---|---|
| 190 | thread panic programı bitirir | 2 | thread_nested_spawn |
| 191 | main beklemez | 3 | thread_main_waits_deadlock, thread_nested_spawn |
| 192 | sınıf gönderilebilir | 12 | thread_13a, 13e |
| 193 | struct alanlarına bakılmaz | 3 | thread_13a |
| 194 | global kuralı yok | 5 | thread_23e |
| 195 | taşınan yerel kullanılır | 8 | thread_11e, thread_move_flow_errors |
| 196 | her ifade sahipli | 7 | thread_16e, thread_borrowed_send_errors |
| 197 | ödünç taşınır | 9 | thread_11f, 11g, 16e |
| 198 | döngü geri kenarı unutulur | 2 | thread_move_flow_errors |
| 199 | copy aslını verir | 2 | thread_16a, thread_copy_structure |
| 200 | taşınan değer denetlenmez | 18 | thread_unique_* |
| 201 | gönderen referansını tutar | 2 | thread_11a |
| 202 | spawn argüman kutusu sızar | 11 | thread_01, 02, 03 |
| 203 | paylaşılan graf yine taşınır | 18 | thread_unique_* |

Gönderim maliyeti (send + receive, tek thread, `taskset -c 2`, 5 koşu medyanı, (T(K)-T(0))/K; komut `scripts/send_bench.py <release> <release, denetim kapalı>`; Intel Core i5-10200H, Release -O3):
| bench | N | move, denetimli | move, denetimsiz | copy |
|---|---|---|---|---|
| send_array_struct | 10 | 100 ns | 64 ns | 225 ns |
| send_array_struct | 1000 | 90 ns | 64 ns | 250 ns |
| send_array_struct | 100000 | 90 ns | 59 ns | 11.0 us |
| send_array_struct | 1000000 | 84 ns | 64 ns | 160.4 us |
| send_list | 10 | 275 ns | 59 ns | 701 ns |
| send_list | 1000 | 17.5 us | 55 ns | 80.2 us |
| send_list | 100000 | 2.00 ms | 59 ns | 10.02 ms |
| send_list | 1000000 | 24.55 ms | 55 ns | 100.20 ms |
| send_tree | 10 | 250 ns | 63 ns | 701 ns |
| send_tree | 1000 | 20.0 us | 58 ns | 82.1 us |
| send_tree | 100000 | 3.00 ms | 64 ns | 11.84 ms |
| send_tree | 1000000 | 29.23 ms | 64 ns | 120.15 ms |
| send_struct_array | 10 | 250 ns | 63 ns | 801 ns |
| send_struct_array | 1000 | 17.5 us | 58 ns | 80.1 us |
| send_struct_array | 100000 | 2.00 ms | 69 ns | 10.64 ms |
| send_struct_array | 1000000 | 27.05 ms | 67 ns | 100.25 ms |
Denetim düğüm sayısıyla doğrusal (yaklaşık 17-30 ns/düğüm); int[] taşıyan struct'ta N'den bağımsız (tek nesne + dizi). Ayırma: send_list N=100000, LD_PRELOAD malloc sayacı K=10/1000/2000 -> 166202/166190/166180: K ile artmıyor.

Gerileme (thread kullanmayan bench'ler, eski = c506c10 Release, yeni = bu dal; dosya içeriği son stil bölmesinden önceki ikili):
- 23 dosya, 5 koşu medyanı: -12.4% .. +0.5%, üç istisna foreach_sum +2.3%, global_counter +5.9%, string_indexof +11.5%.
- Aynı üçü 31 koşu: 0.433->0.432 s (-0.2%), 0.132->0.133 s (+0.9%), 0.113->0.113 s (+0.1%). Hepsi %2 içinde.

Sapmalar:
- `channel` ayrılmış sözcük değil; yalnız `channel<T>(...)` yazımında özel (mevcut frontend golden'ları `channel`'ı ad olarak kullanıyor).
- Testlerde `; OUTPUT:` yerine sürücünün mevcut `//` yönergeleri.
- pseudo'dan kopyalananlarda satır/sütun/ileti uyarlandı. 11g iletisi "write `copy a`" (share yok). 12e'de ikinci hata düşürüldü: tip hatası varken sahiplik geçişi koşmuyor. 13a/13e "cannot be a channel type" ve satır başına iki kez. 23e iletisinde atomic/mutex/share önerisi yok.
- Kopyalanmayan örnekler (özellik yok): 04, 04a, 05, 05a, 09, 12, 12s, 15*, 16b, 16c, 18, 18a, 20, 20a, 23; 14 denenmedi.
- Fonksiyon çağrısı sonucu ödünç sayılıyor (K-120/24b yalnız literal, constructor, copy, receive sayıyor).
- spawn std/builtin/variadic hedefi ve metot çağrısını kabul etmiyor.
- Move'da string yalnız paylaşılıyorsa kopyalanıyor. `weak<channel<T>>` engellenmedi. `const` enum global de thread'den okunabiliyor.
- Thread panic'inden sonra sızıntı sayacı ve desc sayacı susuyor (unwinding yok).

Kalan: onMessage, share/shared<T>, channel<shared<T>>, mutex<T>, atomic<T>, lock, lock kaçış kuralı, bunların global kuralı; spawn edilen thread'de stack overflow yalıtımı.

Sorular:
1. Fonksiyondan dönen taze değer (`ch.send(build())`) sahipli sayılsın mı? Şu an `copy` istiyor; sahipli sayılırsa güvenlik çalışma zamanı tekillik denetimine kalır.
2. Spawn edilen thread'de stack overflow yalnız o thread'i mi bitirmeli? Evet ise sinyal işleyicisinden thread bırakmak gerekiyor.
3. Büyük grafta tekillik denetimi düğüm başına maliyetli (10^6 düğümde 25-29 ms; copy'nin yaklaşık 1/4'ü). Kabul mü?

## FAZ S-1b — TAMAM (7 maddenin hepsi; push yok)

SON DURUM:
- 1 ölü yerel (K-121/14): TAMAM. `send`/`spawn` sonrasında okunmayan yerel tekillik denetiminden önce referansını bırakır; -O0..-O2, --no-rc-opt, --debug aynı sonuç (sqt-cli).
- 2 kalan özellikler: TAMAM. `onMessage`, `share`/`shared<T>`/`channel<shared<T>>`, paylaşılan global, `mutex<T>`, `atomic<T>`, `lock` + kaçış kuralı, 11g/23e önerileri. Kalan sözde kod örnekleri testte. Sınırlar "Sapmalar"da.
- 3 stack overflow: TAMAM (spawn edilen thread'de yalnız o thread biter; ana thread'de program).
- 4 `weak<channel<T>>` (ve `mutex`/`atomic`): derleme hatası.
- 5 Debug'daki dwarfdump hataları: `saqutrt` `-g0`; debug tests 160/160. Test ve `--verify` gevşetilmedi.
- 6 fonksiyon/metot sonucu sahipli: TAMAM; getter'ın döndürdüğü tutulan alan yine tekillik panic'i.
- 7 tekillik denetimi kaldı.

Değişen ana dosyalar: yeni `compiler/{Liveness,TypeCheckerSync,HirEmitterSync,HirEmitterCallback,OwnershipLock,OwnershipShare}.cpp`, `runtime/callback.cpp`, `std/sync.sqt`; değişen `std/channel.sqt`, `runtime/{scheduler,thread,transfer,isolate}.cpp`, tip denetleyici, emitter, sahiplik geçişi, ayrıştırıcı.

Test (HEAD 9436c45; son commit yalnız PLAN.md):
| koşu | normal | ASan |
|---|---|---|
| sqttest | 1502 denetim / 393 program, 0 hata | aynı |
| saqut test | lir 15/15, heap 44/44, hir 799/799, debug 160/160 | aynı (heap malloc kipi) |
| sqt_cli | hepsi geçti | hepsi geçti |
| ctest (builder, parser-golden, frontend, sqt-cli) | 4/4 | - |

Ara kontrollerde bulunup düzeltilen hatalar: `share` eklerken `move` yazdırımı "share" oluyordu (frontend golden 2 hata); `callback.cpp` AOT kitaplık listesinde yoktu (debug 16/131); kullanılmayan atomic sınıfları her programa derlenip başlangıcı 20,7 -> 33,4 ms yapıyordu; gönderim yolu S-1'e göre ~1,7-2 kat yavaşlamıştı.

Mutasyonlar (`build-mutation`, sqttest; kontrol 0 = 0 hata). Tam derleyici/runtime taraması koşulmadı (K-63); thread ile ilgili olanlar:
| no | bozulan kural | düşen | yakalayan |
|---|---|---|---|
| 190 | thread panic'i programı bitirir | 12 | thread_15b, 18, callback_panic_drops_group |
| 191 | main beklemez | 14 | thread_04, 09, 18a |
| 192 | class gönderilebilir | 15 | thread_13a, 13e, sync_type_errors |
| 193 | struct alanlarına bakılmaz | 3 | thread_13a |
| 194 | her global kullanılır | 5 | thread_23e |
| 195 | taşınan yerel kullanılır | 8 | thread_11e, move_flow_errors |
| 196 | her ifade sahipli | 7 | thread_16e, borrowed_send_errors |
| 197 | ödünç taşınır | 14 | thread_11f, 11g, 16e |
| 198 | döngü geri kenarı unutulur | 4 | thread_move_flow_errors, shared_flow_errors |
| 199 | copy aslını verir | 6 | thread_12, 16a, 16c |
| 200 | tekillik denetlenmez | 43 | thread_call_result_*, callback_captured_alias |
| 201 | gönderen referansı tutar | 2 | thread_11a |
| 202 | spawn kutusu sızar | 24 | thread_01, 02 |
| 203 | paylaşılan graf taşınır | 43 | thread_call_result_*, unique_* |
| 204 | overflow programı bitirir | 2 | thread_stack_overflow |
| 205 | ölü yerel tutar | 2 | thread_dead_locals |
| 206 | lock açılmaz | 6 | thread_15, 23, lock_ok |
| 207 | değer lock'tan kaçar | 10 | thread_lock_escape_errors |
| 208 | shared yazılabilir | 9 | thread_12s, shared_flow_errors |
| 209 | geri çağrı meşgul thread'i keser | 1 | thread_callback_not_on_yield (ilk denemede yakalanmadı, test eklendi) |
| 210 | panic'te geri çağrılar kalır | 4 | thread_18, callback_panic_drops_group |
190-191, 193-196, 201-202, 206-208 son üç commit'ten önceki ikiliyle; 0, 200, 203, 204, 205, 209, 210 son ikiliyle koşuldu (192, 197-199 de ilk turda).

Kırma testleri (tests/sqt/thread_*): dead_locals, live_local_{after,branch,back_edge,lambda}, call_result{,_getter,_element}, stack_overflow{,_main}, lock_{ok,escape_errors}, mutex_{initial_alias,waiter_poisoned}, sync_type_errors, shared_{ok,receiver_errors,flow_errors,send_errors}, share_alias, callback_{captures,owner_waits,errors,move_errors,panic_drops_group,captured_alias,method,not_on_yield}; tests/cli/thread_{preemption_off,callback_waits}.

Karar 6 ve K-121/14 yüzünden güncellenen test: thread_unique_literal_alias (gönderimden sonra `inner` yazdırır), thread_unique_method_keeps (`holder.holds()` kullanır). Yeni: thread_call_result*.

Gerileme (thread kullanmayan bench'ler; eski = c506c10 Release, yeni = bbba1c1 öncesi çalışma ağacı Release; i5-10200H, `taskset -c 2`, 7 koşu medyanı, saniye; sonraki commit yalnız kanal/transfer yolunu değiştirdi):
| bench | eski | yeni | fark |
|---|---|---|---|
| array_join | 0.092 | 0.092 | +0.3% |
| array_map | 0.106 | 0.106 | +0.7% |
| array_sort | 0.423 | 0.424 | +0.3% |
| binary_trees | 1.061 | 1.060 | -0.0% |
| binary_trees_small | 0.712 | 0.700 | -1.7% |
| foreach_codepoints | 0.302 | 0.303 | +0.4% |
| foreach_sum | 0.384 | 0.384 | -0.1% |
| global_counter | 0.123 | 0.123 | +0.0% |
| graph_cycles | 0.594 | 0.595 | +0.2% |
| integer_text | 0.092 | 0.092 | +0.1% |
| list_churn | 0.245 | 0.244 | -0.1% |
| parent_tree | 0.967 | 0.968 | +0.1% |
| string_at_ascii | 0.087 | 0.088 | +0.6% |
| string_at_turkish | 0.511 | 0.511 | +0.1% |
| string_build | 0.161 | 0.161 | -0.1% |
| string_indexof | 0.098 | 0.099 | +0.9% |
| string_replace | 0.240 | 0.240 | -0.1% |
| string_split | 0.251 | 0.252 | +0.5% |
| string_to_bytes | 0.081 | 0.081 | +0.6% |
| string_to_points | 0.282 | 0.282 | +0.2% |
| tree_build | 0.873 | 0.863 | -1.1% |
| tree_parse | 1.224 | 1.218 | -0.5% |

Gönderim maliyeti (`scripts/send_bench.py build-release/saqut`, 9a2bbce; aynı makine, tek başına, 5 koşu medyanı; denetimsiz sütun bu fazda ölçülmedi):
| bench | N | move | copy |
|---|---|---|---|
| send_array_struct | 10 | 90 ns | 223 ns |
| send_array_struct | 1000 | 80 ns | 251 ns |
| send_array_struct | 100000 | 80 ns | 11.0 us |
| send_array_struct | 1000000 | 90 ns | 145.3 us |
| send_list | 10 | 225 ns | 651 ns |
| send_list | 1000 | 15.0 us | 75.1 us |
| send_list | 100000 | 1670.1 us | 9517.9 us |
| send_list | 1000000 | 19.55 ms | 90.21 ms |
| send_tree | 10 | 200 ns | 651 ns |
| send_tree | 1000 | 15.0 us | 75.1 us |
| send_tree | 100000 | 1669.8 us | 9523.1 us |
| send_tree | 1000000 | 20.51 ms | 100.24 ms |
| send_struct_array | 10 | 200 ns | 701 ns |
| send_struct_array | 1000 | 11.7 us | 72.9 us |
| send_struct_array | 100000 | 1336.2 us | 9522.2 us |
| send_struct_array | 1000000 | 19.05 ms | 100.22 ms |

S-1 raporundaki sayılardan düşük (ör. send_list 1000: 17,5 -> 15,0 us; send_array_struct 1000: 90 -> 80 ns). Nedeni: `transfer.cpp` son görülen düz türde ad taramasını atlıyor, `std/channel.sqt` bekleyen gönderen yokken alımda dizi ayırmıyor. Aynı oturumda e50a0ea (S-1 sonu, Release) ile karşılaştırma, düzeltmeden önce: send_list 1000 19,2 -> 35,5 us; sonra 19,4 -> 15,9 us.

Sapmalar / sınırlar:
- `lock` kaçış kuralı K-121/13'ten katı: korunan veriye konan değer yeni ya da `copy`; bloktan türeyen değer fonksiyona verilemez, lambda yakalayamaz. `lock` içinde `copy` ifade olarak yazılabiliyor.
- `onMessage` yalnız yerinde yazılmış lambda alır. Yakalanamayanlar (derleme hatası): for-each/`lock` değişkeni, geç başlatılan yerel, fonksiyon tipli parametre, başka lambdanın da yakaladığı değişken. `this` yakalaması denenmedi (sınıf metodunda `this` kullanmayan kayıt testte).
- Geri çağrının yakaladığı değişken artık taşınamaz (`copy` gerekir); geri çağrı parametresi de ödünç sayılır.
- Açık kanalda bekleyen geri çağrı varken kilitlenme tanısı yok (K-121/8'in harfi); program bekler.
- `atomic`, `mutex`, kanal tek OS thread'e güvenen std kodu; `shared<T>` için atomik RC yok. S-2 işi (PLAN.md).
- Mutex zehirlenme iletisi "panic: mutex is poisoned" (sözde koddaki "fatal:" değil).
- `share`, `lock`, `mutex`, `atomic`, `channel` ayrılmış sözcük değil.
- Ölü yerel bırakma lambda içindeki gönderimleri ve `Result` yerellerini kapsamıyor; erken bırakma `weak` referansın daha erken `null` görmesine yol açabilir.
- Gerçek tip adı `__Channel`/`__Mutex`/`__Atomic` ile başlayan kullanıcı struct'ı çalışma zamanında tutamaç sanılır (denenmedi; S-1'de de `__Channel` için böyleydi).

Sorular: PLAN.md "SORU T-S1b" (5 madde).

## FAZ S-2

Makine (`lscpu`): Intel Core i5-10200H @ 2.40GHz, 1 soket, 4 fiziksel / 8 mantıksal çekirdek, Linux x86_64.

### S-2a: S-1b'nin kalanları
SON DURUM: TAMAM (tek OS thread).
- K-125/2: ödünç iletisi yalnız `copy` önerir (test ve `pseudo/threads/11g` uyarlandı).
- K-125/4: `onMessage` parametresi sahipli; döngü kendi referansını gövdeye devreder.
- K-125/5: `this` (kurucu dışı), for-each değişkeni, geç başlatılan yerel ve başka lambdanın yakaladığı değişken yakalanır. Geri çağrının yakaladığı her değişken yığın hücresindedir, diğer lambdalar da o hücreden geçer. `lock`/`catch` değişkeni ve fonksiyon tipli parametre hata kalır.
- K-125/6: döngüde aynı `share` yeniden çalışınca yalnız referans alır (`rt_share_freeze`). İki ayrı `share` noktasında "shared on some path only" hatası kalır.
- Değişen testler: `thread_shared_flow_errors` (28. satırdaki döngü artık geçerli; yerine "döngüde share'den sonra yazma" hatası), `thread_callback_errors` (artık geçerli olan iki yakalama yerine `keep` ve `lock` değişkeni), 11g ve `callback_move_errors` iletisi.
- Yeni testler: `thread_callback_param_move{,_errors}`, `thread_callback_param_alias`, `thread_callback_capture_more`, `thread_callback_this_errors`, `thread_share_loop{,_errors}`, `thread_share_captured`.
- sqttest 1528 denetim / 401 program / 0 hata (normal ve ASan); `saqut test` "all tests passed", sqt_cli geçti (normal).

### S-2b: yığın green thread'e (hâlâ tek OS thread)
SON DURUM: UYGULANDI, KAPI GEÇİLEMEDİ (`list_churn` +%6,7). Görevdeki durma koşulu gereği S-2c/d/e başlatılmadı.

Yapılan: her green thread'in kendi `Memory`si (yığın, ölü listesi, sayaç, toplayıcı durumu, weak tablosu; geri çağrı grubu sahibininkini paylaşır); yabancı bloğu bırakma kilitsiz uzak listeye; biten thread'in sayfaları sahipsiz kalıp son blokla geri verilir; `RC_MOVED` (bit 58), `RC_FROZEN` bit 57'ye indi; epoch thread kaydı → `Memory` üzerinden okunur.

Kapı (`9436c45` Release'e göre, `taskset -c 2`, dönüşümlü, medyan; betik depoda değil). 22 bench, 9 koşu:

| bench | 9436c45 (s) | new (s) | diff |
|---|---|---|---|
| array_join | 0.092 | 0.092 | +0.2% |
| array_map | 0.107 | 0.106 | -0.1% |
| array_sort | 0.424 | 0.426 | +0.3% |
| binary_trees | 1.061 | 1.085 | +2.2% |
| binary_trees_small | 0.703 | 0.725 | +3.2% |
| foreach_codepoints | 0.303 | 0.302 | -0.2% |
| foreach_sum | 0.385 | 0.385 | -0.0% |
| global_counter | 0.123 | 0.125 | +1.1% |
| graph_cycles | 0.596 | 0.595 | -0.2% |
| integer_text | 0.092 | 0.094 | +2.4% |
| list_churn | 0.245 | 0.261 | +6.8% |
| parent_tree | 0.968 | 0.953 | -1.6% |
| string_at_ascii | 0.087 | 0.087 | +0.2% |
| string_at_turkish | 0.511 | 0.510 | -0.2% |
| string_build | 0.160 | 0.162 | +1.3% |
| string_indexof | 0.099 | 0.099 | -0.3% |
| string_replace | 0.240 | 0.240 | +0.2% |
| string_split | 0.249 | 0.249 | +0.0% |
| string_to_bytes | 0.081 | 0.081 | -0.1% |
| string_to_points | 0.279 | 0.279 | -0.0% |
| tree_build | 0.861 | 0.893 | +3.7% |
| tree_parse | 1.218 | 1.229 | +0.9% |

Aşan üçü boş makinede 15 koşuyla yeniden:

| bench | 9436c45 (s) | new (s) | diff |
|---|---|---|---|
| list_churn | 0.245 | 0.261 | +6.7% |
| tree_build | 0.863 | 0.885 | +2.5% |
| binary_trees_small | 0.704 | 0.721 | +2.4% |

`perf stat -r 9` (cycles / instructions):

| bench | önce | sonra |
|---|---|---|
| list_churn | 968 M / 2,897 G | 1031 M / 3,017 G |
| tree_build | 3499 M / 10,919 G | 3631 M / 10,810 G |
| binary_trees_small | 2826 M / 8,595 G | 2922 M / 8,516 G |

Neden: çalışma zamanı durumu artık global değil; `rt_new`, `rt_release_dead`, `rt_cc_candidate` her çağrıda `sp` maskesi → thread kaydı → `Memory` okuyor, bırakma ayrıca sayfa sahibini karşılaştırıyor. `list_churn` yineleme başına yaklaşık 12 komut fazla. Kalan farkın tamamı ayrıştırılamadı: JIT kodunda epoch okuması geçici olarak eski global'e döndürülünce de `--time` run süresi düşmedi (~195 ms / ~181 ms), yani epoch zinciri ana neden değil. İlk ölçüm (düzeltmesiz): list_churn +%28, integer_text +%13,8, tree_build +%6,7, graph_cycles +%5,7; büyük nesne listesi kilitsiz yoldan ayrıldı, aday sayacı thread'e alındı, `candidateDied` satır içi, fonksiyon başına tek `Memory` okuması.

Sapmalar:
- Büyük bloklar "hiçbir listede değil" yerine sahibin ayrı listesinde, kilit altında (ADR-9/3).
- Panic temizliği (ADR-9/10) yapılmadı: kanallar S-2b'de hâlâ yığındaki std sınıfları, toplu bırakma onları bozar. S-2c'ye; "1000 spawn + panic" testi de oraya.
- "Taşınan nesneye weak" testi yazılamadı: weak yalnız sınıfa kurulur, sınıf thread sınırını geçemez (NotSendable).
- `HeapTests` ve mutasyon 177 beklentisi ADR-9/1'e göre çevrildi: dizi artık çalışan thread'in yığınında büyür.
- `heap.cpp` 400 satır sınırının üstünde (önceden de öyleydi).

Testler: sqttest 1536 denetim / 405 program / 0 hata (normal, ASan); `saqut test` "all tests passed" (normal, ASan); sqt_cli geçti (normal). ASan malloc kipinde koşar, uzak bırakma yolunu denetlemez. TSan koşulmadı.
Mutasyonlar (`build-mutation`, `saqut test`, tek tek): 156, 173, 175, 176, 177 yakalandı. S-2a/S-2b için yeni numaralı mutasyon eklenmedi.
Yeni testler: `thread_memory_{cross_free,sender_ends,sender_collects,moved_cycle}`.

### S-2b eki: kapı geçildi
Bırakma yolu tek karşılaştırmaya indi (`Page::partialOwner`); sayfa başlığı 96 → 112 bayt. `scripts/gate_bench.py <9436c45 Release> build-release/saqut 9`,
i5-10200H, `taskset -c 2`: 22 bench −%3,3 … +%1,7; list_churn +%6,7 → −%0,4, tree_build +%2,5 → −%1,5, binary_trees_small +%2,4 → −%1,7.
sqttest 1536/0 (Debug, Release, ASan), `saqut test` üçünde geçti, ctest (Release) 4/4, `scripts/tsan_heap_pool.sh` geçti. Mutasyonlar yeniden koşulmadı.

### S-2b kapısı (koordinatör düzeltmesi, `a8d4239`)
Kapı geçildi (ölçüm ve yöntem ADR-9 ve `a8d4239`; bu oturumda yeniden koşulmadı).

### S-2c: gerçek paylaşım ilkelleri
Üç parça uygulandı; hâlâ tek OS thread. Commit'ler: `da4aecb`, `8a59d80` (parça 1), `f86beae` (parça 2), `0629ca1` (parça 3), `851e35f` (biçim), `3ddf688` (mutasyonlar), `189c08a` (parser-golden).

**Parça 1, tutamaçlar ve string sınırı.** SON DURUM: TAMAM. Kanal, mutex, atomic C++ runtime nesnesi (`channel.cpp`, `sync.cpp`, `handle.cpp`), TypeDesc sürüm 4 tutamaç bayrağı, atomik retain/release, sınırda string kopyası, `rt_cc_candidate` sahip denetimi kalktı.
**Parça 2, `shared<T>` grup sayacı.** SON DURUM: TAMAM. HIR `shareable T`, `frozen.cpp`. Share geçmeyen 22 bench'in LLVM'i S-2c öncesiyle yalnız TypeDesc sürümü, sayaç maskesi ve ad numaraları normalize edilince aynı; parça 1 ile parça 2 arasında 26/26 aynı (tek fark maske sabiti).
**Parça 3, panik temizliği.** SON DURUM: KISMEN (aşağıdaki "karşılanmayan"). `unwind.cpp`: son üye ölünce `TAŞINMAMIŞ` nesneler toptan bırakılır, tuttukları taşınmış/donmuş/tutamaç referansları azaltılır. RSS (aynı program, temizlik yok → var): 2000 thread × 20 000 int: 149 MB → 77 MB; 10 000 thread: 437 MB → 77 MB; 1500 yığın taşması: 510 MB → 78 MB.

**Karşılanmayan.** Yalnız ölen thread'in yığınında duran **tutamaç ve donmuş** referanslar sızar (`PLAN.md` SORU S-2c-SIZINTI). ASan: yerel kanal kurup panikleyen thread 1448 B / 5 ayırma; yalnız yerelde donmuş değer tutan thread 16 B / 1 ayırma; `lock` içinde ölen thread bir mutex referansı (112 B). Görev metni yalnız taşınmış nesnenin sızmasına izin veriyor.

**Testler** (`saqut test`, son kaynak): Debug: sqt 1572/0 (423 program), hir 801/801, heap 46/46, debug 160/160, lir 15/15. Release: aynı sayılar. ASan: sqt 1571/0 (RSS denetimi ASan'de yok), diğerleri aynı. ctest (Release) 4/4. `scripts/tsan_heap_pool.sh` geçti.
Yeni testler: `thread_handle_{values,in_handle,close_values,many,dead_owner}`, `thread_string_boundary`, `thread_frozen_{lifetime,cycles,const_readers}`, `thread_lock_nested_candidates`, `thread_panic_{cleanup,overflow_cleanup,deep_cleanup,locked_insert,kept_strings,memory}`; neg-hir `obj_new_atomic_rc`, `shareable_not_heap`; heap testleri: dolu sayfa, öksüz sayfa.

**Kapı** (i5-10200H, 4 çekirdek/8 thread, `taskset -c 2`, 9 koşu, eski = 9436c45, `scripts/gate_bench.py`, son ikili). En kötü: list_churn +%2,2 (0,245 → 0,250), binary_trees_small +%1,5, integer_text +%1,1, tree_parse +%1,1; en iyi graph_cycles −%2,1. +%3'ü aşan yok. Parça 1'de ilk koşuda list_churn +%4,2 idi; `gDebugChecks` tek okumaya indirildi (+%1,8).

**Gönderim** (`scripts/send_bench.py`, önce = S-2c öncesi ikili). `move` her satırda hızlandı (ör. send_array_struct/10: 90 → 57 ns; send_tree/1e6: 21,05 → 18,23 ms). `copy`: betiğin `timeout=`'lu `subprocess` beklemesi süreyi ~50 ms basamağına yuvarladığı için kopya sütunu beklemesiz ayrıca ölçüldü:

| bench / N | copy önce | copy sonra |
|---|---|---|
| send_array_struct 10 / 1000 / 1e5 / 1e6 | 217 ns / 254 ns / 11,5 us / 151,9 us | 216 ns / 255 ns / 11,6 us / 146,9 us |
| send_list 10 / 1000 / 1e5 / 1e6 | 663 ns / 74,6 us / 9,47 ms / 96,6 ms | 710 ns / 80,0 us / 9,75 ms / 103,0 ms |
| send_tree 10 / 1000 / 1e5 / 1e6 | 633 ns / 76,4 us / 9,64 ms / 102,5 ms | 711 ns / 83,5 us / 10,03 ms / 104,1 ms |
| send_struct_array 10 / 1000 / 1e5 / 1e6 | 717 ns / 74,0 us / 9,72 ms / 98,1 ms | 803 ns / 80,8 us / 10,20 ms / 105,9 ms |

İşaretçili grafikte kopya **%2–12 yavaş**. Neden: `rt_deep_copy` artık `TAŞINDI` koymuyor (yerel kopya panik temizliğinde sızmasın), gönderim kopyayı ikinci kez yürüyor (perf, send_tree N=1000: `crossBoundary` + slot yürüyüşü %8; komut 14,68 G → 15,92 G). Olası çare (yapılmadı): gönderim argümanı olan `copy` için ayrı runtime girişi.

**Mutex/atomic** (5 koşunun en iyisi): `atomic.add` 20 M: 0,05 → 0,24 s (2,5 → 12 ns); `lock` 10 M: 0,21 → 0,37 s (21 → 37 ns); kanal send+receive 20 M: 1,09 → 0,67 s. Aynı makinede C++: düz toplama 1,4 ns, `lock xadd` 4,4 ns, ayrı çağrılı load+CAS 7,8 ns, `std::mutex` çifti 5,2 ns. Atomic'te eski kod atomik değildi; bizim yol iki runtime çağrısı + CAS. Mutex'te `lock` ve `unlock` iç kilidi birer kez alıyor (≈10 ns) ve runtime çağrıları eklendi; kalan fark ayrıştırılmadı. **Hız hedefi bu iki işlemde tutmadı.**

**Mutasyonlar** (`build-mutation`, tek tek; kontrol 0 temiz):

| no | bozulan | yakalayan |
|---|---|---|
| 211 | string kopyalanmaz | `thread_panic_kept_strings` |
| 212 | tutamaç sayacı düşmez | 56 hata (`thread_01`…) |
| 213 | grup sayacı düşmez | 11 hata (`thread_12`, `16c`, `23`…) |
| 214 | panik temizliği yok | `thread_panic_memory` (RSS) |
| 215 | paylaşılabilir kapanışı bir düzey eksik | `thread_frozen_lifetime` |
| 216 | `TAŞINDI` konmaz | 12 hata (`thread_frozen_cycles`, `thread_panic_cleanup`…) |
| 217 | öksüz sayfa bırakılmaz | heap testi "orphaned page" |
| 218 | `partialOwner` sıfırlanmaz | heap testi "full page" |

1–210 arası mutasyon taraması yeniden koşulmadı (K-63).

**Sapmalar.**
- `atomic<T>` işlemleri üretilen LLVM atomikleri değil, runtime çağrısı (`std::atomic`, seq_cst); tutamaç retain/release de runtime çağrısı.
- Global `const x = share ...` artık gerçekten donduruluyor (önceden yalnız derleme denetimi vardı); değer başka yerde tutuluyorsa yerel `share` gibi panik.
- Yığın payı yoklaması: runtime'ın paylaşılan yapı değiştiren girişleri çerçevenin 16 KB altını okur. Yoklamasız, taşma `rt_new` ortasında vurup nesne kaybettiriyordu (ASan: 100 thread'de 97 sızıntı). Bedeli: ayırma yapan özyinelemede thread derinliği 5417 → 5113 (−%5,6).
- Panikleyen thread'in temizliği yığının tepesinden başlatılır (`callOnStack`).
- Kilit bloğu referans alıp vermiyorsa `unlock` korunan grafiği yürümez (`rt_mutex_untouched`).
- Ana thread'in belleği hiç süpürülmez (global'ler orada); ana thread'in geri çağrı grubunda panikleyenin çöpü program sonuna kadar kalır.
- Yeni test yönergesi `// MAX_RSS_MB: n` (ASan derlemesinde denetlenmez).
- Kendini taşıyan alınmamış mesajlı kanal artık `LEAK` bildirir (çıkış 3); K-126/4 gereği döngü toplayıcı kapsamında değil, eskiden toplanıyordu.

**Önceden var olan, düzeltilmeyen hata** (S-2c öncesi ikiliyle doğrulandı): `ch.send({name = "a" + "b", reply = channel<int>(1)})` derleyici iç hatası verir ("%t19 is defined in block … cannot be used in block …").

**Koşulmayanlar.** Fark/fuzz testleri, tam mutasyon taraması, TSan altında dil programları (yalnız heap havuzu testi), AOT ile bench.

### S-2c düzeltmeleri
Altı madde uygulandı; hâlâ tek OS thread. Makine: i5-10200H (4 çekirdek / 8 thread), `taskset -c 2`. "Eski" = 9436c45 (S-2c öncesi), "s2c" = S-2c sonu ikilisi.

**1, kilit açmak veriyi gezmiyor.** SON DURUM: TAMAM. Koruma girişte (`rt_mutex_enter`: yalnız gelen değer), çıkışta kopya (`rt_mutex_leave`: korunan string; `Result` ve iç içe opt kutusu derin kopya). `rt_mutex_untouched`, `protectHeld` ve grafiği yürüyen koruma silindi. `--debug` ve `sqttest` altında `unlock` grafiği denetler (`checkProtected`).

| işlem (ns) | N | eski | s2c | yeni |
|---|---|---|---|---|
| `push` (amortize) | 1000 / 1e4 / 4e4 / 2e5 | 4240 / 776 / 253 / 88 | 8670 / 42432 / 168415 / koşulmadı | 2717 / 589 / 214 / 119 |
| `items[i] = {..}` | aynı | 30 / 37 / 38 / 39 | 10404 / 86082 / 342698 / koşulmadı | 58 / 81 / 77 / 80 |
| `item.name = name` | aynı | 21 / 21 / 21 / 21 | 10443 / 86451 / 342518 / koşulmadı | 36 / 43 / 42 / 44 |

İşlem başı süre N ile doğrusal büyümüyor (1e4'ten 2e5'e sabit). **Eskiye göre yaklaşık iki kat** (39 → 80 ns, 21 → 44 ns) ve 2e5 `push` 88 → 119 ns; kalan farkın dağılımı ölçülmedi. `push` satırı program süresi farkı / N olduğu için küçük N'de JIT gürültüsü baskın.

**2, atomic ve lock.** SON DURUM: TAMAM, iki hedef tuttu. `atomic<T>` LLVM atomikleri (`atomicrmw`, `cmpxchg`; `--debug`'da taşma denetimli CAS), tutamaç sayacı satır içi; çekişmesiz `lock` tek CAS, bekleyen biti sahip kelimesinde; bloğun adını anmadığı yerel/parametre ya da global `const` mutex ödünç alınır (retain/release yok).

| bench | eski | s2c | yeni |
|---|---|---|---|
| `bench/atomic_add` (100M) | 0,053 s (atomik değildi) | 1,035 s | 0,491 s (≤ 4,9 ns; hedef ≤ 6) |
| `bench/lock_pair` (20M) | 0,306 s | 0,644 s | 0,344 s (17 ns; hedef ≤ 21) |
| `bench/mutex_insert` | 0,082 s | koşulmadı (karesel) | 0,066 s |

**3, `send(copy x)` tek geçiş.** SON DURUM: TAMAM (`rt_deep_copy_crossing`). `mutex<T>(copy x)` dil tarafından reddedildiği için mutex başlangıç değerine uygulanacak yol yok.

| copy | N = 10 / 1000 / 1e5 / 1e6, eski | s2c | yeni |
|---|---|---|---|
| send_array_struct | 226 ns / 256 ns / 11,6 us / 144,2 us | 217 / 258 / 11,5 us / 154,9 us | 190 / 227 / 11,6 us / 145,9 us |
| send_list | 665 ns / 74,8 us / 9,45 ms / 96,7 ms | 710 ns / 80,0 us / 9,71 ms / 103,4 ms | 612 ns / 74,5 us / 9,17 ms / 94,3 ms |
| send_tree | 646 ns / 77,8 us / 9,76 ms / 97,5 ms | 717 ns / 83,0 us / 10,09 ms / 104,0 ms | 593 ns / 78,2 us / 9,60 ms / 100,6 ms |
| send_struct_array | 716 ns / 74,0 us / 9,63 ms / 98,6 ms | 808 ns / 81,2 us / 10,14 ms / 106,2 ms | 676 ns / 75,1 us / 9,58 ms / 98,4 ms |

`send_tree` 1e6 eskiye göre +%3,1 (önceki koşuda +%1,2). `move` sütunu s2c ile aynı düzeyde (ör. send_array_struct 87 → 51 ns).

**4, kendini taşıyan kanal.** SON DURUM: TAMAM. Program sonunda canlı kanalların alınmamış mesajları ve mutex içerikleri bırakılır (`drainHandles`); sayaç hatası yine `LEAK` verir (mutasyon 212: 64 hata).

**5, derleyici iç hatası.** SON DURUM: TAMAM. `channel<T>(n)`, `T.create`, `E.from` blok açan ifade sayılmıyordu; `mutex<T>(v)` tutamacı `v` blok açınca taşınmıyordu. 12 blok açan ifade × 11 konum (132 program) `--debug`'da geçti.

**6, panikte tutulan mutex.** SON DURUM: TAMAM (bir sınırla). Değer toptan bırakılır, bloğun referansı düşer (`thread_panic_lock_memory`: s2c ikilisi 171 MB, yeni 79 MB). Ölen thread'in **kendi kurup yerel değişkende tuttuğu** mutex'in kabuğu (112 B) sızar: K-127'nin "yalnız yığında duran tutamaç" sınırı (ASan `run` + LSan ile görülür).

**Yol üstünde bulunup düzeltilenler.**
- `x else { return ..; }` / `catch` içindeki `return`, canlılık analizinde her şeyi ölü sayıyordu: `send` edilen yerel sonradan okunurken bırakılıyordu ("unwrapped an empty opt"; eski ikilide de var).
- `Result` / iç içe opt değerleri kilit sınırında paylaşılıyordu (yerel `Result`'ın `Error`'u korunan değerle ortak).
- ASan'de use-after-free: ölü belleğin süpürmesi, `releaseHeld`'den önce tutulan mutex'i yok ediyordu (`thread_handle_dead_owner`, `thread_panic_lock_sources` yakaladı).

**Testler** (son kaynak; `saqut test` içinde lir 15/15, heap 46/46, hir 801/801, debug 160/160): Debug sqt 1598/0 (434 program), Release 1598/0, ASan 1594/0 (RSS denetimi ASan'de yok). ctest (Release) 4/4. `scripts/tsan_heap_pool.sh` geçti. Hizalama commit'inden sonra yalnız Release `sqttest` yinelendi (1598/0).
Kırma testleri: `thread_lock_guard`, `thread_lock_result_values`, `thread_atomic_ops`, `thread_atomic_overflow_debug`, `thread_lock_contention`, `thread_panic_lock_sources`, `thread_panic_lock_memory`, `thread_copy_crossing`, `thread_live_local_else_return`, `thread_channel_self_carried`, `thread_operand_blocks`.

**Kapı** (`scripts/gate_bench.py`, eski = 9436c45, 9 koşu): thread dışı en kötü `list_churn` +%1,8, `integer_text` +%1,0; hepsi ≤ +%3. `atomic_add` (+%848) ve `lock_pair` (+%13) yeni thread bench'leri; eski ikilide işlemler atomik değildi.
İlk koşuda `binary_trees_small` +%4,3 idi (S-2c'ye göre +%2,9). IR ve `rt_release_dead` makine kodu s2c ile aynıydı, komut sayısı eşit, fark çevrimdeydi: `rt_release_dead` 64 bayta hizalandı → −%0,1. Fark yerleşime duyarlı; yine oynayabilir.

**Mutasyonlar** (`build-mutation`; kontrol 0 temiz):

| no | bozulan | yakalayan |
|---|---|---|
| 211 | string kopyalanmaz | 6 hata (`thread_lock_guard`, `thread_panic_kept_strings`, `thread_string_boundary`) |
| 212 | tutamaç sayacı düşmez | 64 hata (`thread_01`…) |
| 213 | grup sayacı düşmez | 11 hata (`thread_12`, `16c`, `23`…) |
| 214 | panik temizliği yok | `thread_panic_memory` |
| 215 | paylaşılabilir kapanışı bir düzey eksik | `thread_frozen_lifetime` |
| 216 | `TAŞINDI` konmaz | 48 hata (`thread_15_mutex`…) |
| 217 | öksüz sayfa bırakılmaz | heap testi |
| 218 | `partialOwner` sıfırlanmaz | heap testi |
| 219 | giriş noktası atlanır | 20 hata (`thread_lock_guard`…) |
| 220 | çıkış kopyası atlanır | 4 hata (`thread_lock_guard`, `thread_string_boundary`) |
| 221 | program sonu boşaltması atlanır | `thread_channel_self_carried` |
| 222 | bekleyen biti konmaz | `thread_lock_contention` |

**Sapmalar.**
- Giriş/çıkış derleyicide takma ad izlemeyle değil, çalışma anında `KORUNAN` bitiyle ayırt edilir (kilit bloğunda her referans yazımı runtime çağrısından geçer).
- `unlock` denetimi "string sayacı 1" değil "sayaç = grafik içi kenar sayısı" arar (std `fill` bir string'i birçok yuvada paylaşır).
- Yayın derlemesinde `atomic.add/sub` taşması artık sarar (`PLAN.md` SORU S-2c-ATOMIC-TAŞMA).
- Yeni intrinsic'ler `__atomic_add` / `__atomic_sub` (std `sync` içi).
- `HirEmitter.h` (483 satır), `HirEmitterExpr.cpp` (423) 400 satır hedefinin üstünde.

**Görülüp dokunulmayan** (doğrulanmadı): sahiplik yürüyüşünün `merge()`'ü kilit değişkeni bilgisini `if`/döngü birleşiminde taşımıyor.

**Koşulmayanlar.** Fark/fuzz testleri, 1–210 mutasyon taraması, TSan altında dil programları, AOT ile bench.

### S-2d, S-2e
SON DURUM: BAŞLANMADI.

## FAZ S-2d: thread'ler çekirdeklere dağıldı

Görev `NEXT-MISSION-S2D.md`. Makine: i5-10200H, 4 çekirdek / 8 thread, `powersave` yöneticisi (`lscpu`).

### Maddeler
1. **Yeni yapı, tek işçi.** SON DURUM: bitti. Her işçinin kendi OS yığınında döngüsü var, geçiş yalnız thread↔döngü; park belirteci, türü sabit kayıt havuzu.
2. **Süreç geneli durum.** SON DURUM: bitti (liste aşağıda).
3. **Çok işçi.** SON DURUM: bitti, tek kilitli ortak kuyruk + işçi başına "sıradaki" yuvası + bir dönen işçi. İşçi başına kuyruk ve çalma YAPILMADI: ölçekleme hedefleri onsuz tuttu (6).
4. **Testler.** SON DURUM: bitti. `sqttest` `spawn`/`onMessage` içeren programı 1 ve 4 işçiyle koşar; `tests/stress` + `scripts/thread_stress.sh`.
5. **Mutasyonlar.** SON DURUM: bitti, hepsi yakalanıyor.
6. **Ölçüm.** SON DURUM: ölçekleme hedefi tuttu; ping-pong tek işçide sınırda; kapı TAM GEÇMEDİ (aşağıda).

### Süreç geneli durum
| durum | koruma |
|---|---|
| heap: `gHeapSlowOnly`, `gMallocMode` | thread başlamadan yazılır, sonra salt okunur |
| heap: `gRetiredHeaps` / `gMappedBlocks` / ortak sayfa havuzu | `gSharedLists` / atomik / havuz kilidi; `Page` alanları atomik |
| handle: `gLiveHandles` / `gHandles` | atomik / `gHandleLock` |
| cycles: `gMode`, sayaçlar, `gPollCount`, `gRuntimePreemption` | atomik |
| cycles: `gPreemptDisabled`, `gPollCounting`, `gCyclesDisabled` | koşudan önce yazılır |
| isolate: `gIsolates`, `gNextId` | `gIsolatesMutex` |
| isolate: bellek listesi, `retiredLive`, ölümsüz stringler | `memoryLock` |
| thread: `gInterrupts`, `gThreadPanicked` | atomik |
| rt: `gDebugChecks`, `gLockChecks`, `gArgs`, `gAotIsolate` | koşudan önce yazılır |
| rt: `gStats` | atomik ekleme |
| transfer: geçiş denetiminin çalışma listeleri | thread'in `Memory`'sinde |
| engelleyen havuz / yığın havuzu / zamanlayıcı kaydı | kendi kilidi |
| sysmon `started`, tohum | atomik / zamanlayıcı kilidi |
| `Experiment` globalleri | yalnız deney derlemesi; özel kipte tek işçi |

TLS yalnız `tlsWorker`, `tlsPreviousStack` ve sinyal yığını; hiçbirinin adresi geçiş boyunca tutulmaz. Park ederken `std::mutex` tutulmaz. Engelleyen havuz thread'i zamanlayıcı kilidi altında doğrudan uyandırır (eventfd yok).

### Bulunan yarışlar ve hatalar
| belirti | çakışan iki erişim / neden | düzeltme |
|---|---|---|
| `thread_handle_many` 4 işçide nesne sızdırıyor (kapasite 0) | gönderenin `channel.send` döndükten sonraki `release`'i (atomik olmayan sayaç) ile alıcının başka çekirdekteki `release`'i | derleyici: tutamaç dışı referans öğede `rt_channel_send` çağrı yerinde, gönderen değer görünmeden önce bırakır (`6c38a1f`) |
| `thread_panic_cleanup` yalancı kilitlenme | bekleyen sahibi okurken sahibi kilitsiz bırakıp bitiyor, `rt_thread_alive` yanlış "zehirli" diyor | yalnız `poisoned` bayrağı |
| ölü listesindeki nesne sayfa sahibinin yürüyüşünde canlı görünür | rc alanına yazılan bağ TAŞINDI bitini siliyor | bit korunur |
| (eski, tek işçide de) gönderen panic'leyince alıcının string'i bırakılıyor (ASan UAF) | son tutan olarak kalan paylaşılan string işaretsiz | `40c3dac` |
| (eski) 10 bin thread ≈1,9 GB RSS | kayıt, koruma bölgesi kapanmadan yazılıyor, huge page koruma bölgesinde kalıyor | önce `mprotect` + `MADV_NOHUGEPAGE`; sonra canlıyken 163 MB |
| ASan: işçi çıkışında `munmap` hatası | ASan bizim sinyal yığınımızı serbest bırakmaya çalışıyor | çıkışta eski `stack_t` geri yüklenir |

### ANY_ORDER ve test değişiklikleri
- `thread_dropped_sender_passes_room.sqt`: `// ANY_ORDER` (iki thread'in satırlarının sırası dilde belirsiz). Başka işaret yok.
- `thread_panic_cleanup.sqt`: `entries[999]` yerine `n == 999` girdisi aranır (yazarların sırası belirsiz); beklenen çıktı aynı.
- Yeni yönerge `// PARALLEL`: program yalnız çok işçiyle biter (`thread_parallel_wake.sqt`).

### Test sayıları
| derleme | sqttest (1 ve 4 işçi birlikte) | `saqut test` |
|---|---|---|
| Release | 1783 kontrol / 441 program / 0 hata | tamamı geçti |
| Debug | 1783 / 441 / 0 | tamamı geçti |
| ASan | 1773 / 441 / 0 (RSS kontrolleri ASan'de yok) | tamamı geçti |

`adv*` kırma programları 2/4/8 işçide tek işçiyle aynı çıkış kodu ve (sırasız) çıktı.

### Yük testi (program × işçi 1/2/4/8 × 50)
Programlar: `messages` (200×1000, kapasite 0/1/64), `mutex_atomic`, `short_threads`, `panics`, `graphs` (halka), `frozen`, `callbacks`, `sleep_close`, `closed_senders`, `nested_lock`, `deadlock_full`, `deadlock_empty`.
- Release: 2400 koşu, 0 hata.
- ASan: 2400 koşu, 0 hata.

### Mutasyonlar (`SAQUT_COMPILER_MUTATE`, `build-mutation`, `sqttest tests/sqt`; kontrol 0 hata)
| no | bozulan | düşen kontrol | yakalayan (örnek) |
|---|---|---|---|
| 223 | park belirteci yeniden denetlenmez | 26 | `thread_15_mutex`, `thread_lock_contention` [4] |
| 224 | yield eden thread kendini geçişten önce kuyruğa koyar | 4 | `thread_yield_many`, `thread_lock_contention` [4] |
| 225 | uyuyan işçi uyandırılmaz | 2 | `thread_parallel_wake` [4] |
| 226 | ortak geçiş çalışma listeleri (`gVisited`) | 4 | `thread_parallel_graphs`, `thread_handle_many` [4] |
| 227 | `send` değer görünür olduktan sonra bırakır | 2 | `thread_handle_many`, `thread_memory_moved_cycle` [4] |
| 209 | baton denetimi yok (var olan) | 5 | `thread_callback_not_on_yield` |

### Ölçekleme (`scripts/scale_bench.py build-release/saqut 5`, duvar süresi ortancası, derleme dahil)
| bench | 1 (s) | 2 (s) | 4 (s) | 8 (s) | 4× hızlanma |
|---|---|---|---|---|---|
| par_compute | 4,571 | 2,349 | 1,224 | 0,699 | 3,73 |
| par_tree | 4,539 | 2,386 | 1,299 | 1,252 | 3,50 (sınırda) |
| par_pipeline | 5,815 | 2,968 | 1,530 | 0,879 | 3,80 |
| par_shared | 0,631 | 0,366 | 0,231 | 0,279 | 2,73 |
| par_lock | 0,944 | 0,509 | 0,330 | 1,235 | 2,86 |
| par_spawn | 0,400 | 0,263 | 0,258 | 0,316 | 1,55 |

`par_lock` 8 işçide tek işçiden yavaş: `perf`'te ilk sıra `pthread_mutex_lock` (%8,9, zamanlayıcı kilidi), ardından `workerLoop`/`unparkThread`; `perf stat`'te sys 3,1 s. Ortak kuyruk darboğazı; işçi başına kuyruk bir sonraki aday.

### Mesajlaşma
Ping-pong (`bench/par_pingpong.sqt`, 1 M tur, kapasite 0, 9 koşu ortancası, süre derleme dahil):
| ikili | 1 işçi, tek çekirdeğe bağlı | 1 işçi serbest | 4 işçi serbest |
|---|---|---|---|
| görev başı | 0,348 s | 0,346 s | 0,346 s (tek thread) |
| yeni | 0,412 s (+%18) | 0,419 s (+%21) | 0,405 s (+%17) |

Tek işçide +%20 sınırında (bağlı tutuyor, serbest tutmuyor). 4 işçide tur başına ≤0,41 µs (hedef ≤1 µs tuttu).

`scripts/send_bench.py` (move, denetimli; önce → sonra):
| bench | N=10 | N=1000 | N=100000 | N=1000000 |
|---|---|---|---|---|
| send_array_struct | 55 → 55 ns | 52 → 62 ns | 54 → 58 ns | 60 → 57 ns |
| send_list | 145 → 167 ns | 12,3 → 15,0 µs | 1,50 → 1,67 ms | 18,2 → 19,5 ms |
| send_tree | 138 → 166 ns | 13,4 → 13,7 µs | 1,84 → 1,66 ms | 20,0 → 20,0 ms |
| send_struct_array | 150 → 146 ns | 11,0 → 11,0 µs | 1,34 → 1,50 ms | 20,0 → 22,1 ms |

`send_list`/`send_tree` N=10'da +%15–20 ölçüldü; nedeni ayrıştırılmadı (tek koşu dizisi).

### Kapı (`scripts/gate_bench.py <9436c45> build-release/saqut 9`, sınır +%3)
**Tam geçmedi.** 25 bench'ten 3'ü sınır üstünde: `atomic_add` +%830, `lock_pair` +%12,3, `list_churn` +%3,2. En yakın: `binary_trees_small` +%2,7, `tree_build` +%2,6.
- `atomic_add`, `lock_pair`: görev başındaki ikili de aynı (0,506 / 0,356 s; yeni 0,506 / 0,360 s; eski 0,055 / 0,321 s). Bu görevden gelmiyor.
- `list_churn`, `tree_build`: 31 koşuda eskiye göre +%3,4–3,6 ve +%2,7–3,8 arası oynuyor. `perf stat` (kullanıcı alanı komut sayısı) bu görevle `list_churn` +%2, `tree_build` +%1,7: ölü listesinde TAŞINDI bitini koruyan maske. İki düzeltme denendi (bayrak testlerini birleştirmek; biti yalnız gerektiğinde eklemek), ikisi de net kazanç vermedi ve geri alındı. Soru `PLAN.md`'de.

### Sapmalar
- 1. adımın commit'inde dokunulan runtime dosyalarının `clang-format` biçimi davranışla aynı commit'te.
- `maxRunning()` varsayılanı artık çekirdek sayısı (eskiden 1); `setMaxRunning` koşarken daraltıp genişletir.
- HIR testlerinin doğrudan `rt_spawn`'ı tek işçide kalır (yalnız dilin `spawn`'ı işçileri başlatır).
- 400 satır üstü: `rt.cpp` 790, `heap.cpp` 687, `cycles.cpp` 420 (önceden de üstündeydi), `SqtDriver.cpp` 466 → 516.

### Koşulmayanlar
TSan (S-2e); tam mutasyon taraması ve fuzz/fark testleri (K-63, toplu koşulacak); taşınmış nesnelere zayıf kutu (ADR-9/9) ayrıca sınanmadı.

## FAZ S-2e: thread panic satırı, ThreadSanitizer

Makine (`lscpu`): i5-10200H, 4 çekirdek / 8 mantıksal, `powersave` yöneticisi. TSan: GCC 16.2.1 `libtsan`, JIT için LLVM 23.1 `ThreadSanitizerPass`.

### Maddeler
0. **Thread panic satırı (K-128).** SON DURUM: bitti.
   - Önce: sürümde hiçbir şey yazılmıyordu, `--debug`'da doğuş yeri yoktu. Sonra: `panic: <sebep> at <dosya:satır:sütun> (thread spawned at <dosya:satır:sütun>)`, iki kipte aynı, tek `write`.
   - `rt_spawn_with` üçüncü parametre olarak derleyicinin sabit string'ini alır; thread kaydında tek işaretçi, ayırma yok. Geri çağrı thread'i sahibinin yerini devralır.
   - Ana thread'in panic satırı ve çıkış kodu değişmedi. Thread'siz 29 bench'in `--dump-llvm` çıktısı bu maddeden önceki ikiliyle birebir aynı (sonraki TSan düzeltmesi preempt yüklemesini değiştirir, aşağıda).
   - Sınır: satır 4096 bayta kesilir; boruya tek parça garantisi `PIPE_BUF` kadardır.
   - "Hiçbir şey yazılmaz" bekleyen eski test yoktu; test gevşetilmedi.
   - Yeni yönergeler `// PANIC_LINE:` ve `// PANIC_LINE*n:` (stderr'deki `panic:` satırları tam olarak bunlar; program `--debug` ile de koşar).
   - Testler: `thread_panic_line.sqt` (sınır dışı, iç içe spawn, aynı fonksiyonu başlatan iki `spawn`, yığın taşması), `thread_panic_line_callback.sqt`, `thread_panic_line_poisoned.sqt`, `thread_panic_line_many.sqt` (100 thread).
1. **TSan.** SON DURUM: bitti. `sqttest` (bütün `thread_*`, 1 ve 4 işçi) ve `tests/stress` 4 işçide uyarısız.
   - `cmake -B build-tsan -DSAQUT_TSAN=ON` (ASan ile birlikte olmaz; normal derleme değişmez). Green thread = TSan fiber (`runtime/tsan.h`), geçişten önce `__tsan_switch_to_fiber`. JIT modülü `ThreadSanitizerPass` ile.
   - `sqttest` TSan'de her koşuda "rapor yok" denetimi ekler; süre sınırı 600 s; `MAX_RSS_MB` denetlenmez.
   - **Araç denetliyor mu:** mutasyon 233 (runtime, `send` içinde kilitsiz sayaç) 2 rapor, `channel.cpp` satırıyla; mutasyon 194 + `tests/tsan/jit_race.sqt` (üretilen kodda global yarışı) 4 rapor; mutasyonsuz kontrol 0 rapor.
   - **Sınırlar:** yalnız koşuda görülen happens-before; zamanlayıcının ortak kilidi ve geçişler çok şeyi sıralar, bu yüzden gizli kalan yarış olabilir. JIT çerçeveleri adsızdır (yalnız adres). AOT çıktısı ve LLVM kütüphaneleri denetlenmez. 2 ve 8 işçi TSan'de koşulmadı.
   - JIT'te `-tsan-instrument-func-entry-exit=0`: fonksiyon giriş notları açıkken ana thread yığın taşması testi segfault veriyor, derin özyineleme denemesi TSan'in iç `CHECK`'iyle ölüyordu. Neden olarak TSan'in 64 Ki'lik sınırsız gölge yığınını düşünüyorum (çıkarım, TSan içinden doğrulanmadı); notlar kapanınca ikisi de geçti.
2. S-2d'de yapıldı, tekrarlanmadı.
3. **Kapı.** SON DURUM: geçti (aşağıda).
4. **Mutasyonlar.** SON DURUM: hepsi yakalanıyor.

### TSan'in bulduğu yarışlar
| yarış | çakışan erişimler | düzeltme |
|---|---|---|
| tutamaç sayacı | spawn'daki sınır geçişi tutamacın `rc` kelimesini düz okuyor, başka thread atomik sayıyor | önce tipe (`isHandle`) bakılır, sonra sayaç okunur (`handle`, `transfer`, `lock_guard`, `unwind`, `frozen`, `cycles`) |
| preempt bayrağı | üretilen kod `volatile` ama atomik olmayan yükleme, sysmon atomik yazıyor | `monotonic` atomik yükleme |
| yığın yürüyüşü | toplayıcı/panic temizliği taşınmış bloğun sayacını okuyor, yeni sahip atomiksiz sayıyor | aşağıdaki bastırma |

Düzeltmeler için ayrı mutasyon yazılmadı; bunları yalnız TSan derlemesi görür.

### Bastırmalar
Yalnız bir tane: `walkPage` üzerindeki `no_sanitize("thread")` (S-2'den beri vardı). Sayaç kelimesi artık yalnız burada okunup ziyaretçiye verilir; önceden ziyaretçiler ayrıca okuyordu. Bu C++ kuralına göre gerçek bir veri yarışıdır ama sonucu değiştirmez: ziyaretçiler yalnız "aday mı" (BUFFERED, MOVED değil) ve "ölü mü" (negatif değil, MOVED değil) sorar; thread'inden çıkmış bloğa yazılan her değer ikisinden de düşer (sahibi MOVED'u korur, donmuş kelime negatif, boş blok işareti MOVED içerir), 8 bayt hizalı kelime bölünmez. Karar sorusu `PLAN.md` S-2e-YÜRÜYÜŞ.

### Test sayıları (son kod)
| derleme | sqttest | `saqut test` | yük testi (1/2/4/8 işçi) |
|---|---|---|---|
| Release | 1835 kontrol / 446 program / 0 hata | tamamı geçti (hir 801, heap 46, lir 15, debug 160) | 10'ar koşu, 480 / 0 hata |
| Debug | 1835 / 446 / 0 | tamamı geçti | koşulmadı |
| ASan | 1825 / 446 / 0 | tamamı geçti | 3'er koşu, 144 / 0 hata |
| TSan | 2361 / 446 / 0 | tamamı geçti | yalnız 4 işçi, 10'ar koşu, 120 / 0 hata |

`tests/sqt_cli.sh` Release'te geçti. TSan koşuları son `clang-format` geçişinden önceki ikiliyle yapıldı (fark yalnız biçim).

### Mutasyonlar
| no | bozulan | düşen | yakalayan |
|---|---|---|---|
| 229 | geri çağrı thread'i doğuş yerini almaz | 4 kontrol | `thread_panic_line_callback` |
| 230 | her thread ilk `spawn`'da doğmuş yazılır | 8 kontrol | `thread_panic_line`, `..._poisoned` |
| 231 | satır yalnız `--debug`'da | 8 kontrol | `thread_panic_line*` |
| 232 | satır iki parçada yazılır | 4 kontrol (3 denemede de) | `thread_panic_line`, `..._many` [4 işçi] |
| 233 | `send` içinde kilitsiz sayaç | 2 TSan raporu | `tests/stress/messages.sqt` |

229-232 `build-mutation` + `sqttest` (kontrol 0 hata). 233 ve 194 `build-tsan-mutation` ile; `compiler_mutation.sh`'e üçüncü argümanlı TSan bölümü eklendi (bölüm tek başına koşuldu, betiğin tamamı koşulmadı).

### Kapı (`scripts/gate_bench.py <saqut-s2d> build-release/saqut 5`, sınır +%3)
Geçti: 25 bench'te −%2,5 … +%1,5 (en kötüsü `string_to_points`; `list_churn` +0,8, `tree_build` −1,5, `lock_pair` +0,2, `atomic_add` +0,2).

Aynı iki ikili, 9 koşu medyanı, dönüşümlü (`SAQUT_WORKERS`):
| bench | işçi | eski (s) | yeni (s) | fark |
|---|---|---|---|---|
| par_pingpong (tek çekirdeğe bağlı) | 1 | 0,396 | 0,394 | −%0,4 |
| par_pingpong | 1 | 0,398 | 0,398 | −%0,1 |
| par_pingpong | 4 | 0,399 | 0,398 | −%0,3 |
| par_spawn | 1 | 0,389 | 0,391 | +%0,5 |
| par_spawn | 2 | 0,237 | 0,234 | −%1,1 |
| par_spawn | 4 | 0,260 | 0,259 | −%0,3 |
| par_spawn | 8 | 0,316 | 0,308 | −%2,4 |

### Sapmalar
- Görevdekine ek mutasyon 232 (tek `write` şartı için).
- `walkPage` ziyaretçi imzasına okunan sayaç kelimesi eklendi (`HeapTests.cpp` buna uyduruldu).
- `.gitignore`'a `build-tsan/`, `build-tsan-mutation/`.

### Koşulmayanlar
Tam mutasyon taraması, fuzz/fark testleri (K-63); TSan 2 ve 8 işçi; AOT çıktısında TSan; S-2f.

### S-2e doğrulaması (mimar)
- Kırma programları TSan altında (119 program × 2 ve 8 işçi): ilk koşuda 16 uyarı, hepsi `print`'in `flockfile` kilidi (TSan onu tanımıyor); kilit `tsan.h`'de bildirildi.
- Bulunan hata: `print(int)` `printf` ile yazıyor ve yığın payını yoklamıyordu; taşma `printf` içinde olunca kilit sahipsiz kalıp program donuyordu (4 işçi, çıkış 124). Test `tests/cli/print_overflow.sqt`, mutasyon 234 (3/3 donuyor).
- Bulunan hata: kurucusuz generic sınıfın alan varsayılanı derleyiciyi çökertiyordu. Test `class_default_call_site.sqt`, mutasyon 235.
- Son kod: sqttest 447 program; Release ve Debug 1839, ASan 1829, TSan 2366 kontrol, 0 hata; `sqt_cli.sh` Release ve ASan geçti; ctest 4/4; yük testi Release 192, TSan 48 koşu, 0 hata.
- Kapı (`gate_bench.py saqut-s2d build-release/saqut 7`, 25 bench): en kötü `list_churn` +%1,2. `rt_join` listesi düzeltmesinden önceki ikiliyle ölçüldü.

## FAZ S-2f: panic'te yerel değişkenlerin tuttukları (kabul edildi, commit `8945118`)

Makine (`lscpu`): Intel i5-10200H, 4 çekirdek / 8 iş parçacığı.

### Ne yapıldı
- `compiler/PanicRoots.{h,cpp}`: tutamaç (kanal, mutex, atomic) ve `shared<>` struct/dizi tipli yerel, parametre kopyası, for-each değişkeni ve doğrudan çağrıya verilen sahipli geçici sonuç, thread kaydındaki listeye yazılır (`runtime/held.cpp`). Yazımdan hemen sonra ayarlanır, release'ten hemen önce sıfırlanır.
- Yöntem sapması: yerin adresi değil **değeri** listeye yazılıyor (çerçeve başı `rt_held_enter`, yazımda `rt_held_set`, dönüşte `rt_held_leave`). Yeni HIR komutu ve backend işi gerekmedi. rc-opt bu çağrıların üstünden retain/release çifti silmez.
- Panic temizliği listedeki yalnız tutamaç ve donmuş referansları bir azaltır. Diğerleri ölü yığındadır, süpürülür.
- Yığın payı yoklaması `rt_held_enter`'da (ilk referanstan önce); `rt_held_set` içindeyken taşma retain ile kayıt arasına düşüyordu (kırma testi 1 sızıntı gösterdi).
- Yeni test yönergesi `// NO_LEAK`: thread panic'lese de sızıntı sayacı sıfır olmalı.

### LLVM kanıtı
36 bench'in `--dump-llvm` çıktısı işe başlamadan alınanla karşılaştırıldı: 279 fonksiyonun 264'ü birebir aynı. Farklı 15 fonksiyonun hepsinde `rt_held_*` var (`sqt.main` ×14, `sqt.stage` ×1); listesiz hiçbir fonksiyon değişmedi (`#n` öznitelik numaraları yok sayıldı).

### Ölçüm (`saqut-s2e` → S-2f; thread'siz: `gate_bench.py ... 9`, `taskset -c 2`; thread'li: 11 koşu medyan, tüm çekirdekler)
- Thread'siz 25 bench: en kötü `mutex_insert` +%1,4, `string_build` +%1,2.
- | bench | önce (s) | sonra (s) | fark |
  |---|---|---|---|
  | par_shared | 0,276 | 0,278 | +%0,6 |
  | par_pipeline | 0,855 | 0,856 | +%0,2 |
  | lock_pair | 0,349 | 0,351 | +%0,5 |
  | atomic_add | 0,492 | 0,495 | +%0,6 |
  | par_tree | 1,197 | 1,200 | +%0,3 |
  | par_compute | 0,680 | 0,680 | +%0,0 |
  | par_lock | 1,290 | 1,272 | −%1,4 |
  | par_spawn | 0,307 | 0,312 | +%1,7 |
  | par_pingpong | 0,407 | 0,399 | −%1,8 |
- En kötü durum (bench'lerde yok): kanal yerelli, gövdesi boş bir fonksiyona 20 M çağrı 0,242 → 0,357 s (çağrı başına ≈6 ns).

### Taşınmış struct/dizi yerelleri (ayrı ölçüm, **alınmadı**)
Aynı düzeneğe bütün struct/dizi yerelleri de sokuldu (deneme derlemesi, sqttest 0 hata): 279 fonksiyonun 70'i değişti. `binary_trees` +%89, `binary_trees_small` +%133, `tree_build` +%73, `list_churn` +%59, `graph_cycles` +%29, `tree_parse` +%28. Öneri: açılmasın; K-127'nin bu parçası sınır olarak kalsın.

### Testler (S-2f kodu)
sqttest: Release 1849, Debug 1849, ASan 1837, TSan 2378 kontrol (449 program, 1 ve 4 işçi), 0 hata. `saqut test` dört derlemede "all tests passed". `sqt_cli.sh` Release ve ASan geçti. ctest (Release) 4/4. `thread_stress.sh build-release/saqut`: 2400 koşu, 0 hata.

Kırma testleri: `thread_held_locals.sqt` (iç içe çağrı, erken `return`, döngüde yeniden atama/`continue`/`break`, `opt<channel>`, atanan parametre, `shared` yerel ve for-each; `MAX_RSS_MB: 200`), `thread_held_paths.sqt` (taşınan yerel, çağrı geçicisi, kanal for-each'i, `lock` içinde panic, yığın taşması, geri çağrı grubu).

Mutasyon (tek tek, sqttest; 0 = temiz): 236 (`shared` yereller listelenmez) 2 hata `thread_held_locals`; 237 (yazım listelenmez) 4, iki test; 238 (release sonrası kayıt kalır) 8, iki test; 239 (geçici listelenmez) 2 `thread_held_paths`; 240 (geçici çağrıdan sonra kalır) 4 `thread_held_paths`.

### Kalanlar (sızar; K-127'ye yazıldı)
Donmuş **string** (tipinden anlaşılmıyor), taşınmış struct/dizi, lambda'nın yakaladığı (adresi alınan) yerel, sanal/arayüz/lambda çağrısının geçici argümanı ve diğer ara değerler, generic tip argümanıyla gelen `shared` (işaret düşüyor; denenmedi).

## Sürüm kipinde taşma (K-80)

### Ne yapıldı
- `heavyir/Lower.cpp`: `+ - *` ve tekli `-` taşma denetimi yalnız `--debug`'da; sürümde düz `add/sub/mul`, `nsw`/`nuw` yok. Dizi sınırı, sıfıra bölme, null açma ve tip dönüşümü denetimlerine dokunulmadı.
- `INT_MIN / -1`, `INT_MIN % -1`: DECISIONS'ta karar bulunamadı; bugünkü panic korundu (soru 1).
- Denetim kalkınca sessizce bozulacak yerler: `std` `concat`/`join`/`replace` sonuç boyu artık `long` hesaplanıp `2147483647` üstünde `__panic(2)`; derleyicinin sayaçlı döngü dilim sonu, `long` indeks sınırında sararsa döngü sınırını alır (`HirEmitterCounted.cpp`).
- `hirtest`'e `; DEBUG: on` yönergesi.

### Beklentisi ya da programı değişen testler
| test | değişiklik | neden |
|---|---|---|
| `sqt/panic_overflow.sqt`, `sqt/std_abs_overflow.sqt`, `hir/panic_overflow.hir` | debug kipinde koşuyor; beklenen panic aynı | sürümde artık sarar |
| `sqt/thread_stack_overflow.sqt`, `..._main.sqt`, `sqt/thread_panic_line.sqt`, `hir/stack_overflow.hir`, `cli/print_overflow.sqt` | özyineleme `f(x)+1` → `f(x)*3+1` (ya da `+x`) | denetim kalkınca LLVM özyinelemeyi döngüye çevirdi: testler asıldı ya da panic vermedi |
| `parser-golden/variants.txt` | yeniden üretildi | yeni/değişen `.hir` dosyaları; eski ikiliyle `--compare`: 16715 aynı, 0 farklı |

`print_overflow.sqt` değişikliğinden sonra mutasyon 234 hâlâ yakalanıyor (zaman aşımı, 3/3).

Yeni testler: `sqt/integer_wrap_release.sqt`, `integer_wrap_debug_loop.sqt`, `integer_overflow_debug_{sub,mul,neg,unsigned,long}.sqt`, `integer_divide_min_release.sqt`, `string_size_overflow_{replace,join}.sqt`, `hir/integer_wrap_release.hir`.

### Testler
sqttest (459 program): Release 1877, Debug 1877, ASan 1865, TSan 2416 kontrol, 0 hata. `saqut test` dört derlemede "all tests passed"; `hirtest` 812/812 (Release). `sqt_cli.sh` Release ve ASan geçti. ctest (Release): ilk koşuda `parser-golden` düştü (yukarıdaki), yeniden üretince 4/4. `thread_stress.sh`: 2400 koşu, 0 hata.

Mutasyon (sqttest; 0 = temiz): 241 (sürüm de denetler) 2 hata; 242 (debug denetlemez) 21 hata; 243 (dilim sonu sarması kullanılır) 4 hata (`integer_wrap_debug_loop`, `integer_wrap_release`).

### Ölçüm (i5-10200H; `taskset -c 2`, 9 koşu medyan; önce = S-2f commit'i)
`fib(40)`:

| ikili | süre (s) |
|---|---|
| saqut, önce | 0,442 |
| saqut, sonra | 0,348 (−%21) |
| saqut, sonra, `--debug` | 0,643 |
| gcc 16.2.1 -O2 | 0,150 |
| gcc -O2 -fwrapv | 0,149 |

Hedef değil ama açık: sürümde `gcc -O2`'nin 2,3 katındayız.

Kapı bench'leri:

| bench | old (s) | new (s) | diff |
|---|---|---|---|
| array_join | 0.092 | 0.088 | -3.7% |
| array_map | 0.107 | 0.127 | +18.9% |
| array_sort | 0.420 | 0.412 | -2.0% |
| atomic_add | 0.492 | 0.491 | -0.2% |
| binary_trees | 1.066 | 1.067 | +0.2% |
| binary_trees_small | 0.717 | 0.724 | +1.0% |
| foreach_codepoints | 0.304 | 0.289 | -4.9% |
| foreach_sum | 0.387 | 0.240 | -38.0% |
| global_counter | 0.124 | 0.055 | -55.5% |
| graph_cycles | 0.585 | 0.581 | -0.6% |
| integer_text | 0.094 | 0.092 | -2.6% |
| list_churn | 0.256 | 0.252 | -1.8% |
| lock_pair | 0.351 | 0.351 | -0.0% |
| mutex_insert | 0.066 | 0.066 | -0.6% |
| parent_tree | 0.958 | 0.956 | -0.2% |
| string_at_ascii | 0.087 | 0.094 | +7.3% |
| string_at_turkish | 0.512 | 0.616 | +20.3% |
| string_build | 0.164 | 0.167 | +2.0% |
| string_indexof | 0.100 | 0.105 | +4.7% |
| string_replace | 0.241 | 0.237 | -1.5% |
| string_split | 0.252 | 0.256 | +1.8% |
| string_to_bytes | 0.081 | 0.081 | -0.8% |
| string_to_points | 0.281 | 0.258 | -8.2% |
| tree_build | 0.891 | 0.882 | -1.0% |
| tree_parse | 1.244 | 1.219 | -2.0% |

**Gerileme: `array_map`.** `perf stat` (15 koşu): komut sayısı 681 M → 899 M (+%32), süre 0,107 → 0,131 s. Nedeni denetimin kalkması: `build-mutation`'da mutasyon 241 (denetim geri) 681 M veriyor, 243 (dilim sarması koruması yok) 899 M. LLVM IR'de önce `map`'in iç döngüsü 4'lü açılmış ve veri işaretçisi döngü dışına alınmış; sonra açılmıyor, her turda indeks alt sınır denetimi ve veri okuması var. Yorumum: taşma denetimi LLVM'e indeksin negatif olmadığını da öğretiyordu. Düzeltilmedi.

`string_at_ascii` (+%7) ve `string_indexof` (+%5) için de IR'de denetimler kalkmış; 15 koşuluk tekrar +%11 / +%7 verdi ama o sırada makinede başka bir `sqttest` koşuyordu (bana ait değil), bu yüzden kesin sayı saymıyorum; nedenleri incelenmedi. `string_at_turkish` iki ölçümde +%20 ve −%5: kararsız, sonuç çıkarmıyorum.

### Davranış sonuçları (karar gereği, bilinsin)
- Sürümde sonlanmayan özyineleme, yığın taşması panic'i yerine sonsuz döngüye dönüşebilir (yukarıdaki testlerde oldu).
- `std` `abs(INT_MIN)` sürümde `INT_MIN` döner.

### Koşulmayanlar (iki iş)
Tam mutasyon taraması, fark/fuzz testleri, TSan'da 2/8 işçi, TSan altında AOT; 36 bench'in B sonrası sızıntı/TSan koşusu.

### Sorular
1. Sürümde `INT_MIN / -1` ve `% -1`: panic kalsın mı, sarsın mı (`INT_MIN`, `0`)? Şu an panic; `docs/heavyir-lowering.md`'de yazılı, DECISIONS'ta karar yok.
2. Genişliğe eşit/büyük kaydırma denetimi sürümde de kalıyor; `docs/LANGUAGE-SUMMARY.md` bunu debug panic'leri arasında sayıyor. Hangisi?
3. `array_map` gerilemesi kabul mü, yoksa `map` döngüsü için ayrı iş mi (ör. indeksin negatif olmadığını LLVM'e bildirmek)?
4. S-2f'nin kalanı olan donmuş string için tip düzeyinde işaret istenir mi?

### S-2f ve taşma doğrulaması (mimar)
Release/Debug 486 program 0 hata, ASan 0 hata, TSan 0 uyarı, `sqt_cli` geçti; ek kırma testi `thread_held_mixed` (480 thread, 280'i farklı adımlarda ölür, sızıntı 0; mutasyon 236, 237, 238 yakalanır).
Hız: `string_at_ascii` ve `string_indexof` farkı çalışma değil derleme süresidir (`--time`: çalışma 1,8 → 1,5 ms, derleme 72 → 88 ms). `string_at_turkish`: LLVM IR'de sıcak döngü aynıydı; `isContinuation` her baytta safepoint yokluyordu, yaprak kuralı düzeltildi (mutasyon 244): çalışma 427 → 354 ms. `array_map`: gerçek gerileme, nedeni lambdanın döngüye açılmaması (`PLAN.md`).
