# saQut v2: mimari karar kayıtları (ADR)

> Bu dosya büyük mimari kararların **gerekçesini** tutar: bağlam, karar, sonuç, reddedilen seçenekler.
> Kararın kendisinin tek kaynağı `DECISIONS.md`'dir (her ADR ilgili K-n maddelerini anar); çelişirse `DECISIONS.md` geçerlidir.
> Durum: **kabul** (DECISIONS.md'ye yazıldı) · **önerildi** (onay bekliyor, PLAN.md'de soru) · **değişti**.

---

## ADR-1: Bellek yönetimi RC olarak kalır, döngüler tipe göre toplanır (2026-12-20)

**Durum:** kabul, **kesin** (K-93, K-94, K-95; ölçüm 2026-12-21, aşağıda "Ölçüm sonucu"). Öncelik artık hız (K-100 değişti): "belirleyici bırakma" gerekçesi düştü, karar ölçümle verildi.

**Bağlam.** Bellek RC ile yönetiliyor (açık retain/release, atomik değil, iteratif drop, rc-opt). Alanlar `opt<T>` üzerinden
kendine ya da birbirine referans verebildiği için döngüler bugün sızıyor. `weak` kararı silinmişti ve döngü kararı class
tasarımından önce verilmek zorundaydı. RC'den vazgeçmek hâlâ mümkündü.

**Karar.**
1. **RC kalır.** Tracing GC'ye geçilmez.
2. **Döngüler, yalnız döngü kurabilen tiplere uygulanan, isolate başına çalışan bir toplayıcıyla çözülür** (Nim ORC yaklaşımı,
   Bacon-Rajan deneme silmesi).
   - Backend HIR tip grafiğinden her tip için "döngülü olabilir" bilgisini çıkarır. Bir statik tip S, ona atanabilen somut
     tiplerden biri alanları üzerinden kendine ulaşabiliyorsa döngülüdür. Bu hesapta önek tipine (`obj D : P`) ve `anyobj<T>`'ye
     atanabilen tüm alt tipler sayılır. Döngüsüz tipler (string, sayı dizileri, referanssız struct'lar vb.) **sıfır maliyet** öder.
   - Döngülü tipte sayaç 0'a değil de başka bir değere düşünce nesne aday listesine girer. Toplayıcı adaylar üzerinde koşar;
     yalnız güvenli noktada (safepoint) ya da ayırma noktasında çalışır.
   - Doğruluk şu değişmeze dayanır: her ödünç referansın sayılmış bir sahibi vardır (mevcut RC sözleşmesi).
3. **Geliştirici kipi seçer:** `auto` (varsayılan, toplayıcı kendiliğinden koşar), `manual` (yalnız `collectCycles()` ile),
   `off` (hiç koşmaz; debug kipinde isolate bitince sızan döngüler raporlanır). Kip program düzeyinde seçilir
   (CLI + `config.h` varsayılanı); isolate başlatılırken ezilebilir.
4. **`weak<T>` vardır ama zorunlu değildir.** Doğruluk ona dayanmaz; döngüyü elle kırmak ya da performans için kullanılır.
   Isolate'e yereldir, isolate'ler arasında gönderilemez.

**Neden GC değil.**
- Sistem programlamada belirleyici bırakma gerekir: dosya, soket ve kilit kapsam bitince kapanır. GC'de bunun için
  `defer`/`using` gerekir.
- LLVM'de kesin GC için stack haritası (statepoint) gerekir; muhafazakâr tarama ise kesin değildir. Mevcut altyapı
  (drop, rc-opt, TypeDesc, DWARF) RC için kuruldu.
- "C hızında" ilkesi: GC 1,5–2 kat bellek ve duraklama getirir. RC'nin maliyeti rc-opt + borrow + yeniden kullanım ile düşer.
- GC'nin tek gerçek üstünlüğü döngülerdi; o da (2) ile RC'nin içinde ucuza çözülüyor.

**Reddedilen seçenekler.** Tracing GC (yukarıda). Zorunlu `weak` (Swift modeli: konfor kaybı, hata kaynağı).
Sahiplik kısıtı / borrow checker (Rust modeli: dilin konforunu bozar). Belgelenmiş sızıntı (sunucu hedefiyle bağdaşmaz).

**Ölçüm sonucu (2026-12-21, T-0 ve T-0b, i5-10200H, `REPORT-T.md`).**
- Sayaç işlemleri süreyi belirlemiyor: düğüm başına 7 → 1 retain+release, süre farkı < %2.
- Normal kipin C'ye 2,06× farkının büyük kısmı glibc malloc'tan: boyut sınıflı ayırıcıyla büyük binary-trees 2,02 s → 1,11 s (C 0,98 s, oran 1,13).
- Kalan maliyet: ölü düğümün çocuğunun sayacını azaltırken önbellek ıskalaması (tek komut, örneklerin %21'i) ve bırakma sırası (C'de aynı sıra +%34).
- Hızlı ayırıcı / NORC: binary-trees 1,98, tree_parse 1,81. NORC hiç bırakmayan ideal tavandır; gerçek GC büyük canlı yığında işaretleme/kopyalama öder. GC üstünlüğü kanıtlanmadı; yalnız gerçek bir GC prototipi kanıtlayabilir.
- Kalan maliyetin çareleri T-B ayırıcısında (K-108): satır içi sık yol, bırakma sırası, tembel bırakma.

**Sonuçlar.**
- Nesne başlığındaki sayaç kelimesi bayrak bitleri taşıyacak, TypeDesc'e "döngülü olabilir" bayrağı girecek (mekanizma
  ayrıntısı ADR-5, önerildi).
