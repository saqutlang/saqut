# S-2d: thread'ler çekirdeklere dağılır (refs #321)

Önce oku: `CLAUDE.md`, `docs/STYLE.md`, `docs/ADR.md` ADR-9 (8. madde yenilendi), `DECISIONS.md` K-120, K-121, K-124–K-127, `REPORT-T.md` "S-2c" ve
"S-2c düzeltmeleri". Kod: `src/runtime/{scheduler,callback,blocking,sysmon,context,isolate,thread,unwind,mutex,channel,handle,transfer,cycles}.cpp`.
Dil davranışı değişmez. Sıra: 1 → 6, her biri ayrı commit; ağaç her commit'te bütün testleri geçer.

## 1. Tek işçiyle yeni yapı (davranış aynı)
- İşçi başına zamanlayıcı döngüsü (ADR-9/8). `contextSwitch` yalnız thread ↔ döngü arasındadır. `zombies` kalkar.
- `isolate->current` yerine `currentThread()` (yığın işaretçisinden). İşçi, thread kaydındaki `worker` alanından bulunur; onu döngü yazar.
- Park protokolü: kayıtta atomik durum + atomik uyandırma belirteci. Thread "park" isteğiyle döngüye geçer; döngü Running→Parked yazar, **sonra** belirtece
  yeniden bakar. Unpark önce belirteci koyar, sonra Parked→Ready dener. İki tarafın da neden kaybedemeyeceğini yorumda iki cümleyle yaz.
- `waiting`/`blocked` listeleri numara yerine (kayıt, numara) tutar; kayıt tip kararlı olduğundan kilitsiz bakılabilir. `isolate->threads` her spawn'da
  sonsuza dek büyümesin (bugün büyüyor).
- Sleeper'lar yığın ağacı (en erken önce). `takeReady`'nin `mayRun` taraması kalkar (ADR-9/8 baton kuralı).
- Panic'te `unparkAllThreads` kalkar: yalnız ölen thread'in tuttuğu mutex'lerin bekleyenleri ve ona `join` edenler uyanır.
- Thread kaydı ve yığın havuzu: dönen yığının sayfaları `madvise` ile bırakılır; 10 bin thread bitince RSS düşer.

## 2. Süreç geneli durum
- `transfer.cpp`'deki `gVisited`/`gSharedStrings` belleğe (Memory) taşınır. `gHandles` kilidi, `gSharedLists`, `retiredLive`, `memories`, `gStats`, `gPollCount`
  ve bütün diğer global'leri tek tek listele: korunuyor mu, nasıl. Listeyi rapora koy.
- `gStacks` sinyal işleyicide okunuyor: yerine işleyici, çalışan işçinin şu anki thread'ine bakar. `sigaltstack` işçi başınadır.
- Bağlam değişimi boyunca `thread_local` ya da `errno` adresi saklanmaz (derleyici adresi önbelleğe alabilir). `std::mutex` tutarken park edilmez.
- Blocking havuzu bitince doğrudan unpark eder; döngü uykusu futex ya da koşul değişkeni.

## 3. Çok işçi
- Önce en basit doğru hâl: tek kilitli ortak kuyruk. Bunu testlerle sağlamlaştırıp commit'le. **Sonra** işçi başına kuyruk + çalma, ancak 6'daki ölçüm
  gerektiriyorsa.
- İşçi sayısı: `SAQUT_WORKERS=n` ortam değişkeni (test ve bench için), yoksa afinitedeki çekirdek; `setMaxRunning(n)` çalışırken azaltıp artırır.
  `SAQUT_SCHED_SEED` tek işçi demektir.
- Uyandırma: hazır iş çıkınca ve uyuyan işçi varsa bir işçi uyandırılır; iki thread'in karşılıklı mesajlaşması her adımda işçi uyandırmamalı
  (kısa süre dönen işçi ya da "sıradaki" yuvası).
- Kilitlenme tanısı: çalışan, hazır, uyuyan ve blocking thread sayısı sıfır ve bekleyen geri çağrı yoksa. Yanlış alarm da kaçırma da olmamalı.
- Program sonu: `main` başka işçide bitebilir; dönüş yine sürecin ilk OS thread'inde olur (host yığını). `main`'in panic'i ve `_exit` sırasında öbür
  işçiler çalışıyor olabilir; `stdout` yazılmış hâlde kalmalı.
- `print` satırı bölünmez (metin ve satır sonu tek yazma).

## 4. Testler
- `sqttest` thread kullanan her programı iki kez koşar: tek işçi (çıktı bugünkü gibi birebir) ve 4 işçi. Sırası dilde garanti olmayan programa
  `// ANY_ORDER` yönergesi konur: 4 işçide satırlar sırasız karşılaştırılır, tek işçide **yine birebir**. Yönerge koyduğun her testi nedeniyle raporda listele;
  başka gevşetme yok.
- Yük (`scripts/thread_stress.sh`, işçi 1, 2, 4, 8 ile 50'şer tekrar, Release ve ASan): 200 thread × 1000 mesaj (kapasite 0, 1, 64); 200 × 1000 mutex ve atomic;
  10 bin kısa thread; panic'leyen 1000 thread; ağ hâlinde taşınan graflar (her thread alır, değiştirir, yollar); donmuş grafı son bırakanın başka thread olması;
  `onMessage` grubu yük altında; `sleep` + `close` yarışı; kapanan kanala park etmiş gönderenler; iç içe `lock`; dolu/boş kanalda kilitlenme tanısı.
- Her koşu zaman sınırlı; takılan ya da çöken tek koşu bile hatadır ve nedeni bulunur. "Ara sıra oluyor" diye bırakılmaz.

## 5. Mutasyonlar (223'ten)
Belirtece yeniden bakmama; döngü yerine thread'in kendini geçişten önce kuyruğa koyması; baton denetimi yok; işçi uyandırma yok; `gVisited` ortak. Her biri
yük testinde ya da sqttest'te yakalanmalı.

## 6. Ölçüm
- `bench/par_compute.sqt` (ayırmasız), `bench/par_tree.sqt` (ağaç kur/yık), `bench/par_pipeline.sqt` (kanal zinciri), `bench/par_shared.sqt`, `bench/par_lock.sqt`,
  `bench/par_spawn.sqt`; `scripts/scale_bench.py` işçi 1/2/4/8 ile tablo. Hedef: compute ve tree 4 işçide ≥ 3,5×. Tutmazsa `perf` ile darboğazı göster.
- İki thread arası karşılıklı mesaj (kapasite 0): tek işçide bugünkü süre +%20'yi aşmasın; 4 işçide ≤ 1 µs hedef. Aşarsa sayısıyla yaz.
- `scripts/gate_bench.py <eski Release ikilisi> build-release/saqut 9`: thread'siz bench'lerde en çok +%3. `scripts/send_bench.py` önce/sonra.

## Kurallar
`NEXT-MISSION-S2C.md` "Kurallar" bölümü aynen geçerli (push yok, açık yolla `git add`, kişisel bilgi yok, koşulmayan "koşulmadı"). Ortalama 400 satırı aşan
dosya yazma. TSan derlemesi bu görevde yok (S-2e). Rapor: `REPORT-T.md` "FAZ S-2d".
