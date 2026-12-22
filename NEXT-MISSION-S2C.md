# S-2c: çok çekirdeğe hazır paylaşım (refs #321)

Hâlâ tek OS thread koşar; amaç, S-2d thread'leri çekirdeklere dağıttığında paylaşılan hiçbir sayacın ya da verinin yarışmamasıdır.

Önce oku: `CLAUDE.md`, `docs/STYLE.md`, `docs/ADR.md` ADR-9, `DECISIONS.md` K-120, K-121, K-124, K-125, K-126, `REPORT-T.md` "FAZ S-2".
Kod: `src/runtime/{rt.h,rt.cpp,memory.*,heap.*,transfer.cpp,cycles.cpp,isolate.*,scheduler.cpp,thread.cpp,callback.cpp}`, `std/channel.sqt`,
`std/sync.sqt`, `src/heavyir/Lower.cpp` (`retain`/`release`), `src/compiler/HirEmitter{Rc,Thread,Sync,Callback,Global}.cpp`.

Dil davranışı, iletiler ve mevcut testler aynen kalır. Üç parça, her biri ayrı commit; parçalar arasında durma.

## 1. Tutamaçlar ve string sınırı (ADR-9/6)
- Kanal, mutex, atomic: C++ runtime nesnesi (yeni dosyalar: `src/runtime/channel.cpp`, `sync.cpp`), süreç yığınında (thread yığınında değil), kendi iç
  kilidiyle. Mevcut algoritma (bekleyen sırası, kapasite 0 buluşması, `close`, ölü thread'i atlama, zehirli mutex) aynen taşınır. Değer 64 bitlik
  yuvada durur; runtime elemanın referans olup olmadığını bilir, kanal ölünce alınmamış değerleri bırakır.
- TypeDesc'e tutamaç bayrağı (sürüm artar); `isHandle`'daki ad taraması silinir. Retain/release atomik; sıfırda nesneyi son bırakan yok eder.
  Sızıntı sayacına süreç geneli atomik bir sayaçla katılır.
- `atomic<T>` işlemleri LLVM atomikleri (seq_cst). `add`/`sub` taşma davranışı bugünkü gibi kalır (debug'da panic): karşılaştır-değiştir döngüsü.
- Park/unpark: "koşula bak, park et" ile "unpark" arasında uyandırma kaybolmamalı; iç kilit bırakılmadan park edilmez. Bugünkü `unparkToken` bunu tek
  thread'de sağlıyor; S-2d'de de geçerli kalacak biçimde yaz, nedenini yorumda bir cümleyle belirt.
- String sınırı: K-126/2 ve /3. `send(string)`, `opt<string>`, spawn argümanı, mutex'in ilk değeri, `unlock`'ta yazılan değer, kilitten çıkan string.
- Mutex içeriği ADR-9/7: giren değer gönderim denetiminden geçer (TAŞINDI + KORUNAN).
- `rt_cc_candidate`'taki sayfa sahibi denetimi kalkar; başka thread'in TAŞINMAMIŞ nesnesine rastlanmadığı `gChecks` altında doğrulanır.

## 2. `shared<T>` grup sayacı (ADR-9/5)
- HIR modülünde "paylaşılabilir" tip işareti (metin biçimi, ayrıştırıcı, yazıcı, doğrulayıcı, belge `docs/heavyir-lowering.md`). Kaynağı: programdaki her
  `shared<T>` ve `share` için T'den ulaşılan heap tipleri (dizi elemanları, struct alanları, opt içleri); jenerik örnekler dahil.
- Dondurma: grafiğin her düğümü ve string'i `işaret biti | grup adresi`. Grup kaydı atomik sayaç + kök. Sıfırda bütün düğümler yürünüp bırakılır; tuttukları
  tutamaçlar ve ölümsüzler doğru sayılır. Grubu son bırakan thread başka thread'in sayfalarını uzaktan bırakır.
- Donmuş grafın içinden alınan alt düğüm ya da string grubu yaşatır. `copy` donmuş grafı yazılabilir kopyalar. Zaten donmuş bir grafı içeren yeni graf
  `share`/`move` edilebilir (içteki kendi grubunda kalır).
- `RC_FROZEN` biti artık gerekmiyorsa kaldır; KORUNAN (ADR-9/7) o biti kullanır.
- Kanıt: `share` geçmeyen bir programın üretilen LLVM'i bu parçadan önce ve sonra **aynı** (bench dosyalarında `diff`).

## 3. Panic temizliği (ADR-9/10)
- Ölen thread'in yığınındaki TAŞINMAMIŞ nesneler toptan bırakılır; tuttukları taşınmış, donmuş ve tutamaç referansları bir azaltılır. Geri çağrı grubu yığınını
  paylaşıyorsa temizlik grubun son üyesi ölünce yapılır.
- Yalnız yığında (stack) duran taşınmış nesne sızabilir; başka sızıntı kabul edilmez.

## Kırma testleri (en az; hepsi Release, Debug ve ASan)
- Tutamaç: kanal içinde kanal, alınmamış mesajla ölen kanal, kapanırken park etmiş gönderen ve alıcı, mutex içinde kanal, struct içinde atomic, ölen
  thread'in tuttuğu mutex, 200 thread × 1000 mesaj (kapasite 0, 1, 64).
- String: iki thread'in tuttuğu aynı string; kilitten çıkıp sahibi değiştikten sonra okunan string; hesaplanmış `const` string'i 100 thread'in okuması;
  boş string; `opt<string>` null.
- Donmuş: donmuş döngü; yalnız iç düğümü ya da yalnız string'i yaşayan graf; 100 bin düğümlü zincir (yığın taşmamalı); dizi içinde dizi; donmuş graf
  içeren yeni graf; gönderenin önce ölmesi; aynı tipin hem donmuş hem normal kullanıldığı döngü.
- Kilit: korunan döngülü yapı, iç içe kilitte aday.
- Panic: 1000 spawn + panic'te bellek sabit kalır (`heapMappedCount` ya da RSS ile), yığın taşmasında da; ölen thread'in gönderdiği değerler alıcıda sağlam.

## Kapı ve doğrulama
- Parça 1 ve 2'den sonra: `python3 scripts/gate_bench.py <eski Release ikilisi> build-release/saqut 9`
  (eski ikili `9436c45`), tek başına koşarken. Hiçbir bench +%3'ü aşmamalı. Aşarsa `perf annotate` ile sıcak yolu bul, en az iki düzeltme dene.
- `scripts/send_bench.py` önce/sonra tablosu: gönderim, mutex ve atomic hızı düşmemeli; düştüyse neden ve sayı.
- Parça sonunda sqttest ve `saqut test`: Debug, Release, ASan; en sonda ctest ve `scripts/tsan_heap_pool.sh`.
- Yeni mutasyonlar (`REPORT-T.md`'deki son numaradan sonra), her biri tek tek koşulur: string kopyası atlanır; tutamaç sayacı düşmez; grup sayacı
  düşmez; panic temizliği atlanır; paylaşılabilir tip kapanışı bir düzey eksik; TAŞINDI biti konmaz; öksüz sayfa bırakılmaz; `partialOwner` sıfırlanmaz.

## Kurallar
- Push yok. `git add` yalnız açık dosya yoluyla. `pseudo/threads/16-send-field.sqt`, `build-experiment/` ve izlenmeyen dosyalara dokunma.
- Commit iletisi kısa, Türkçe, `refs #321` ile biter; ek imza satırı yok. Biçim değişikliği ayrı commit.
- Kod yorumları ve iletiler İngilizce. Kişisel bilgi ve kullanıcı yolu yazma. Mevcut testi gevşetme.
- Makineyi `lscpu`'dan al. Koşulmayanı "koşulmadı" diye yaz.
- Yalnız dil yazımı/davranışı değişecekse ya da kapı iki düzeltmeden sonra da geçilemiyorsa dur; soruyu `PLAN.md`'ye yaz. Diğer her durumda katı olan
  küçük kararı ver, raporda belirt ve sürdür.
- Rapor: `REPORT-T.md` "FAZ S-2c" bölümü ve son iletin.