- Toplayıcı alanları TypeDesc'in alan tablolarıyla gezer; drop fonksiyonları değişmez.

---

## ADR-2: Isolate'ler ayrı yığınlara sahip, aralarında veri kopyayla geçer (2026-12-20)

**Durum:** kabul (K-96). Ayrıntıların bir kısmı önerildi (ADR-6).

**Bağlam.** Isolate = OS thread; normal RC atomik değil. Panic yalnız kendi isolate'ini öldürür ve isolate'in belleği toptan
bırakılır. Eski move tasarımı (yalnız kökte `rc == 1` kontrolü) iki noktada bozuktu:
1. Taşınan nesne fiziksel olarak gönderenin bölgesinde kalır; gönderen ölüp belleğini toptan bırakınca alıcının elinde
   bırakılmış bellek kalır.
2. Kök tekil olsa da iç düğümler gönderende başka referanslarla tutulabilir; o zaman atomik olmayan sayaca iki thread yazar.

**Karar.**
- Her isolate'in kendi yığını (heap) vardır; kilitsiz, yalnız o isolate ayırır ve bırakır. Isolate ölünce yığını toptan bırakılır.
- **Isolate'ler arası gönderimde küçük nesne grafikleri kopyalanır** (Erlang modeli). Gönderen grafiği kompakt bir mesaj
  tamponuna yazar, alıcı kendi yığınına açar. Kopya paylaşımı ve döngüleri korur: elmas biçimli paylaşım paylaşımlı,
  döngü döngü kalır.
- **Büyük tamponlar** (eşik `config.h`'de) yığının sayfalarına değil, ayrı ve sahip bilgisi taşıyan bir listeye ayrılır.
  `move` ile gönderilen ve tekil olan büyük tamponun gövdesi kopyalanmaz, sahipliği devredilir (ağ/dosya tamponları).
- Ölen isolate'in elindeki paylaşılan tutamaçlar (`shared<T>`, kanal, `mutex<T>`, `atomic<T>`) sızmaz. Her isolate bu
  tutamaçlar için yerel bir sayaç tablosu tutar; tutamaç başına yalnız bir atomik pay alınır, ölümde bu paylar düşürülür.
  Ölüm anında tutulan mutex bırakılır ve "zehirli" işaretlenir; sonraki kilit `Result` hatası görür.

**Reddedilen seçenekler.** Grafiği yerinde taşımak (yukarıdaki iki hata). mimalloc yığınları: thread'e bağlılar,
isolate'in OS thread değiştirmesine (ADR-6) izin vermiyorlar; bağımlılık da istenmiyor.

---

## ADR-3: Eşzamanlılık yapılandırılmıştır, green thread'ler kesilebilir (2026-12-20)

**Durum:** kabul (K-97, K-98, K-99). Yazım önerildi (ADR-7).

**Karar.**
- **Stackful green thread**, async/await yok (fonksiyon renklenmesi yok).
- **Yapılandırılmış eşzamanlılık varsayılandır:** başlatılan her green thread ve isolate bir `scope` bloğuna bağlıdır;
  scope, içinde başlatılanların hepsi bitmeden bitmez. Kapsamdan bağımsız başlatma açıkça yazılır (`detached`).
- **Kesme varsayılan açık:** döngü geri dönüşlerinde ve fonksiyon girişlerinde bir bayrak kontrolü yapılır (safepoint).
  CPU yiyen bir green thread diğerlerini aç bırakamaz. `--preempt=off` ile kapanır (performans kipi).
- Green thread kendi isolate'inde kalır (sayaçlar atomik değil). Yük dağıtımı isolate'lerle yapılır.
- **Thread API'si (Go'daki GOMAXPROCS'un karşılığı):** aynı anda çalışan isolate sayısının üst sınırı (varsayılan CPU sayısı),
  varsayılan stack boyutu, kesme açık/kapalı, CPU sayısı, sayaçlar. Bloklanan isolate (kanal, uyku, kilit) çalışma yuvasını
  bırakır; böylece sınır kilitlenmeye (deadlock) yol açmaz.
- Tüm thread'ler uyuyorsa ve bekleyen zamanlayıcı yoksa program "deadlock" tanısıyla durur.

**Düzeltme (2026-12-20).** İlk öneride "scope içindeki çocuklar ebeveynin yerellerini sayaçsız ödünç alabilir" denmişti. Bu
**yanlış**: ebeveyn scope içinde çalışmaya devam eder ve değişkeni yeniden atayarak eski nesneyi bırakabilir; ödünç sarkar.
Doğrusu: başlatma anında yakalanan değerlerin anlık görüntüsü alınır (sayılar kopyalanır, referanslar retain edilir).
Maliyet, başlatma başına yakalanan referans sayısı kadar retain'dir.

**İkinci düzeltme (2026-12-21, K-106).** Hız için: scope içindeki `spawn`'a yakalanan yerel scope bitene kadar ebeveynde de salt-okunurdur; böylece yakalama retain'siz ödünç olur ve güvenlidir (değişken yaşıyor ve yeniden atanamıyor). Anlık görüntü (retain) yalnız `spawn detached` için.

**Panic.** Green thread panic'i kendi isolate'ini öldürür (aynı isolate'teki kardeşleri de). Çocuk isolate'in panic'i ebeveyne
`join()` sonucunda `Result` hatası olarak gelir. Scope içindeki, join edilmemiş ve panic ile ölmüş bir isolate, scope sonunda
ebeveyni de panic ile durdurur (hata sessizce kaybolmaz).

---

## ADR-4: Geliştirici ödünleşimi seçer (2026-12-20)

**Durum:** kabul (K-100)

Tasarımda performans, güvenlik ve konfordan hangisinin önde olacağı konusunda kararsız kalınan yerlerde, ayarlanabiliyorsa
seçimi geliştirici yapar (CLI bayrağı, `config.h` varsayılanı ya da std API). Varsayılan güvenli ve konforlu taraftır.
**Bellek güvenliği hiçbir ayarla kapanmaz** (sınır, null, sıfıra bölme, yığın taşması, isolate yalıtımı).
Örnekler: döngü toplayıcı kipi, kesme açık/kapalı, eşzamanlı isolate sınırı, stack boyutu, büyük tampon eşiği.

---

## ADR-5: RC başlık bitleri ve TypeDesc sürüm 3 (2026-12-20)

**Durum:** önerildi (PLAN.md soru). **Değişti (2026-12-21, K-109):** sayı bit 0–31, aday tampon indeksi bit 32–58; adayken ölen nesne tampondan O(1) çıkar. Retain'de 32 bit taşma panic. Geçici ödünç çiftlerinin release'i aday kaydı yapmaz (arada toplama koştuysa yapar).

- Sayaç kelimesi (i64): bit 63 ölümsüz (bugünkü `rc < 0`), bit 62 adayda (BUFFERED), bit 60–61 toplayıcı rengi,
  bit 59 zayıf referansı var (HAS_WEAK), bit 0–58 sayı. Retain değişmez (`+1`). **Release'te sıfır kontrolü sayı bitlerini
  maskeler** (bir AND komutu, tüm tiplerde). Döngülü tipte release ayrıca, sayı sıfıra inmediyse ve nesne adayda
  değilse aday kaydını çağırır.
- TypeDesc sürüm 3: `reserved` alanı `flags` olur; ilk bayrak "döngülü olabilir".
- Zayıf referans: nesne başına tek "zayıf kutu" (normal RC'li küçük nesne, hedef işaretçisi taşır). Isolate'e yerel
  tablo nesneyi kutuya eşler. Nesne ölünce kutunun hedefi null olur; kutu ölünce tablo kaydı silinir.

---

## ADR-6: Isolate OS thread değiştirebilir; TLS yerine stack tabanı (2026-12-20)

**Durum:** önerildi (PLAN.md soru). **Değişti (2026-12-21, K-107):** bloklayan FFI/I/O ayrı thread'lerde; isolate OS thread değiştirmez, devir yok. Stack tabanından green thread bulma TLS'siz ve JIT'te TLS sorunsuz olduğu için yine önerilir.

**Bağlam (eski).** Bloklayan FFI çağrısı (Go'daki syscall devri) isolate'in diğer green thread'lerini başka bir OS thread'de
sürdürmeyi gerektirir. Üretilen kod C `thread_local` kullanırsa, OS thread değiştiren bir green thread'in çerçevesinde
önbelleklenmiş TLS adresi bayatlar.

**Öneri.**
- Isolate mantıksal bir birimdir (yığın, zamanlayıcı, globaller, toplayıcı, zayıf tablo). Aynı anda tek bir OS thread
  tarafından yürütülür ("yürütme jetonu"). Atomik olmayan RC bu yüzden güvenlidir.
- Green thread stack'leri boyutlarına hizalı mmap bölgeleridir. Geçerli green thread `sp & ~(hizalama-1)` ile bulunur;
  stack tabanında green thread kaydı, oradan isolate işaretçisi okunur. Üretilen kodda ve runtime'da `thread_local` yok.
- Modül globalleri isolate başınadır: `global_load/store` isolate'in global bloğuna ofsetle erişir. Her yeni isolate kendi
  global başlatıcısını koşturur.
- Runtime girişleri için `call_runtime` HIR komutu (K-35) bu fazda gelir; thread ilkelleri onu kullanır.
  **`call_foreign` (FFI) en sonda kalır.**

---

## ADR-7: Thread yazımı ve paylaşım biçimleri (2026-12-20)

**Durum:** önerildi (PLAN.md soru). **Kısmen karara bağlandı (2026-12-21, K-114):** `scope`/`spawn`/`spawn detached` kabul; `task<T>`, `yield` ve `join` YOK (sonuçlar kanalla); döngü değişkeni her tur ayrı; panic yalnız kendi green thread'ini öldürür, scope sonunda yukarı taşınır. Kanal kurma, gönderim, isolate, paylaşım ve std adları (5–10) açık. Aşağıdaki örnekteki `task`/`join`/`isolate<T>` satırları artık geçersiz. **Değişti (2026-12-21, K-116):** `scope`/`spawn` ertelendi; şimdiki model sınıf tabanlı aktörler. Aktör ayrıntıları K-116 ve K-118'de; örnek programlar `pseudo/threads/`.

```
scope {
    spawn { work(items, 0); }                       // green thread; yakalamalar anlık görüntü
    let t : task<int> = spawn { yield sum(part); }; // değer döndüren green thread
    let n : int = t.join();
}                                                    // içinde başlatılanların hepsini bekler
spawn detached { log(msg); }                         // kapsamsız, açık yazım

let ch : channel<Job> = channel<Job>(16);            // tek kanal tipi (yerel ya da isolate'ler arası)
let h : isolate<int> = isolate (data, copy cfg, ch) { yield work(data, cfg, ch); }; // data tüketilir
let r : Result<int> = h.join();                      // çocuk panic'i Error olur
ch.send(job);  ch.send(copy other.job);  ch.send(5); // gönderim tüketir (K-105)
let j : opt<Job> = ch.receive();                     // kapalı ve boşsa null
for (const j : Job in ch) { ... }

let s : shared<Config> = share cfg;                  // kopyalanır, donar; okunur, yazılamaz
let m : mutex<Stats> = mutex(stats);                 // 2.0: yalnız referanssız T
lock (m as st) { st.count += 1; }
let c : atomic<long> = atomic<long>(0);  c.add(1);
let w : weak<Node> = weak(n);  let back : opt<Node> = w.get();
```

- **spawn bloğu:** dış değişkenler okunur ama yeniden atanamaz; değerleri başlatma anında alınır.
- **isolate bloğu:** yalnız yakalama listesindekilere erişir. Ref değerler `move`/`copy` işaretli olmalı; tutamaçlar
  (kanal, shared, mutex, atomic) ve sayılar işaretsiz geçer. Blok içindeki globaller yeni isolate'in globalleridir.
- **channel:** tek tip. Aynı isolate içinde referans geçer (kopya yok); isolate'ler arasında ADR-2'deki kopya.
  `move` gönderenin değişkenini derleme anında kullanılmaz yapar. `copy` gönderende değeri korur.
- **shared<T>:** grafik tek bir kompakt bloğa kopyalanır ve donar; blok tek atomik sayaç taşır. Alan okuması string ise
  normal string olarak kullanılabilir (string retain/release'inin ölümsüz dalı bloğu sayar; normal nesnelere maliyet yok).
  Diğer referans alanlar `shared<U>` olarak okunur; yerel değer için `copy`.
- **mutex<T>:** 2.0'da yalnız referans içermeyen T (sayılar ve onların struct'ları). Referanslı yapıların kilitli
  paylaşımı (kopyayla giriş/çıkış kuralı) PLAN'a ertelenir. Yazılabilir karmaşık paylaşım için öneri: sahip isolate + kanal.
- **atomic<T>:** tam sayı, bool ve `decimal` için; `load/store/add/sub/compareExchange`.
- **std modülleri:** `thread` (`sleep`, `yieldNow`, `cpuCount`, `setMaxRunning`, `maxRunning`, `setStackKb`,
  `setPreemption`, `isolateId`, `taskCount`), `memory` (`collectCycles`, `setCycleMode`, `cycleStats`).

---

## ADR-8: Safepoint yoklaması ve ödünç güvenliği (2026-12-21)

**Durum:** kabul (K-103)

**Bağlam.** Aynı isolate'teki green thread'ler nesneleri paylaşır, sayaçlar atomik değildir; kardeş thread yalnız safepoint'te araya
girebilir. Soru: alan üzerinden okunmuş ödünç bir değer, safepoint'te kardeşin yaptığı yeniden atama + bırakma ile sarkabilir mi?

**Karar.** Sarkamaz, çünkü:
- Safepoint yalnız fonksiyon girişi ve döngü geri dönüşündedir; asenkron (sinyalle) kesme yoktur.
- Girişe ancak çağrıyla varılır; alan/eleman/parametreden gelen ödünç değer çağrı boyunca zaten retain edilir (sahiplik kuralı 1–2).
- Geri dönüşü hiçbir geçici aşmaz; bloklar arası değer `$değişken`'e yazılırken retain edilir (kural 6).

**LLVM modeli.** `load volatile` bayrak (LICM döngü dışına çıkaramaz) + soğuk dalda opak `rt_yield_preempted` çağrısı.
Bu çağrı MemorySSA'da her kaçmış belleğe yazma sayılır: GVN alan değerini yoklamanın üstünden aktaramaz, LICM alan yüklemesini
yoklamalı döngüden çıkaramaz. Engeli sessizce kaldıracak şeyler yasaktır: paylaşılan belleğe `noalias` parametre, yoklamalı
fonksiyona `readonly/readnone/nosync/nofree`, yield'e `memory(none)/inaccessiblememonly`, değişebilen alana `!invariant.load`,
satır içine alınmış (opak olmayan) bağlam değiştirme. rc-opt safepoint'i çağrı gibi engel sayar.

**Bedel.** Aynı engel döngü vektörleştirmesini ve alan yüklemesinin döngü dışına çıkarılmasını önler. Çaresi (ölçümden sonra):
sayılı döngüyü N'lik parçalara bölüp yoklamayı dış döngüye koymak (N `config.h`'de); kesme gecikmesi N tur artar.

**Reddedilen seçenekler.** Her alan okumasında retain (gereksiz maliyet); alanları da salt-okunur saymak (konforu boşuna bozar);
sinyalle asenkron kesme (Go 1.14 modeli; ödünç güvenliğini ve RC kurallarını bozar).

## ADR-9: Green thread'ler çekirdeklere dağılır; yığın thread'e aittir (2026-12-22)

**Durum:** kabul (K-124). Değiştirdikleri: ADR-6 ve K-84/K-18'in "nesneler isolate'e ait, isolate = OS thread" kısmı.

**Bağlam.** K-120/7 Go gibi M:N zamanlama ister: green thread'ler OS thread'ler arasında göçer. Bugünkü yığın, ölü nesne listesi, döngü
toplayıcı durumu ve `rt_cc_epoch` bütün green thread'lerde ortaktır; iki çekirdekte yarış olur. Dil ise yazılabilir nesnenin iki
thread'de birden bulunmasına izin vermez (taşı, kopyala, dondur, kilitle). Yığını da aynı sınırdan bölmek doğal.

**Karar.**
1. **Yığın green thread'e aittir** (geri çağrı grubu tek yığın paylaşır; aynı anda yalnız batonu tutan koşar). Yığınla birlikte gidenler:
   canlı sayacı, ölü nesne listesi, toplayıcı durumu, epoch, "toplama bekliyor" bayrağı. Thread göçerken yığını onunla gider. Ayırma,
   bırakma ve toplama kilitsizdir; toplama yalnız o thread'i durdurur. K-113'ün "yığını gez" yöntemi aynen kalır.
2. **Uzak bırakma.** Taşınan blok gönderenin sayfasında kalır. `heapFree` sayfanın sahibini kendi yığınıyla karşılaştırır; farklıysa blok
   sayfanın atomik uzak listesine itilir, sahibi yavaş yolda toplar. Biten thread'in canlı bloklu sayfaları öksüz kalır: uzak liste başına
   ÖKSÜZ işareti konur, son bloğu bırakan sayfayı havuza verir.
   Hızlı yol tek karşılaştırmadır: sayfanın `partialOwner` alanı, sayfa sahibinin "yeri var" listesindeyken sahibi, değilse null'dur; "küçük blok,
   benim, sayfa listede" sorularını birlikte cevaplar.
3. **Büyük bloklar (> 32 KiB)** sahibin ayrı bir listesinde, süreç kilidi altında durur (uygulamada değişti: sahipsiz olsalardı yığın gezintisi büyük
   nesneleri bulamazdı). Kim bırakırsa listeden çıkarıp doğrudan geri verir.
4. **TAŞINDI biti** (sayaç kelimesi, bit 58; sayaç 58 bit). Gönderim denetimi zaten her düğümü geziyor, biti o koyar. Sahip yığının gezintisi bu
   nesneleri atlar (başka thread kullanıyor olabilir). TAŞINDI ya da büyük bir nesne aday olursa bit yerine toplayan thread'in açık aday
   kümesine girer, ölünce kümeden çıkar. Bedel yalnız taşınmış nesnede.
5. **`shared<T>` grup sayaçlıdır.** Dondurma grafiğin düğümlerini bir gruba yazar; her düğümün sayaç kelimesi `işaret biti | grup adresi` olur.
   Retain/release grubun tek atomik sayacını değiştirir, sıfırda grup toptan bırakılır (donmuş döngüler de sızmaz). String'in retain/release'i
   bugün de `rc < 0` dalını taşıyor; soğuk dal ölümsüz (-1) ile grubu ayırır, normal string'e ek maliyet yok.
   Obj ve dizide `rc < 0` dalı yalnız programda `share` edilebilen tiplere üretilir: frontend her `shared<T>` için T'den ulaşılan heap tiplerini
   HIR modülünde "paylaşılabilir" diye işaretler, Lower yalnız onların retain/release'ine string'deki dalı koyar. `share` geçmeyen program bir
   komut bile ödemez; `shared` bilgisinin HIR tiplerine ve jeneriklere taşınması gerekmez.
6. **Kanal, mutex, atomic** C++ runtime nesneleridir: süreç yığınında, TypeDesc'te tutamaç bayrağıyla. Tipleri derlemede bellidir, bu yüzden
   retain/release'leri dalsız atomiktir. `atomic<T>` işlemleri LLVM atomik komutlarıdır. Tek istisna `atomic<decimal>`: 16 bayt için
   her x86-64'te bulunan bir komut olmadığından tutamacın içindeki kilitle çalışır (`docs/research/decimal-slots.md`). Döngü toplayıcı tutamacın içine bakmaz: kendisini
   taşıyan alınmamış mesajlı bir kanal program sonuna kadar kalır (bilinen sınır).
   **String sınırda** (K-126): gönderilen, spawn'a verilen, mutex'e giren ya da çıkan string'in sayacı 1 ise taşınır, değilse kopyalanır; ölümsüz
   ve donmuş string olduğu gibi geçer. Hesaplanmış `const` string global, başlatıcısı bitince ölümsüz olur, program sonunda bırakılır.
7. **`mutex<T>` içi.** Korunan veriye giren her değer yeni ya da kopyadır (K-121/13 katı kuralı bu yüzden kalır) ve **girdiği noktada** gönderim
   denetiminden geçer: yalnız yeni gelen alt graf TAŞINDI ve KORUNAN (bit 57) olur, paylaşılan string'leri ayrılır. Dışarı çıkan string **çıktığı
   noktada** kopyalanır. Kilidi açmak veriyi gezmez: maliyeti içerideki verinin boyuna bağlı olamaz (ilk uygulama geziyordu; 40 bin elemanlı
   tabloya ekleme 0,05 s yerine 6,16 s sürdü). KORUNAN aday, tutulan mutex'in kümesine yazılır; iç içe kilitte içteki kilit açılmadan toplanır.
8. **Zamanlayıcı (2026-12-22'de yenilendi).** İşçi sayısı = süreç afinitesindeki çekirdek. Bütün green thread'ler eşittir, `main` de göçer; işletim
   sisteminin ana thread'i yalnızca ilk işçidir (ilk hâl `main`'i kendi OS thread'ine bağlıyordu: `main` ile her mesajlaşma futex uyandırması öderdi).
   Diğer işçiler ilk `spawn`'da başlar; thread kullanmayan program bir şey ödemez. Tek işçi = bugünkü belirlenimli davranış.
   - Her işçinin kendi OS yığınında bir **zamanlayıcı döngüsü** vardır. Green thread bırakırken döngüye geçer; "hazır kuyruğuna koy / park et / uyut /
     yok et" işini döngü, bağlam saklandıktan **sonra** yapar. Böylece bağlamı saklanmamış thread hiçbir zaman görünür olmaz, biten thread'in yığını
     hemen geri verilir.
   - Thread kaydı ve yığını havuzlanır, bellekten hiç silinmez (tip kararlı): geç kalan bir unpark en kötü ihtimalle boş bir uyandırma verir;
     bekleyenler koşullarına hep döngüde bakar.
   - Geri çağrı grubunun üyeleri belleği paylaşır; batonu olmayan hazır üye çalıştırma kuyruğuna girmez, grubun kendi listesinde bekler.
9. **Zayıf referans:** taşınan nesneyi gösteren weak kutular taşıma anında null olur.
10. **Panic temizliği:** ölen thread'in yığınındaki TAŞINMAMIŞ nesneler toptan bırakılır, tuttukları taşınmış/donmuş/tutamaç referansları bir azaltılır.
    (S-2f: kanal/mutex/atomic ve `shared<>` struct/dizi yerelleri thread kaydındaki listede izlenir, `runtime/held.cpp`; kalanlar K-127.)
    Yalnız yığında (stack) duran taşınmış nesne, donmuş değer ve tutamaç referansı sızabilir (çözme yok, K-86, K-127). Tutulan mutex'in kilit
    bloğundaki referansı bilinir ve bırakılır.

**Ölçüm (prototip, i5-10200H, 4 fiziksel çekirdek, Release, `taskset -c 2`, 9 koşu medyanı).** Yığın işaretçisi ve canlı sayacı thread kaydında, her
bırakmada sahip karşılaştırması var: 13 thread'siz bench −%1,4 … +%1,7 (binary_trees +1,5, tree_build +1,4, tree_parse −1,4, string_build +1,7). En
küçük süreler −%1,3 … +%1,2. sqttest 1502/0. Yalıtık ayırıcı denemesi (thread başına yığın, ağaç kur/yık): 2 thread 1,86×, 4 thread 4,05×; 4'ün
üstü hızlandırmıyor (fiziksel çekirdek sayısı). Prototip epoch/toplayıcı taşınmasını, uzak listeyi ve zamanlayıcıyı **içermez**.

**Ölçüm (S-2b uygulaması, aynı makine, `9436c45`'e göre, 22 thread'siz bench, 9 koşu medyanı, dönüşümlü).** İlk hâl kapıyı geçemedi (list_churn +%6,7;
sınıf, "listede mi" ve sahip ayrı ayrı denetleniyordu). `partialOwner` ile −%3,3 … +%1,7 (en kötüsü integer_text; list_churn −0,4, tree_build −1,5).

**Reddedilenler.** İşçi başına yığın (göç eden thread'in nesneleri birkaç yığına dağılır, toplayıcı dünyayı durdurmak ya da pahalı tamponlu aday
listesine dönmek zorunda kalır); bütün sayaçları atomik yapmak (her retain/release pahalanır); gönderimde her zaman kopya (90 ns yerine 100 µs'ler).

**Bedel.** Thread başına en az birkaç sayfa bellek; çok sayıda küçük thread'de bellek artar (100 bin thread için ayar şimdilik yok, K-120/20).
