# saQut v2: plan

> Planlar, durum ve açık soruların **tek doğruluk kaynağı** bu dosyadır. Kararlar `DECISIONS.md`'de (K-n, L-x.y).
> Kaynaklar (2026-12-18): v2 issue'ları #306–#333, eski `docs/open-questions.md`, `PARKING.md`, `CONFLICTS.md`,
> `INCONSISTENCIES.md` (silindi, git geçmişinde), git geçmişi (`v2` = `ecdf44b`).
> İşaret: **SORU** = karar bekliyor. Karar verilince madde buradan silinir, karar `DECISIONS.md`'ye yazılır.

## 1. Durum (ESKİ, 2026-12-18; güncel sıra 1b'de)

**Backend (bitti):** LightIR, HeavyIR (verifier, parser/printer, indirgeme, Builder API #310), TypeDesc v2, iteratif drop,
rc-opt (blok içi), DWARF (JIT + AOT), lldb testleri, yığın referansları (`stackref`, `bound`), fonksiyon tabloları
(`fntable`, `anyobj`, `call_table`). Deney: runtime bitcode inline (`SAQUT_RUNTIME_BITCODE`, varsayılan kapalı).

**Kalıcı frontend (kod var):** lexer + Pratt ayrıştırıcı + hata toleranslı tanılama (#311), fonksiyon/değişken/aritmetik (#312),
parametreye atama + gölgeleme + `as` kipleri (#332), diziler + `length`/`push`/`T.create`/for-each (#333 kodu, 93a626e),
struct (#315 adım 1–2, 7dbf42e), `opt<T>`, değerli `if`/döngü + `yield`, geç başlatma, `Result`/`?`/`catch`, aşırı yükleme,
switch + enum, modüller (kısmi), değişken sayıda parametre, lambda, class + interface, generics. Pseudo 01–14 geçiyor
(13'teki `Stack.pop()` hariç).

**Son yerel sayılar (yalnız normal derleme):** HIR 387/387, sqt 537/537 (111 program), frontend 206/206 (fuzz 46 500 varyant,
0 ihlal), debug 100/100, Builder 159/159, LIR 15/15. Derleyici mutasyonları 67–95 ve frontend 63–66 tek tek yakalandı.
**Tam mutasyon taraması, ASan ve fuzz bu tur için henüz koşulmadı.**

**Kapalı v2 issue'ları:** #307, #308, #309, #310, #311, #312, #313, #315, #328, #329, #331, #332, #333. **Faz 1 bitti** (v2 = 6c10844; normal + ASan + tüm mutasyon taramaları + fuzz yeşil). #319 (weak) silindi.

## 1b. 2.0'a kalanlar ve 2.0'dan sonrası (2026-12-25; güncel sıra budur)

**beta.2 yayımlandı (2026-12-25):** `v2.0.0-beta.2`, commit `30b4b437`, eklenti 0.2.4. Ölen thread'in sızıntısı, sondaki virgül, `run`/`build` uyarıları ve `saqut docs` düzeltmeleri ondan sonra birleşti.

**beta.3 yayımlandı (2026-12-26):** `extern` ile C kütüphaneleri, `sqlite`, `openssl`, `zlib`, `Error` alanları, `build --cpu`. `v2.0.0-beta.3`, commit `ba849108`, eklenti 0.2.5; paket GitHub'da derlendi, temiz ortamda denendi.

**rc.1 yayımlandı (2026-12-26):** `v2.0.0-rc.1`, commit `e3d73ff3`, eklenti 0.2.5; beta.3 üstüne yalnız düzeltmeler ve `check`'in yeni hâli (K-182). GitHub'da release, ASan, TSan ve işlemci denetimleri temiz.
**2.0.0 yayımlandı (2026-12-27):** `v2.0.0`, commit `ccfae752`, eklenti 0.2.5; asıl sürüm (ön sürüm değil). Aynı commit'te release, ASan, TSan, işlemci ve paket denetimleri temiz; paket altı temiz imajda denendi. Sırada 2.1.
**rc'ye girmeyen, 2.0'dan sonraya kalan:** yığın taşmasında taşan fonksiyonun adı ve satırı (seçenek: derlenen modüle yalnız veri olan `{fonksiyon başı, boyu, dosya, satır}` tablosu; JIT ve AOT ayrı ister); std struct'larının iç alanlarını tamamlama ve `saqut docs`'ta gizlemek (struct'ta `private` yok); `MapIterator` panic'lerinin std satırını göstermesi. `deserialize<Error>` dilin `Result<Error>` kuralı gereği hata sayılır, böyle kalıyor.

**GitHub'daki mutasyon taraması (2026-12-26):** dört parça 6 saat sınırını aşıp kesiliyordu, sonuç hiç alınmamıştı. On parçaya bölündü. 45 numara iki kez koşuyordu (kalktı); `extern`'inkiler (1070–1130), 920–936, 1027–1030 ve `runtime_mutation.sh` hiç koşmuyordu (eklendi). İlk tam sonuç (`ba849108`): 754 mutasyondan 744'ü yakalandı; kaçan 10'u (986–992, 994–996) HTTP istemcisi ve akışıydı: tam `http.py` onları yalnız `build` ile sınıyor, mutasyon ise yalnız `run`'ın runtime'ında var. Tarama artık bu ikisini `run -O0` ile koşar, onu da yakalanıyor. Aynı koşudaki runtime mutasyonları da yakalandı.

**2.0'dan önce yapılıyor (`docs/research/etki-analizi.md`'den):** işlemci hedefi (K-167, `islemci` dalı), `Error` alanları (K-169, `hata-bilgisi` dalı).
**`Error`'dan kalan (küçük, 2026-12-25):** hata ayıklayıcı düzeldi, `deserialize<Error>` böyle kalıyor (rc.1); `docs/site/errors.md`'ye elle eklenen bölüm siteye de geçmeli. `?` hatanın kopyasını verir: özgün nesnenin iletisi sonradan değişirse yukarı giden görmez (mimar: kabul).
**FFI'den önceki sorular:** büyük yığın ve `build`'in kütüphane listesi kapandı (K-170, ikisi de evet). Açık: `saqut run`'da paketteki eski `libstdc++` C++ kütüphanelerini açtırmıyor (zlib, OpenSSL, SQLite, SDL3 C'dir, etkilenmez).

**2.0'dan hemen sonra** (güncel öncelik en alttaki "Kullanıcının öncelikleri" bölümünde; buradaki sıra eski, ayrıntılar geçerli) (sıra mimarın önerisi, kararlar kullanıcının; ayrıntı aynı adlı maddelerde):
1. **FFI** (K-162, K-163, K-164, K-166): önce "Kılavuz yazılırken çıkan boşluklar" kullanıcıyla kapanır. Dilim 1: `extern` bloğu, arama, yükleme, çağrı. Dilim 2: `handle`, kapatıcı, sahiplik, 10 ms gözcüsü, `optional`. Sonra başka bir ajan zlib ile sınar; ardından SQLite ve SDL3. Nerede ne ölür: `docs/FAILURES.md`.
2. **MCP sunucusu (2.1).**
3. `defer` (2.1 önerisi).
   **Terminal ekranı (2.1, K-178; `tui` dalı):** 1) çizim, klavye, fare, boyut değişimi, terminali her durumda geri verme; 2) klasör ve dosyanın sınıf/fonksiyonları (`saqut lsp`'den); 3) komutlar: `run`, `build`, `bench`, `check`; 4) çalışan programın bellek, işlemci ve thread ölçüleri (`/proc`). 2.0'dan sonra, ayrı iş: son 30 `extern` çağrısı (runtime yalnız `--tui` verilince kaydeder, verilmezse üretilen kod aynı kalır), ekranın `saqut` komutuna bağlanması ve açılış süresinin ölçülmesi. **Durum (2026-12-26):** 1–4 bitti, ekran `v2`'de (K-185; `tools/tui/`, `tests/tui.sh`); laboratuvar ve `bench --runs` `tui` dalında bekliyor; 2.0.0 çıkınca birleşir. Açılış `run -O0` ile 1,05 s, `build` ile derlenmişi 0,05 s (makine doluyken, 5 koşunun ortancası): pakete derlenmiş program girer. Terminali geri veren üst süreç işini `saqut` üstlenir, bugünkü `sh` başlatıcısı ve `setsid`/`stdbuf`/`kill` bağımlılığı kalkar.
   **Ekranı yazarken çıkan std eksikleri:** (1) bitti 2026-12-28: işçi beklemeye geçerken `print` tamponu boşaltılır; (2) stdin'in terminal olup olmadığı sorulamaz (`isTTY` yalnız stdout); (3) süreç grubu açılamaz, gruba sinyal gönderilemez; (4) derleyici hangi LLVM ile derlendiğini söylemez.
   **Laboratuvar (2.1, K-179; `laboratuvar` dalı):** 1) çağrı ağacı ve sayılar, dosyaya rapor; 2) beklemeler: kanal başına sayı ve süre, en uzun 30 bekleme, pencere (1 sn / 10 sn / 1 dk) ve eşik; 3) thread yöneticisinin karnesi: sıra bekleme, iş varken boş duran çekirdek; 4) `extern` ve RC sıklığı; 5) ekran (`tui` dalıyla birleşir); 6) çalıştırmadan bulunanlar: tanrısal dosyalar, kullanılmayan fonksiyonlar. Açılış menüsü K-180'de; ekranın adımları: menü ve renkler, sonra `saqut` komutuna bağlama. *Açık soru:* ölçümü menüsüz başlatan komutun yazımı kullanıcıdadır.
   *1.–6. adım yazıldı (`saqut lab`, `tests/lab.sh`; 2. adımda pencere verisi saniyelik tutulur, rapora toplam ve en yoğun saniye yazılır); açık:* komutun yazımı; `fib(35)` ölçümlü 262 ms (ölçümsüz 30 ms), süre çoğunlukla iki zaman okuması; sürüm paketi `libsaqutrt-lab.a`yı taşır; SIGTERM, SIGINT, SIGHUP ve SIGQUIT ile bitirilen programdan rapor çıkar, SIGKILL ile öldürülenden çıkamaz. RC sayıları yalnız üretilen kodun sayılarıdır, runtime'ın kendi artırıp azalttıkları sayılmaz; ayırmalar satır içine alınan fonksiyonda çağırana yazılır; `join` dilde olmadığından testi yok. Ekranın canlı verisi (`--live`, docs/research/lab-live.md) yazıldı; ekran (Profiling sayfası) da yazıldı. 6. adım: çalıştırmadan bulunanlar `src/lab/Findings.cpp` (rapor sonu ve ekranda `Code` sekmesi). Sınırlar: yalnız birbirini çağıran iki fonksiyon bulunmaz; `public toString()` hiç listelenmez (dil kendisi çağırabilir); `docs/site/lab.md` elle yazıldı, site reposuna taşınmazsa `scripts/update-docs.sh` siler.
   **Test aracı (2.1, K-183; kod yok):**
   ```
   int divide(a : int, b : int) { … }

   test "divide" {
       expectEqual(divide(6, 3), 2);
       expectPanic(void() { divide(1, 0); });
   }
   ```
   - **Yer:** kaynağın en altındaki `test "ad" { }` ya da yanındaki `x.test.sqt`; `saqut test x.sqt` ikisini de bulur. `x.test.sqt`, `x.sqt`'nin export edilmeyen fonksiyonlarını da görür. İçe aktarılan dosyaların testleri koşmaz, onlar yalnız denetlenir. `test` yalnız dosyanın üst düzeyinde, ardından metin gelince özeldir; `test` adlı değişken ve fonksiyonlar bozulmaz (aynı yol `bench "ad" { }` için de açık, öneri).
   - **Beklentiler:** `expectEqual`, `expectError` (`Result`), `expectPanic`, süre sınırlı `expectReceive` (kanal). Düşen beklenti yeri, bekleneni ve geleni yazar; değerler `toString()` ile, struct ve sınıf için alan alan (K-90 bugün metin üretmiyor, burada gerekir).
   - **Dışarısı kapalı:** `extern`, dosya, ağ, süreç, ortam değişkeni, stdin. Dokunan test düşer ve hangi çağrıyı hangi satırda yaptığını söyler. `print` açıktır, yalnız düşen testin çıktısı gösterilir (öneri). Sonuç: `openssl`/`zlib` ile hesap yapan kod da testte koşmaz (kural böyle; istenirse sonra açılır).
   - **Her test kendi sürecinde (mimar; "her test kendi thread'inde" önerisinin yerine):** spawn edilen koddan sıradan globallere erişim derleme hatasıdır (K-120/15), yani thread'de koşan test global kullanan fonksiyonu çağıramazdı; bir testin değiştirdiği global öbürüne de geçerdi. Bir kez derlenir, thread yöneticisi başlamadan `fork` edilir: globaller temiz başlar, sonsuz döngü ve deadlock süreyle kesilir, yığın taşması yalnız o testi düşürür.
   - **`run`:** testler `main`'den önce koşar, toplam süre sınırı vardır (öneri 1 sn), geçerse sessizdir. Bedeli: test kodu her `run`'da derlenir; ölçülmeden açılmaz.
   - **Etkileri:** formatter, LSP (belge simgesi, blok içinde tamamlama), `check` (test bloklarını da denetler), `ir`, hata ayıklayıcı ve eklentinin renkleri bloğu tanımalı; yalnız testin kullandığı `import`, `build`'de uyarı vermemeli.
   - **Açık (kullanıcıya):** blokta aynı imzayla yazılan `writeFile` gerçeğinin yerine geçsin mi? Kullanıcı fikri önerdi, aynı mesajda "çok zorlama, unut" dedi. Her test ayrı süreçte olunca karışma derdi kalkar, yapılabilir hâle gelir. İlk sürüme girmez.
   **Linter (2.1, K-183; üç kural `check`'te yazıldı, `let x = f() catch …` kuralı yazılmadı, düzeltme tuşu yok):** ilk kurallar: hiç okunmayan yerel, boşuna `let x = f() catch …`, kullanılmayan `import`, erişilemeyen kod. Uyarıdır, `run`'ı durdurmaz; `check` ve editör gösterir, düzeltmesi editörde tek tuş. Adı `_` ile başlayan sayılmaz (öneri). Ayrı komuttur: `saqut lint` (K-186); buradaki dört kural `check`'in uyarısıdır, `lint`'in kuralları planlanacak. Önce std, `examples/` ve site örnekleri temizlenir.
   **Formatter (2.1, K-183; kod yok):** tek stil, ayar yok (öneri). `tests/`'teki ayrıştırıcı altın testinin `fmt`'i (`fmt(fmt(x)) == fmt(x)`) başlangıçtır; eksiği yorumlar ve boş satırlar. Yarım ya da hatalı dosyaya dokunmaz. Komut yazımı kullanıcıya.
   **Bench'te kısa programın payları (`tui` dalı, 2026-12-26):** ilk örnek hemen istenir, kaç kez koşacağını kullanıcı seçer (K-184); 1,3 ms'lik `examples/table.sqt` ~1000 koşuda 60–90 kendi örneği verir, paylar koşudan koşuya 20–35 arası oynar. *Not, gerekirse:* daha sık örnek için işlemcinin sayacı (`perf_event_open`, bu makinede saniyede 79 000'e kadar; her sistemde açık değildir), o da yoksa laboratuvarın sayımı.
4. **İyileştirme özeti, grafikle.**
5. **LSP eksikleri:** import edenlerde de "kullanımları bul", yeniden adlandırma.
6. **HTTPS/TLS:** 2.0'da yok, önünde nginx çalışır; FFI gelince sistemdeki OpenSSL ile yapılıp yapılamayacağı bakılır.
7. **2.2:** `Symbol`. **Konuşulacak, karar değil:** `static`'in kapsamı, `is` ve birleşik tipler, struct'ın `Map` anahtarı olması, derlenmiş std'nin önbelleği.

**En önceliksiz (kullanıcı, 2026-12-24):** her dosyanın başına açıklama, fonksiyonların çoğuna Türkçe yorum; koda dokunulmaz.

## 2. Sıradaki iş (ESKİ, 2026-12-18)

1. **#309 kapanışı:** normal + ASan tüm takım; mutasyon taramaları (`compiler_mutation.sh` 0–95, `frontend_mutation.sh` 0–66,
   `builder_mutation.sh`, `rcopt_mutation.sh`; ASan listesi `12|40|41|42|49|54|58|59`, mutasyon 90'a dikkat); fuzz satırı
   (normal + ASan); rapor yorumu; #306 güncellemesi.
2. **Raporlar kendi issue'larına (K-67):** #333 (diziler, 93a626e) ve #315 (struct adım 1–2, 7dbf42e) kodu #309 koşusunda girdi;
   taramalardan sonra her birinin raporu kendi issue'suna yazılır. #313'ün yapılan kısmı da #313'e raporlanır.
3. **#306 panosunu güncelle:** "Şu an" bölümü #332'de kalmış; #308 "kapatılmadı" diyor ama kapalı; "Enum issue açılmadı" ama enum yapıldı.
4. **Sözdizimi tamamlanınca callhost sistemi (K-68):** yerleşik üyelerin kalanı (L-10.3: `pop`, `split`, `join`, `map`,
   `toString`...; `pseudo/callhost/`) ve #320 host sınırı.

## 3. Yol haritası

### Aşama 1: kalıcı frontend (kalanlar)
- [ ] #315: adım 1–2 bitti, `copy` #322'ye taşındı.
- [x] #313 modüller, kalan kısım (kapandı, 2026-12-18): `main` zorunlu tanısı, modül düzeyinde `let`/`const` ve `export let`, literal olmayan başlatıcılar, başlatma sırası, başlatılmadan kullanım analizi (DECISIONS.md L-11.3–11.5). Mekanizma: K-72.
- [x] `conv_wrap` backend komutu (K-58), sonra frontend `as<wrap>` onu kullanır.
- [ ] Callhost: yerleşik üyelerin kalanı (L-10.3; `pseudo/callhost/`), sözdizimi işleri bitince (K-68).
- [ ] #314 Escape analizi.
- [ ] #316 Basit LSP: tanılama + tanıma git.
- [ ] #325 `saqut tokens/ast/ir` + uyarılar (`--dump-hir`, `sqttest` burada gözden geçirilir).
- [ ] #326 `saqut docs`.

### Faz 2 ilk iş (callhost öncesi)
- [ ] for-each kontrolsüz erişim (K-77): bugün indirgenen döngü sınır kontrollü `a[i]` mi kullanıyor, doğrula; öyleyse kontrolsüz erişim yolu ekle. String for-each (`uint`/`string`) ve `s.bytes()` (K-76). saQut ve C karşılığıyla bench (K-74).

### Sonra (takvimsiz)
- [ ] **Ayarları tek yere toplama (`config.h`):** kaynak koddaki dağınık sabitleri (LLVM optimizasyon seviyesi -O0..-O3 ve hangi geçişlerin koştuğu, rc-opt açık/kapalı, goroutine stack boyutu, toString'in 100 eleman sınırı, zaman aşımları, mutasyon anahtarları vb.) tek bir başlıkta, adlı ve açıklamalı topla. Amaç: ileride CLI bayraklarına bağlamak ve "bu sabit nerede?" aramasını bitirmek. Önce envanter (dosya:satır listesi), sonra taşıma; davranış değişmez.
- [ ] **Taşma kontrolünü blok blok yapma (backend optimizasyonu):** for-each toplamında C'ye göre ~1,7 kat fark yalnız her elemandaki taşma kontrolünden geliyor (sınır kontrolü yok, boy kontrolü döngü dışına çıkıyor; ölçüm 2026-12-19, i5-10200H, `bench/foreach_sum.*`: saQut 0,43 s, C 0,22 s). Güvenlik aynı kalarak kontrolü blok sonunda bir kez yapıp döngüyü vektörleştirmek.
- [ ] Globaller için DWARF (`DIGlobalVariable`): debugger'da modül düzeyi değişkenler görünsün (#313'te yapılmadı).

### Aşama 2: backend performansı (thread'siz), ölçüm `bench/sort5000.*`
- Sınır kontrollü yazma döngüleri (doğrulandı 2026-12-19, `tests/sqt/array_write_loops.sqt --dump-llvm`): `v[i] = ...` doldurma döngüsünde LLVM döngüyü sürümlüyor, ana yol 16'lı vektör ve data yüklemesi döngü dışında; yeniden yükleme yalnız ≤16 turluk skaler kuyrukta. for-each ile başka diziye `target[k] = e` kopyasında vektörleşme yok (4'lü açılım), data her 4 elemanda yeniden yükleniyor; sebep her elemandaki sınır kontrolü (K-75 gereği kalır). İyileştirme adayı: başlık işaretçisine `!dereferenceable`/`!nonnull`; ölçmeden iş açılmaz.
- Bench'ler Debug derleyici ikilisiyle ölçülüyor (JIT O3); resmi ölçümler Release ikiliyle tekrar edilecek.
- [ ] #317 Borrow parametre varsayılanı. (SORU S10)
- [ ] #318 Perceus tarzı yeniden kullanım (#317'ye bağlı).
- [ ] rc-opt bloklar/fonksiyonlar arası (PARKING P3, #317/#318 sonrası değerlendirilir).

### Aşama T: RC döngüleri + thread'ler (2026-12-20, sıra sabit: DECISIONS.md K-101; gerekçe docs/ADR.md)
- [x] T-0 / T-0b: ölçüm (2026-12-21): RC kesin (K-93); ayırıcı hedefleri K-108.
- [ ] T-A0: Sonnet'in T-0b'de üretim yoluna yaptığı değişikliğin normal ikiliye etkisi (T-0 öncesi commit'e karşı eşitlik).
- [ ] T-A: döngü toplayıcı + `weak<T>` (K-94, K-95).
- [ ] T-B: isolate altyapısı: isolate başına yığın (ayırıcı, hedefler K-108: satır içi sık yol, bırakma sırası, tembel bırakma), TLS'siz erişim, isolate başına globaller, `call_runtime`. Ek: döngü toplama hızı, graph_cycles C elle free'ye göre ~4× (683 ms / 173 ms, 2026-12-21); ayırıcıyla birlikte ölç ve iyileştir.
- [ ] T-C: green thread: zamanlayıcı, stack'ler, safepoint/kesme (K-103), scope/spawn/task (K-106), yerel kanal, ayrı thread'de sahte bloklayan çağrı (K-107) (#321).
- [ ] T-D: isolate'ler: başlatma/join, isolate'ler arası kanal (kopya/devir), `shared<T>`, `mutex<T>`, `atomic<T>`, ölüm temizliği, çalışan isolate sınırı (#322).
- [ ] T-E: host sınırı ve FFI (#320, `call_foreign`), I/O havuzu: **en son**.
  - Karar K-129 (v1 sistemi; kullanıcıya ve dış kütüphaneye kapalı). Faz başında mimar şunları karara bağlar:
    - Yazım v2'ye uyar (K-129: `ffi` sözcüğü yok, parametre `x : double`, `opt<int>`, `long`). Açık kalan: `from`'dan sonra yerleşik gövdeler için hangi ad yazılır; `date` tipi yok.
    - Hata: v1 gövdeleri hata fırlatıyordu, v2'de `Result` var (K-35). Gövdeden `Result`'a geçiş biçimi.
    - Bloklayan gövdeler: yalnız işaretli olanlar (`readFile`, `readLine` gibi) havuza gider, gerisi doğrudan çağrılır mı (K-107 bugün her bloklayan çağrıyı havuza yolluyor; "thread OS thread değiştirmez" kısmı ADR-9/8 ile eskidi).
    - İmza denetimi: bitcode gövdenin LLVM tipi ile `.sqt` imzası derleyici derlenirken karşılaştırılır; `int`/`uint` farkı ve sahiplik LLVM tipinden görünmez, ayrıca denetlenmeli.
    - K-36/K-73 (stdlib saQut'ta) ile C++ gövdelerin sınırı.
    - SDL (K-54) pencere ve olayları sürecin ana OS thread'inde ister, `main` ise artık göç ediyor (ADR-9/8): böyle bir modül kullanılınca `main`'in ilk OS thread'ine sabitlenmesi.
- Her aşamanın sonunda: tam test (normal + ASan), aşamanın tüm mutasyonları, stres/fuzz, bench; sonra push.

### Aşama 3: gelişmiş
- #320, #321, #322 → Aşama T (yukarıda).
- [ ] #323 DAP.
- [ ] #327 MCP sunucusu (kapsam aşağıda, **2.1 sürümünde**; kullanıcı, 2026-12-24).
- [ ] #324 Tek ikili + AOT (aşama sonu).

### Derleyici bittikten sonra: tanı fazı
- [ ] Std'in kendi HIR kontrol panikleri (ör. `abs` taşması) da kullanıcı çağrı konumunu göstersin (P8 sonrası; release'te taşma kontrolü zaten yok).
- [ ] **Zengin tanılar (info / warning / fatal açıklaması):** frontend kod çalışsa bile bilgi verir. Örnekler: "bu döngü optimize edilemez (neden)" info'su; `byte` + `byte` sonucu tekrar `byte`'a yazılırken "255+1 taşabilir, bilinçliyse `as<truncate>` kullan" warning'i; panic/fatal olduğunda nedenini ve düzeltme yolunu gösteren açıklama (kod parçası + işaret). Warning'ler yalnız `--debug`/LSP'de görünür, `saqut app.sqt` (release) sessizdir (K-80). Ayrıntılar faz başında konuşulur.

### Sürüm sonrası
- 2.0.2: #330 dönüş tipiyle aşırı yükleme (bugün hata, L-4.6).
- 2.7: fonksiyonların veri olarak saklanması (L-5.7).

### PARKING (ertelenen, takvimsiz)
- P2 AOT çıktısı ASan ile (kalıcı frontend sonrası önerildi; SORU S12).
- P3 rc-opt bloklar ve fonksiyonlar arası.
- P4 lld'yi gömmek (K-55 ile artık plan dahilinde; #324'te ele alınır).
- P5 lldb Python biçimlendirici (`saqut dap` ile).
- P6 Unsafe (engelsiz) thread'ler arası paylaşım.
- P7 (kapandı: K-94, `collectCycles()` Aşama T-A'da).
- Referanslı yapıların kilitli paylaşımı (`mutex<T>` T referans içerirken; kopyayla giriş/çıkış kuralı). 2.0'da mutex yalnız referanssız T (ADR-7).
- Kanallarda `select` (önerilen yazım beğenilmedi; alternatif bulunmadıkça eklenmez), zaman aşımlı `receive`.
- Spawn tutamacı nesnesi (stop/pause/state).
- `spawn { … } then e { … }`: sonuçları ana thread'de işleyen blok. Tartışmada çıkan kurallar: işleyici safepoint'te değil yalnız ana thread park/boşken çalışır; bitmemiş spawn-then varken fonksiyon dönemez. Lambda yakalama yüzünden karmaşık bulundu.
- (öne alındı: K-116) Aktör sınıfları.
- `scope { spawn { … } }` yapılandırılmış green thread'ler (K-114 notu); panic bildirimi `spawn { … } else …`, `else`'e "kapandı" null olarak gelir.
- (kapandı: K-115, T-C'de uygulanır) Safepoint maliyeti: sayılı döngüyü N'lik parçalara bölmek.
- `share move x` ile kopyasız paylaşım (grafik yalıtılmışsa).
- Green thread bağlam değiştirme: aarch64 ve arm (x86_64 önce; ADR soru).
- P8 (plandan çıktı, 2026-12-22: K-21) Paket yöneticisi.
- CLI: LLVM'in optimizasyon kayıtlarını (yapılan / yapılamayan + neden) kaynak satırıyla gösteren komut ve geçiş geçiş fark çıktısı. Deneme (2026-12-22, `bench/foreach_sum.sqt`, `opt --pass-remarks-output`) kayıtların alınabildiğini gösterdi; komut yazımı CLI fazında kullanıcıyla.
- `owned` çıkarımını genişletmek (K-111): iki alana saklanan/ayrıca okunan parametre (dal başına son kullanım akış analizi), kurucu dışı fonksiyonlar (setter, std `push` sarmalayıcıları), değer struct/`weak`/`Result` parametreleri.
- Kaçış analizi + yığında kurma (Go/Swift): kaçmayan nesneye RC yok. 2026-12-21 ağaç bench'lerinde kazanç 0 (tüm düğümler kaçıyor); genel optimizasyon olarak.
- P9 `HIR.h` / `namespace hir` adlarının STYLE'a göre yeniden adlandırılması.
- Dil: `Ref<T>`, toplu `new { }`/`export { }`, sınıf dışı metot, `===`, string içine değer gömme.
- `clone` (derin değer kopyası; döngülü grafikte ne olacağı o zaman karara bağlanır).

## 4. Açık sorular

### Şimdi karar gerekenler
- (cevaplandı 2026-12-22, mimar) SORU S-2d-KAPI: `atomic_add` ve `lock_pair` farkı beklenen bedeldir (gerçek atomik işlem), bu ikisinin yeni temeli S-2d sonudur. Thread'siz kodun farkı **kabul edilmedi**.
- **İş (ertelendi, kullanıcı, 2026-12-22: önce FFI, LSP, DAP gibi işler ilerlesin):** thread'siz kodda kalan yavaşlama %3'ün altına iner. Dönülünce önce farkın hangi commit'lerde girdiği ölçülür; şüphe doğruysa taşınmış nesneler ayrı, nadir bir yola alınır. O zamana kadar yeni işlerin kapısı S-2d sonuna (0920632) göre ölçülür ki fark büyümesin. Ölçüm (`scripts/gate_bench.py`, 15 koşu, i5-10200H): 9436c45'e göre `list_churn` +%3,8, `tree_build` +%3,6; S-2d başına göre +%1,0 ve +%2,5. Şüpheli: ölü nesne listesinde TAŞINDI bitini koruyan maske (`rt_release_dead`, `src/runtime/rt.cpp`).
- **Yapıldı (2026-12-24):** `par_lock` ve çok çiftli mesajlaşma çekirdeklerle ölçekleniyor: mutex tek bekleyeni uyandırır, işçi başına çalıştırma kuyruğu var (`docs/research/scheduler-queues.md`). Açık: `par_spawn` 2 işçiden sonra hızlanmıyor (thread'leri tek thread açıyor; canlı thread tablosu ve yığın kayıtları hâlâ ortak kilitte). Değişiklik bir TSan koşusu bekliyor.
- **İş (2026-12-22):** aynı anda açılabilen thread sayısı `vm.max_map_count / 3` ile sınırlı (65530'da yaklaşık 21 700; CI'da 262144). Thread başına üç eşleme var (kayıt, koruma, yığın). Seçenekler: `MADV_NOHUGEPAGE` farkını kaldırıp ikiye indirmek, `MADV_GUARD_INSTALL` (Linux 6.13+). Önce ölçüm. CI'da sınır yükseltildi, sınıra gelince ileti yazılıyor.
- **alpha.1 (K-137), sırayla:** (1) temizlik 7 ve 8 (bitti 2026-12-23); (2) `decimal`: bitti 2026-12-23, tip denetimi, sabitler, `as`, `print`/string, std; (3) FFI 1 bitti 2026-12-23 (`fs`, `path`, `stdin`, `stdout`, `stderr`, `utf8`, `latin1`, `exit`), FFI 2 bitti 2026-12-23 (`os`, `sys`, `terminal`, `time`, `math`), 3 bitti 2026-12-23 (`process`); (4) CLI bitti 2026-12-23 (`run`, `check`, `build`, `ir`, `bench`, `exec`); `docs` bitti (K-145; sürümden önce `scripts/update-docs.sh --check`); `--json` alpha.1'e önerilmedi.
- **alpha.1 yayımlandı (2026-12-23).** Sürüm öncesi yapılanlar: TSan koşuldu 2026-12-23 (`425d0d0` kodu: 563 program 4 worker'la, thread'liler 2 ve 8 ile de; 0 rapor. `thread_panic_line*` 12 yinelemede de sessiz, eski raporun nedeni bulunmadı), GitHub testleri yeşil olur, sitede komut satırı sayfası yazılır.
- **Sürüm paketi:** `scripts/package.sh` tek `tar.gz` üretir, `tests/package.sh` onu boş ortamda dener; `build` paketteki `ld.lld` ve kit ile bağlar, `c++` istemez (bitti 2026-12-23). Paket, derlendiği sistemin glibc sürümünü ister (bu makinede 2.44). Dağıtılacak paket bu yüzden GitHub'da Ubuntu 22.04'te (glibc 2.35), yalnız X86 ve libxml2'siz LLVM ile derlenir: `.github/workflows/package.yml`, sonuç Debian, Ubuntu, Fedora ve Arch imajlarında denenir, hiçbir yere yüklenmez. Yayımlamak kullanıcı onayı ister. Açık: GCC/glibc parçaları için kaynak sunma notu.
- **CLI'den kalanlar:** `build`/`bench` Ctrl+C ile kesilirse geçici klasör kalabilir; `main`'i olmayan dosyada `check` hata verir; `exec "[1, 2]"` eleman tipi bilinmediği için derlenmez; ASan'da `thread_shared_ok.sqt` `run` ile bir kez 32 baytlık sızıntı bildirdi, bakılmadı.
- **Otomatik import (kullanıcı istedi, 2026-12-23, `auto-import` dalında yazılıyor):** import edilmemiş `readFile` yazılınca std ve proje klasöründeki export'lar da önerilir; seçilince import satırı kendisi eklenir. İmza yardımı aynı dalda.
- **Sıradaki sürüm beta (kullanıcı, 2026-12-23: "bir duralım, beta yapalım"):** yeni iş açılmaz. Dallarda yazılanlar biter ve birleşir: `bench --profile`, otomatik import + imza yardımı, sabitten tip bulma, küçük tanılar (`static` ipucu, yok sayılan `Result` uyarısı). Dış kütüphane işi yalnız tasarım belgesidir (`docs/research/native-libraries.md`; sonundaki altı soru kullanıcının cevabını bekliyor). Özellik listesi ve sitenin eksikleri `docs/CHANGELOG.md`'de. Çıkış koşulları: GitHub'da normal, ASan ve mutasyon testleri yeşil; TSan bir kez temiz; paket 6 dağıtımda denendi; site güncel ve örnekleri koştu; yayımlama için kullanıcı onayı. Kullanıcı: "beni beklemeyin"; hazırlık durmadan sürer, site güncellemesi acele değil.
- **Kenardaki notlar başladı (kullanıcı, 2026-12-24: "bilgisayar boşta, ajan kısıtın yok, kendi notlarını yapmaya başla"):** ayrı dallarda yazılır, **beta'ya girmez**, beta çıkınca birleşir: `harf-hizi`, `dizi-hizi`, `zamanlayici` (birleşmeden önce TSan ister), `kucuk-eksikler`, `decimal-yuva`. Zamanlayıcı bitince sırada: profiler'da bekleme süresi, thread'siz kodda %3'lük fark.
- **Türkçe kod yorumları (kullanıcı, 2026-12-24; en düşük öncelik, yukarıdaki dallar birleştikten sonra, yoksa her satır çakışır):** her dosyanın başına ne işe yaradığını anlatan yorum, fonksiyonların ortalama %90'ına Türkçe yorum, var olan yorumlar Türkçeye çevrilir; amaç kodu açanın okuyabilmesi. Koda kesinlikle dokunulmaz: yorumlar silinip karşılaştırılınca eski ve yeni kod birebir aynı olmalı. Test yönergeleri (`// OUTPUT:` ...) ve kullanıcıya görünen `std` açıklamaları (editör, `saqut docs`) İngilizce kalır. İş başlarken `CLAUDE.md` ve `STYLE.md`'deki "yorumlar İngilizce" kuralı buna göre değişir.
- **Beta'dan sonra:** harf okuma hızı (`at`, string üzerinde for; hazır tek harfli string'ler, önce ölçüm), dizi döngüleri (sınır denetimi ile uzunluk/adres okuması döngü öncesine; acelesi yok), dış kütüphaneler. MCP 2.1'de. Std'nin her çalıştırmada derlenmesi beklesin: kullanıcı "şimdilik çok fark etmiyor" dedi.
- **JSON, XML ve CSV kütüphaneleri (kullanıcı, 2026-12-23; sonra, beta'dan sonraki sırada):** ayrıştırıcıları ajanlar yazar, 2–3 ajan paralel; ihtiyacı mimar belirler (kullanıcının kendi denemesi genel kullanıma göre değildi, silindi). Önceki "ayrıştırıcıları kullanıcı yazar" kuralı kalktı. Arayüz kullanıcıya örnekle gösterildi ve onaylandı (2026-12-24); kod beta'dan sonra:
  - **JSON** (`"json"`): `parseJson(text) : Result<Json>`; `has(ad)`, `get`, `getString`, `getInt`... `Result` döner, `items()`; yazmak için `Json.object()` (`static` yoksa `newJsonObject()`), `set`, `toString()`. Alan olmayabilirse önce `has` sorulur: `if (user.has("age")) { age = user.getInt("age")?; }`.
  - **XML** (`"xml"`): `parseXml(text) : Result<XmlNode>`; `children(ad)`, `attribute(ad) : opt<string>`, `text()`.
  - **CSV** (`"csv"`): `parseCsv(text) : Result<Csv>`, ilk satır başlık; satır satır gezilir: `for (const row : CsvRow in table.rows()) { row.get("city")? }` (for-each yalnız dizi ve string gezdiği için `rows()`).
  - Bozuk metin `Error` döner, iletide satır ve sütun yazar.
  - Mimar önerisi, kullanıcı ayrıca onaylamadı: alan var ama tipi yanlışsa (`age` yerine `"abc"`) `getInt` ayrı bir iletiyle `Error` döner; belge `has` + `?` yazımını öğretir, çünkü `getInt("age") ?? 18` yanlış tipi de sessizce 18 yapar.
- **beta.1 yayımlandı (2026-12-24):** `v2.0.0-beta.1`, commit `6e2f112`; paket, eklenti 0.2.3 ve SHA256SUMS sürümde; README güncel. Site `v2` dalında hazır, yüklemesini kullanıcı yapar. Sırada (beta sonrası, dallarda hazır ya da sürüyor): küçük eksikler, `decimal` yuvaları, harf okuma, dizi döngüleri, çok çekirdek zamanlayıcı (birleşmeden önce TSan); sonra bulunan hatalar ve rc.
- **beta.2 (2026-12-25, kullanıcı: "hemen derlesin, paketlesin ve release alsın"):** beta.1'den sonra birleşen her şey. Kaynak açılırken ölen thread'in sızıntısı, sondaki virgül ve `run`/`build` uyarıları `uyari-virgul` dalında, bu sürümde yok.
- **Tanı eksikleri (2026-12-24):** dördü bitti ve birleşti (`var`/`def` ipuçları, `check` import ipucu, bilinmeyen tip, `[1, 2].map(...)`). Kalan küçükler: yazım hatasında "did you mean"; `for (var i = 0; ...)` doğru ipucundan sonra üç ek hata daha yazıyor; `run` uyarıları göstermiyor.
- **Şimdi (2026-12-24):** TCP ve HTTP sunucusu bitti (kullanıcının sırası). Yeni optimizasyon işi açılmaz. JSON, XML ve CSV başladı (`json`, `xml`, `csv` dalları); sonra TLS (OpenSSL, `dlopen`).
- **`saqut docs` denemesi (kullanıcının isteği, 2026-12-24):** Sonnet 5.6 low, yalnız `saqut docs` okuyarak JSON çözen ve yazan bir kütüphane yazdı (476 satır, kendi 59 denetimi geçiyor; `saqut-laboratory/belge-denemesi`). İlk derlemede altı hatanın altısı metindeki tek `{` idi; belgede yoktu, yazıldı. `json.sqt`'te hiç `catch` yok, hata hep `?` ile çıkıyor. Kaçış yolu `??`: dört yerde `indexOf(x) ?? -1` ile `null` gizli sayıya çevrildi (belge sayfası `opt`'un `if` ile açılışını `indexOf` örneğiyle göstermeli).
  - Bulduğu derleyici hatası: bozuk UTF-8'de `for..in`, `length` ve `at` ile uyuşmuyor (`harf-dongusu` dalı).
  - Dilde/std'de olmayanlar: kod noktasından harf yapan fonksiyon (UTF-8 baytlarını elle kurdu); sözlük (map) tipi (iki paralel dizi tuttu; aşağıda planlandı).
  - Belgede eksik: `readAll`'un UTF-8 denetlemediği, `--debug`'ın sonda yazdığı sayaç satırı.
- **2.0'ın standart kütüphanesi (K-155; imzalar `docs/research/std-2.0.md`).** Her satır bir ajan ve bir dal; eldeki ajanlar bittikçe sırayla başlar.
  - Dalga 1: (a) `fs` + `path`; (b) `os` + `sys` + `process`; (c) `math` + `random`. Terminal (`read`, `setRaw`, `size`) sürüyor.
  - Dalga 2: (d) `string` + `array` eksikleri; (e) `encoding` + `hash` + `buffer`; (f) `serialize` (derleyici + runtime); (g) `regex`; (h) `Map` + `Set` (öne alındı).
  - HTTP, Node düzeyine (K-158): dilimler `docs/research/std-2.0.md`'de; `Map` ve `fs`'in açık dosyası birleşince başlar.
  - Dalga 3: (i) `time`; (j) `args` + `log` + ini/.env/URL; (k) `toml`.
  - Her modül birleşirken: `docs/CHANGELOG.md` satırı, bir örnek program, sitede sayfa.
- **std sınıflarında panic yeri:** `new Random(1).randomInt(6, 1)` panic'i çağıranın satırını değil `std/random.sqt`'yi gösterir; çağrı yeri yalnız std'nin serbest fonksiyonlarına veriliyor. Generic fonksiyon aşırı yüklenemediği için `shuffleWith(items, random)` ayrı ad.
- **Sözlük ve küme: `Map<K, V>`, `Set<T>` (kullanıcı planlanmasını istedi, 2026-12-24; 2.0'a giriyor, öncelikli: K-158).**
  - Yeni dil tipi gerekmez: saQut ile yazılmış generic sınıf olur (`new Set<string>()`, `new Map<string, int>()`). Denendi (2026-12-24): `class Bag<T : Equatable>` bugün aynı `string`'i ikinci kez almıyor.
  - `Set<T>`: aynı değer ikinci kez girmez. `add(x) : bool` (yeni mi), `has(x)`, `remove(x) : bool`, `length`, `items() : T[]`; gezme ekleme sırasıyla. Kullanıcı: saQut ile yazılmış olması ve o hızda olması yeter.
  - `Map<K, V>`: `set(k, v)`, `get(k) : opt<V>`, `has(k)`, `remove(k)`, `length`, `keys()`, `values()`; sıra ekleme sırası.
  - Yazıldı (2026-12-24): class olarak; `length()` metot. Thread'e içindekinin dizisi gönderilir (K-160). Küçük iş: `copy m` hatasının ipucu `entries()`/`items()` desin; `setOf`'un eşi `mapOf(entries)` alan tarafta Map'i kursun.
  - Dilden tek ihtiyaç: özet (hash) alınabilen tipler için yerleşik kısıt (`Hashable`: tam sayılar, `bool`, `string`, enum) ve onun ilkel fonksiyonu. Onsuz arama doğrusaldır. `double` anahtar olmaz (NaN kendine eşit değil).
  - Açık: struct'lar anahtar olabilsin mi (bugün `==` struct ve sınıfta yok; struct eşitliği kararına bağlı). İlk sürümde anahtar olamaz.
- **İyileştirme özeti, grafikle (2.0'dan sonra; kullanıcı, 2026-12-25: "2.0 içinde bitmişse dahil olsun, bitmemişse 2.0'dan sonra"):** bitmiş olanlar 2.0'da kalır: `ir --why` (satır satır yapılan `+` ve yapılamayan `-` iyileştirmeler, yazıyla), `build --trace` (derleme süresi, çubukla), `bench --profile` (çalışma süresi, yüzdeyle). Olmayan: programın ve her fonksiyonun ne kadar iyileştirildiğini tek bakışta çubukla gösteren özet ("8 döngünün 5'i vektörleşti, 12 çağrının 9'u yerine kopyalandı"). Uydurma bir "% iyileştirildi" puanı değil, sayılabilen şeyler gösterilir. `--why` ile birlikte küçük kalan: `instruction cannot be vectorized` iletisi LLVM'in ham sözü, sade dile çevrilmeli.
- **Sembol (2.2; kullanıcı, 2026-12-24):** her biri yalnız kendine eşit değer (JavaScript'teki `Symbol`). Yapılabilir: içinde programda hiç yinelenmeyen, artan bir sayı (`atomic` sayaç). Bellek adresi olmaz: `copy` ile başka thread'e giden değerin adresi değişir, silinen nesnenin adresi yeniden kullanılır; sayı kopyayla taşınır. Böylece iki thread'e dağıtılan XML düğümlerinin aynı düğüm olup olmadığı da anlaşılır: düğüm içinde bir sembol taşır. `==` ve `Hashable` alır, sıralanmaz, metne çevrilince değeri değil açıklaması yazılır.
- **`is` ve `string | int` gibi birleşik tipler:** 2.0'dan sonrası için konuşulan fikir, karar değil; sözcükler 2.0'dan önce ayrılıyor (K-150).
- **CSV'den kalan (2026-12-24):** başka ayraçla yazma (`toString(";")`; Türkçe Excel `;` bekler) onaylı arayüzde yok, istenirse eklenir. Dil eksikleri: struct alanı gizlenemiyor (`row.` tamamlaması kütüphanenin iç alanlarını da gösteriyor); `if (x != null)` içinde `x` hâlâ `opt<T>`; dizi sabitinde sondaki virgül hata.
- **Derleme süresi (ölçüm 2026-12-24, `bench --profile`, i5-10200H, makine meşgulken):** `examples/json.sqt` 1,41 s: LLVM iyileştirme 0,72 s, makine kodu 0,56 s, bağlama 0,05 s, ilk dört aşama toplam 0,06 s; 76 fonksiyonun 2'si programın, 67'si std'nin. Std'yi hazır derlenmiş saklamak konuşulursa başlangıç verisi budur; yeni iyileştirme işi açılmadı.
- **Devam baytıyla başlayan bozuk metin:** `[128,97,98] as string` için `length` 2, ama `at(0)` `[128]`'i, `at(1)` `a`'yı verir; `b`'ye ulaşılamaz. Sayım kuralı değişirse birleştirmede harf sayıları toplanamaz (K-87); bu yüzden bırakıldı.
- **JSON ve XML'den kalan (2026-12-24):** UTF-8 denetimi `utf8`, `json` ve `xml`'de ayrı ayrı yazılı; std modülleri arasında kullanıcıya görünmeyen paylaşım yolu gerekir. Dil eksikleri: `opt<int> == int` yazılamıyor; `print(bool)` yok; metinde kontrol karakteri için `\u` kaçışı yok. Eski ayrılmış sözcükler (`static`, `in`, `weak`…) noktadan sonra hâlâ yasak; K-150'nin kuralı onlara da verilebilir.
- **std ajanlarının dilde takıldıkları (2026-12-25):** `enum` ve dizi sabitinde sondaki virgül hata; sayı sabiti `int`/`long` aşırı yüklemesinde `long`a uymuyor (`x.with("big", 5000000000)`); sarmalı (taşmayan) `+` ve `*` yok; `json`, `ini`, `toml` aynı ad tablosunu ayrı ayrı taşıyor (thread'e gönderilebilir ortak iç parça); derlenmiş programda `--` argüman olarak kalıyor (`saqut x.sqt --` yutuyor); `saqut-tests sqt` tek program seçemiyor; thread yığını bitince panic yeri `<unknown>:0:0`.
- **Runtime'ı bitcode olarak gömme: ölçüldü (kullanıcı sordu, 2026-12-25; analiz, iş değil).** Var olan `SAQUT_RUNTIME_BITCODE` deneyi, `rt+heap+letters+memory` (122 KB bitcode, clang 23.1.7), `build` çıktısı, i5-10200H, `perf stat instructions:u / cycles:u` (makine yüklüydü; komut sayısı koşudan koşuya aynı). Kısa döngüler: metin birleştirme −%11 / −%14, `slice` −%7 / −%8, metin eşitliği −%15 / −%20, dizi `push` −%2 / −%4, nesne kurma 0 / 0. Bedel: derleme komutları `wordfreq` +%8, `config` +%12, boş program +%26. JIT'te iki program açılmadı (`readyLetter` dışa açık değil). İş: clang'i paketleme makinesine koymak, dışa açık olmayan adlar, gcc ile clang'in aynı yerleşimi ürettiğinin sınanması, panic yeri ve yığın taşması sınamaları, mutasyonlar. **Öneri: derlenmiş std önbelleğinden sonra.**
- (bitti 2026-12-25) Bellek ayırıcı: sınıfın tek açık sayfası boşalınca listede kalır; bu sayfalar ve boş sayfa listesi birlikte `kLocalIdlePages` sınırındadır (`Heap::emptyListed`). Ölçü: `bench/page_churn.sqt`.
- **Derleme süresi std ile büyüyor (2026-12-25, ölçü kaba: makine yüklüydü, yük ~26):** `json` kullanan en küçük program 1,06 s, `regex` kullanan 1,63 s, `hello.sqt` birkaç ms (`saqut build x.sqt --trace`, i5-10200H). Sürenin %90'ı LLVM (iyileştirme + makine kodu) ve koda orantılı; tek suçlu fonksiyon yok. `-O0` ile `json` 0,15 s işlemci. Boş makinede yeniden ölçülecek. Fikirler: derlenmiş std'yi önbelleğe almak, `run`'da önce hızlı derleyip arkada iyileştirmek, makine kodunu paralel üretmek. **Kullanıcıya soruldu.**
- **Yazılan tip argümanı (`f<int, string>(x)`):** `f(a < b, c > (d))` iki karşılaştırma kalır; yalnız ad bu dosyanın generic fonksiyonu ya da import edilmişse tip listesidir. Köşe: import edilmiş bir global değişkenle `sinir < a, b > (c)` hata verir (sessiz yanlış anlam yok). Std'ye yeni tutamaç struct'ı eklenince `check/Serializable.cpp` listesine de yazılır.
- **`regex`:** `\0` iletisi yanıltıcı ("back references"); `findAll`/`replace`/`split` en kötü durumda metin boyunda karesel (koddan, ölçülmedi); metinde `\u{…}` kaçışı ve ham metin yok; `uint[] as string` yok.
- **Kullanıcı FFI'si: planı (kullanıcı istedi 2026-12-25; karar K-164; araştırma ve sayılar: `docs/research/ffi-kullanici.md`).** Kullanıcı saQut koduyla sistemdeki bir `.so`'yu kullanır; derleyiciye kütüphane gömülmez. Onaylanınca K-129'un "kullanıcı bağlayamaz" cümlesi değişir; std'nin `from "runtime"` yazımı aynı kalır.
  - **Yazım:** `extern "libSDL3.so.0" { … }` bloğu, içinde gövdesiz imzalar. Aşağıdaki sözcükler yalnız blok içinde anlamlıdır, dışarıda ad olarak serbest kalır. **Blok ve içindekiler yalnız o dosyada geçerlidir, `export` edilemez (kullanıcı, 2026-12-25):** `export extern` hatadır, dışarıya açılan bir fonksiyon imzasında tutamaç tipi de hatadır (tek istisna: thread'e gönderilmek için tutamacı taşıyan `export struct`'ın alanı, K-166); dışarıya ancak bloğu saran bir `export class` ya da `export` fonksiyon çıkar. C'nin hata biçimi (`false`, `NULL`, `SDL_GetError()`) sarmalayıcıda `Result`'a çevrilir. Blok, "bellek güvencesi burada biter" işaretidir; ayrı `unsafe` yok.
  - **Pointer yerine:** `handle Ad;` içi görünmeyen, kendi tipi olan tutamaç (NULL yalnız `opt<Ad>` ile gelir ve gider; `opt` olmayan yere NULL dönerse panic); `closes` işaretli parametre tutamacı kapatır, sonraki kullanım panic; `out ad : tip` sonuç yazılan yer; `string` = `const char*` (içinde sıfır baytı varsa panic, dönen metin kopyalanır, `frees f` denirse `f` ile bırakılır); sayı dizisi = çağrı süresince verisinin adresi; blok içi `struct` C yerleşimlidir, işaretçiyle geçer; union için boyu ve yerleri yazılı biçimi: `struct SDL_Event(128) { kind : uint at 0; key : uint at 24; }`.
  - **C tipleri** yalnız blok içinde: `f32`, `i8`, `i16`, `u16`, `c_long`, `c_ulong`, `size_t`. saQut tarafında `double`, `int`, `long`, `ulong` görünür; sığmayan değer panic.
  - **Sıra (kullanıcı, 2026-12-25 akşam, K-170):** kodlama `ffi` dalında şimdi başlar, 2.0'dan sonra birleşir. **OpenSSL'den önce çözülecek:** hata kuyruğu (`ERR_get_error`) OS thread'e özeldir; green thread iki C çağrısı arasında OS thread değiştirirse yanlış hatayı okur (`SDL_GetError` ve `errno` da böyle). Nerede ne ölür: `docs/FAILURES.md`; belgede de böyle anlatılır. Karar: K-164.
  - **Kütüphane nerede aranır (kullanıcı, 2026-12-25):** önce sistem (güvenlik güncellemesi alan o), sonra programın klasörü ve onun `lib/`'i, en son derleyicinin `lib` klasörü. Sonuncusu yalnız `saqut run`'da olabilir: derlenmiş programın gittiği makinede derleyici yoktur. `/` içeren ad tam yoldur, hiç aranmaz.
    - sistemdeki kütüphane uygulamanın yanındakinden eski olabilir (`libssl.so.3` adı 3.0'dan 3.5'e kadar hepsidir; `SSL_write_ex2` 3.3'te geldi). Bu yüzden bir aday yalnız bloktaki bütün fonksiyonlar içinde varsa kabul edilir, yoksa bırakılıp sıradaki yere geçilir. Aynı fonksiyonun davranışı sürümler arasında değiştiyse bu yakalanamaz; geliştirici sürümü kendisi sorar ya da tam yol yazar. Denenen her yer ve reddedilme nedeni hata iletisinde sayılır. Sınanacak: reddedilen kütüphane `dlclose` ile gerçekten gidiyor mu, yerel `libssl` sistemin `libcrypto`'suna bağlanıyor mu.
  - **Kaynak sahipliği (kullanıcı onayladı, 2026-12-25: "runtime takip etsin"; hız ölçümü istenmiyor):** hangi dosya, soket ve FFI tutamacı hangi green thread'in, runtime bilir; thread panic'le ölünce açık bıraktıkları kapanır.
    - *Kanıt:* sorguyu gönderip panic'le ölen thread'in soketi açık kaldı; sunucu cevabı yolladı, 2 sn sonra bağlantı hâlâ açıktı, kimse okumadı. Üç ölen thread üç açık dosya bıraktı. FFI'den bağımsız, bugünkü bir eksik; önce bu yapılır.
    - *Yer:* bütün thread'ler `finishThread`'den geçer (`threading.cpp`); bellek bırakılmadan önce sahip listesi açılışın tersine kapatılır. Sahip, geri çağrılarıyla birlikte thread'dir (aynı belleği paylaşan grup). Kapatma panic verirse sıradakiyle sürer. `main` biterse program biter, kapatıcı koşmaz.
    - Kurallar K-162'de. FFI tutamacı da `move` ile başka thread'e geçebilir (kullanıcı); SDL penceresi gibi thread'e bağlı şeylerde sorumluluk geliştiricide.
    - kapatıcı çıplak C adı değil, tutamacın yanında yazılan saQut gövdesidir, böylece ek argüman verilebilir: `handle MYSQL close(db) { mysql_close(db); }`.
    - `defer` (sözcük ayrılmış, K-150): kapatması o anki bir değere bağlı olan nadir durum için; panic'te de koşması gerekir. 2.1 önerisi.
    - *Yazıldı (2026-12-25):* `src/runtime/resources.{h,cpp}`; girdi = numara + kapatıcı + sahip, FFI tutamacı aynı listeye girer. Kalanlar: panic veren kapatıcıdan sonra sıradakiyle sürmek (FFI ile); `{id = c.id}` diye elle kurulan struct sahipliği taşımaz (belgede yazılmalı); açma çağrısında beklerken geri çağrı grubunun panic'iyle düşürülen thread'in tanıtıcısı sızabilir (koddan çıkarım, sınanmadı); panic'le ölen sahibin çocuğu sonradan yazarsa `SIGPIPE` alır.
  - **Kılavuz yazılırken çıkan boşluklar (2026-12-25; taslak `docs/ffi-guide-draft.md`).** Yanlarındaki mimarın önerisidir; kodlamadan önce kullanıcıyla kapanır:
    1. (kapandı, K-166) Class thread'e gitmez; içindeki tutamaç ya da onu taşıyan struct gider, karşıda yeniden class'a sarılır. Yazılacak: paketi veren eski class'taki tutamaç artık geçersizdir, kullanılırsa kapatılmış gibi panic verir (`move`'un "başka yerden tutuluyor" denetimi bu yüzden tutamaca olduğu gibi uygulanamaz).
    2. (kapandı, K-172) Aynı işaretçi aynı tutamaçtır; ödünç dönüş `borrowed`.
    3. (kapandı, K-172) `closes` kalır; ikinci `x.close()` zararsız.
    4. NULL parametre: `opt<string>` ve `opt<dizi>` geçer (K-172); `opt<struct>` blok içi `struct` dilimine kaldı.
    5. (kapandı, K-172) `out`: kılavuzda "Bugün çalışan".
    6. Variadic: yazımı yok; aynı C fonksiyonuna birden çok saQut adı gerekir (`curl_easy_setopt`).
    7. `optional`: `sdl` adı yalnız o dosyada; `load()` ikinci kez çağrılırsa aynı sonucu verir, aynı anda çağrılırsa ikincisi bekler.
    8. Birden çok ad (`"libmysqlclient.so.24", "libmariadb.so.3"`): sırayla denenir.
    9. Dizi: uzunluk ayrı parametredir; boş dizide geçerli bir adres verilir. C'nin yazdığı tampon `byte[]` ile olur, sınırını geliştirici verir.
    10. `main` normal bitince kapatıcı koşmaz (K-162): tamponlu kaynakta (`gzFile`) veri kaybolur; belgede uyarı.
    11. C sabitleri elle `const` yazılır (başlıktan üretim aşama 3).
    Aşağıdaki "Thread" maddesinin sabitleme ve bekletme cümleleri K-163'le geçersizdir.
  - **Zlib sınavı geçti (2026-12-25, `ffi` dalı):** bellekte ve `.gz` dosyasında gidiş dönüş, arama, bozuk veri, panikte kapatma, 10 000 thread; `run` ve `build`. Çıkan ileti ve belge eksikleri 3. dilimde kapanıyor.
  - **Hazır bağlamalar yazıldı (2026-12-25, `ffi-ornek` dalı, `examples/ffi/`):** zlib, OpenSSL özetleri, SQLite; `tests/ffi_examples.sh` 68/68. 4. dilimden sonra `ffi`'ye birleşir. **K-177 ile std'ye girdi (`std/sqlite.sqt`, `openssl.sqt`, `zlib.sqt`; demolar `examples/libraries/`, testler `tests/std_c.sh`).** Açık soru: class metodu aşırı yüklenemediği ve variadic olamadığı için `db.execute(sql)` / `db.query(sql)` değersiz biçimleri eklenemedi (dil değişikliği, başka ad ya da böyle kalsın). Çıkan eksikler:
    1. C'nin işaretçiyle verdiği baytlar (`sqlite3_column_blob`, `mysql_fetch_row`): bugün dönüş `long` yazılır, hemen `libc`'nin `memcpy`'siyle `byte[]`'a kopyalanır. Kılavuza kalıp olarak yazılır. Resmî yol sonra tasarlanır; öneri: dönüş tipinin ardından uzunluğu veren ifade (`opt<byte[]> f(…) sized g(…)`), işaretçi saQut koduna hiç çıkmaz.
    2. `errno`: çağrı dönüşünde saklanıp okutulacak; yazımı yok.
    3. Kütüphane dosyasında `saqut check` "no main function" der (FFI'ye özgü değil, komut davranışı: kullanıcıya sorulur).
  - **2.0'a girer (K-176).** Ödünç tutamaçlar, std modülleri ve paket bitti; panic yolundaki bellek sızıntısı düzeldi (2026-12-26). Kalan: GitHub'da ASan ve TSan'ın temiz çıkması, `v2`'ye birleşme, sitede C kütüphanesi sayfası ve modül sayfaları, sonra yeni beta (yayım onayı kullanıcıdan).
  - **SDL iptal (K-175):** SDL3 modülü yazılmayacak; imza taslağı `deneysel-sdl` dalında durur. Aşağıda geçen `SDL_*` adları yalnız eski örneklerdir. MySQL bağlaması durduruldu (kullanıcı, 2026-12-25); yalnız kullanıcının sözüyle başlar.
  - **Dilim 4 tasarımı: blok içi `struct` (mimar, 2026-12-25):** struct saQut tarafında sıradan bir değerdir, C yerleşimi yalnız sınırda kurulur; saQut nesnesinin adresi C'ye hiç verilmez.
    1. Yazım: `struct SDL_FRect { x : f32; y : f32; w : f32; h : f32; }`. Alan sırası C'deki sıradır, hizalama ve boşluklar SysV x86-64 kuralıyla hesaplanır. Alan tipleri: blok tipleri, iç içe blok struct'ı. saQut kodu `f32`'yi `double`, `i8/i16`'yı `int` görür; yaratma ve okuma öteki struct'lar gibidir.
    2. `f(r : SDL_FRect)`: C'ye geçici bir kopyanın adresi gider, C'nin yazdığı atılır. `f(out r : SDL_FRect)`: kopya gider, dönünce geri okunur. `opt<…>` parametre `null` ise NULL. Dönüş `SDL_FRect` ya da `opt<SDL_FRect>`: C'nin verdiği adresten kopyalanır, bellek C'de kalır; `frees f` varsa kopyadan sonra bırakılır.
    3. Union ve büyük struct: `struct SDL_Event(128) { kind : uint at 0; key : uint at 24; }`; boyut ve ofset elle yazılır, yazılmayan baytlar gidişte sıfırdır. `at` ya bütün alanlarda vardır ya hiçbirinde; alan boyutu aşarsa derleme hatası.
    4. `string` alan yalnız C'den gelen struct'ta okunur (`MYSQL_FIELD.name`), kopyalanır; NULL için `opt<string>`. C'ye giden struct'ta `string` ve dizi alanı yoktur: C adresi saklarsa bellek hatası olur.
    5. Bu dilimde yok: struct'ı değerle geçirmek, sabit boyutlu dizi alanı, struct dizisi, C'nin çağrıdan sonra da elinde tuttuğu struct (`z_stream`, `EVP_CIPHER_CTX` gibi olanlar C'nin kendi ayırdığı `handle` ile yazılır; `z_stream` için çağrılar arası C belleği gerekir, ayrı karar).
    6. Sınama: C derleyicisinin `sizeof`/`offsetof` değerleriyle üretilmiş karşılaştırma, iç içe, tek baytlık alanlar, `out` sırasında panic, union.
    - *Yazıldı (2026-12-25, `ffi` dalı):* `tests/ffi/{layouts,structs,unions,struct_text}.sqt`; SDL3 (`SDL_FRect`, `SDL_Event`) başsız sürücüyle elle denendi.
    - *Açık sorular (katı ya da basit olan seçildi):* (a) üst üste binen alanlar C'ye bildirim sırasıyla yazılır; yasaklansın mı, yoksa başka bir kural mı? (b) blok struct'ı `export struct` alanında da yasak: tutamaç gibi serbest olsun mu? (c) `string` alanlı struct `out` da olamaz; C'nin doldurduğu böyle bir struct gerekirse? (d) blok struct'ında tutamaç alanı yok. (e) struct boyutu en çok 1 MiB. (f) `copy` ile alınmış ikinci değeri sahibi `move` ederse sahiplik gider (K-173/7 "hangi struct olursa").
  - **İlk sınav: zlib ile sıkıştırma (kullanıcı, 2026-12-25):** FFI'yi yazandan **başka** bir ajan, FFI birleştikten sonra, yalnız belgeye bakarak yazar; takıldığı her yer FFI'nin eksiğidir. (1) `compressBound`/`compress2`/`uncompress` ile bellekte sıkıştırıp açma, baytlar aynı; (2) `gzopen`/`gzwrite`/`gzread` ile `.gz` dosyası, `handle` ve kapatıcısıyla; çıkan dosyayı sistemin `gunzip`'i açar, `gzip`'in yaptığını program okur; (3) `libz.so.1` programın yanına ve `lib/`'ine konur: sistemdeki öncelikli, adı yalnız yanındaysa o bulunur, tam yol yazılınca aranmaz; (4) bozuk veri `Error` olur, program çökmez; (5) sıkıştırırken panic'le ölen thread'in `.gz` dosyası kapanır (K-162); (6) binlerce thread'den kısa çağrı (K-163). `run` ve `build` ikisi de. Akan sıkıştırma (`z_stream`) aşama 2'dir.
  - **Bekleten C çağrısı:** K-163. Aşağıdaki "bulunduğu işçiye sabitlenir" ve "bekleten çağrı işçisini tutar" cümlelerinin yerine geçer. Sınanacak: işçi sayısı kadar uzun çağrı varken HTTP yanıt verir; on binlerce thread'in birer kısa çağrısı OS thread sayısını artırmaz; uzun döngüde kısa çağrılar ötekileri aç bırakmaz.
  - **İsteğe bağlı kütüphane**: `extern optional "libSDL3.so.0" as sdl { … }`. `main`'den önce yüklenmez; `sdl.load() : Result<void>` yükler, eksiği nedeniyle söyler. Yüklenmemişken bloktan fonksiyon çağırmak panic. Aynı kütüphanenin yeni fonksiyonları ayrı bir isteğe bağlı blokta durabilir. `optional`'sız blokta kütüphane ya da fonksiyon eksikse program başlamaz.
  - **Yükleme:** `dlopen(RTLD_NOW | RTLD_LOCAL)`, soname ile. Bütün semboller `main`'den önce çözülür, eksikler tek iletide adı ve satırıyla yazılır. JIT ve AOT aynı yolu kullanır (sembol başına bir işaretçi, dolaylı çağrı). `check` ve editör kütüphaneyi açmaz.
  - **Thread:** SDL pencereyi yalnız sürecin ana thread'inde ister; `SDL_GetError` ve `errno` OS thread'e özeldir; `main` bugün `spawn`'dan sonra işçi değiştiriyor (denendi). Kural: `extern` bloğu olan programda `main` ana OS thread'ine, başka bir thread ilk dış çağrısında bulunduğu işçiye sabitlenir. Bloğu olmayan programda hiçbir şey değişmez. Tutamaç başka thread'e `move` ile geçer. Bekleten çağrı işçisini tutar (belgede yazar).
  - **Yakalanamayan:** yanlış yazılmış imza (eksik parametre çökme, yanlış tip sessiz çöp; ikisi de denendi). Çare başlıktan üretmek (aşama 3).
  - **Aşama 1:** yukarıdakilerin hepsi + sabit imzalı variadic (`curl_easy_setopt`). Kabul: SDL3 penceresi (dummy sürücüyle testte, gerçek ekranda elle), SQLite sorgusu, zlib `compress2`; testler için CMake'in derlediği küçük bir C kütüphanesi. **Aşama 2:** aynı thread'de dönen geri çağrı (`sqlite3_exec`, `qsort`, curl yazma), C'nin sakladığı bellek için `CBuffer`, struct değerle. **Aşama 3:** C başlığından `.sqt` üreten araç; libclang gömülmez (~117 MB), yalnız üretimi yapan makinedeki `clang` kullanılır, çıkan dosya herkeste çalışır. **Yok:** başka OS thread'inden gelen geri çağrı (SDL ses), `va_list`, Windows.
  - **Kapsama (tür bakımından üst sınır, aşama 1):** SDL3 892/1240, SDL2 583/832, SQLite 177/300, zlib 21/88, curl 23/100.
- **`time`:** okunamayan `TZ` UTC sayılır (C kütüphanesi gibi); belgede yazılı, `Result` yapılmadı.
- **HTTP'den kalan:** ağır ağır okuyan istemci yanıtı uzun süre açık tutabilir (süre yalnız ilerleme olmayınca dolar); bağlantı sınırı korur.
- **TCP'den kalan (küçük):** yazan thread callback grubuyla düşünce *o anda sırada bekleyen* ikinci yazıcı, bağlantı kapatılana kadar uyanmaz; sonradan gelen yazıcı hata alır ve bağlantı kapanır.
- **Ağ sırası (kullanıcı, 2026-12-23; beta'dan sonra):** önce TCP (C++ runtime), sonra HTTP/1.1 (ayrıştırıcı llhttp, K-148; önceki "saQut'ta yazılır" kararı değişti); site önce şifresiz HTTP ile açılır. OpenSSL gelince TLS aynı bağlantı arayüzünün arkasına girer. HTTP/2 (nghttp2) ancak ileride istenirse. Kullanıcının fikri: HTTP sunucusu ilk çatı (framework) olabilir. Tasarım, on uygulama dilimi ve kullanıcıya altı soru: `docs/research/native-libraries.md`.
- **Profiler'da bekleme (beta'dan sonra olabilir):** thread'lerin kilitte, kanalda ve uykuda geçirdiği süre; yüzdelerden ayrı, duvar saatiyle bir satır. Örnekleme yükü sessiz makinede yeniden ölçülmeli (`list_churn` yük altında +%8,7 çıktı, hedef %5'in altı).
- **Küçük eksikler (beta'dan sonra olabilir):** `let b : byte[] = text as byte[]; ch.send(b);` gereksiz `copy` istiyor (dönüşüm yeni değer verir, sahipli sayılmalı); `atomic.add`/`sub` yeni değeri döndürmüyor. `let w : Box<int>= ...` (boşluksuz) `>=` diye okunup sözdizimi hatası veriyor.
- **Küçük editör işi (beta'dan sonra olabilir):** `as string` / `as byte[]` üzerinde durunca "UTF-8, denetlenmez; `utf8.decode` denetler" yazsın.
- **MCP sunucusu (araç listesini kullanıcı onayladı, 2026-12-23; ayrıntıyı mimar belirler; **2.1 sürümüne kaldı**, kullanıcı, 2026-12-24; 2.0.0 çıkmadan başlanmaz):** amaç, yapay zekânın projede `grep`/`cat` ile aramaması. Dil kuralları için değildir, onu `saqut docs` yapar. Dil sunucusunun sorgularını kullanır, yalnız okur, hepsi adla çalışır, uzun cevap kesilip devamı olduğu söylenir. Araçlar: `find`, `read` (yalnız o fonksiyon/sınıf), `signature` (tiplerin tanım yeriyle), `members`, `references`, `callers`, `callees`, `hierarchy`, `outline`, `project`, `check`.
- **LSP'de kalanlar:** import yolu tamamlaması 2026-12-23'te bitti. İmza yardımı (yazarken parametre gösterme) yok. `super.` boş: dil `super.metot()` çağrısını desteklemiyor, gelirse tamamlaması da eklenir.
- **Hızlandırma notları (kullanıcı, 2026-12-23: erken optimizasyon yok; fikir buraya yazılır, istenince yapılır):** `decimal` bölmesi ~254 ns / 3128 komut, çarpması ~18 ns / 176 komut (`bench/decimal_sum.sqt`, i5-10200H); yarım ve denenmemiş deneme yerel `decimal-hiz` dalında. FFI başlangıçta sade yazılır, yavaş olabilir. `readFile`, `stdin` ve `latin1` baytları bir kez fazla kopyalıyor.
- **Profiler (kullanıcı, 2026-12-23: "şimdiden bir profiler kurmak lazım"; yazımı ve çıktısı onay bekliyor):** program süresini nerede geçiriyor: kullanıcı fonksiyonları ve satırları, string birleştirme, harf okuma, `as` dönüşümleri, `decimal`, bellek ayırma, bırakma, kilit bekleme; ayrıca derleme süresi. Örnekleme ile (program yavaşlamaz), dış araç istemeden, çok thread'de her işçi ayrı. Deneme: `perf` ile `build` çıktısı profillendi, fonksiyon adları görünüyor; satır için `build`'de satır bilgisi (`.debug_line`) gerekir, bugün yok. Sınır denetimi kodun içine gömülü olduğundan ayrı süre olarak ölçülemez, ancak satırda gösterilebilir.
- **Harf okuma (bitti 2026-12-24, ölçüm i5-10200H, `bench/foreach_letters_ascii.sqt` ve `string_at_*.sqt`):** tek ASCII harf için hazır ölümsüz string, 8 baytı birden sayma, boşalan sayfanın yeniden alınması. ASCII metinde harf harf gezme 57,9 → 15,0 ms; `at` ASCII 1,7 → 0,6, Türkçe 6,7 → 4,9 ms; `binary_trees_small` 693 → 591 ms. Kalan: `string[]` üstünde for-each her elemanda bir sayaç artırıp azaltıyor (en çok ~1,4 ns/eleman).
- **Bilinen (bozuk UTF-8, 2026-12-24):** devam baytlarıyla başlayan metinde (`[128, 128, 97]`) `length` 1 verir ama `at(1)` de `"a"` döndürür; harf hızlandırmasından önce de böyleydi, değiştirilmedi.
- **Bilinen (ölçüm oynaklığı, 2026-12-24, i5-10200H):** thread'in `Memory` yapısı `malloc`'un verdiği yere göre sayfa içinde yığın çerçeveleriyle aynı ofsete (ör. `0xf20`) düşebiliyor (4K aliasing); o zaman `list_churn` aynı komut sayısıyla %6–8 fazla çevrim harcıyor (`ld_blocks_partial.address_alias` ~8 M → ~145 M). Kodla ilgisi olmayan bir değişiklik de bunu açıp kapatabilir; düzeltilmedi.
- **2.0.0 öncesi yerel denetim (2026-12-26/27, `a4d31f4e`):** ctest 40/40; ASan, TSan ve UBSan'da saQut'a ait rapor yok. Tam mutasyon taraması (24 parça + rcopt, builder, frontend, runtime): tek kaçan 492 (`docs` aramasında çoğul); `6e13cd3e` eski testi o koddan uzaklaştırmıştı. Ulaşılmayan satırlar silindi, test eklendi, 480–496 ve 1174 yakalanıyor. Bellek sınırına takılan 2, 22, 28, 132, 973'ün hepsinde gerçek test düşüşü de var.
- **Hız notu, 2.0.0 öncesi (2026-12-26, `30695bbd`, makine boş; yalnız not, düzeltme 2.0'dan sonra):** on program, `benchmark/run.py --launches 3`, ham sayılar `docs/research/speed-2026-12-26.json` (`v2old` = alpha); küçükler `saqut bench bench/*.sqt`, beta.1 ile.
  - **Hızlanan:** `matmul` 66,1 → 11,6 ms (C++ 11,4), `array_sum` 523 → 49, `par_lock` 1170 → 172, `foreach_letters_ascii` 71 → 15, `page_churn` 573 → 247. 46 küçük programın yalnız ikisi %10'dan fazla yavaşladı.
  - **`for (const c : uint in s)` ve `s as uint[]`, ASCII dışı metinde:** `foreach_codepoints` 264 → 559 ms, `string_to_points` 224 → 427 ms. beta.2'de başladı; aday neden bozuk UTF-8 düzeltmesi (`896a1868`), tek başına ölçülmedi.
  - **`nbody`:** 48,6 → 52,1 ms (5 koşunun ortancası), beta.2'de başladı; aday neden dizi döngüsü değişiklikleri (`24096b85`–`46b86b2e`), kanıtlanmadı.
  - **Açılış (derleme), on programda:** alpha'da 59–143 ms, şimdi 77–163 ms; boş program 20,3 → 21,3 ms. Neden araştırılmadı.
- **Hızlandırma notu, dizi döngüleri (2026-12-23, karşılaştırmalı ölçüm, i5-10200H, yapılmadı):** 10 programın geometrik ortalaması C++'ın 1,34 katı; en geri kalan `matmul` (400 x 400 `double`, 67,3 / 11,1 ms). Üretilen kodda en iç döngü her adımda iki sınır denetimi yapıyor ve `length` ile veri adresini diziden yeniden okuyor; panic çıkışı döngünün içinde kaldığı için SIMD yok. `i * n + j` hesabı neden değil: iki boyutlu dizi biçimi de aynı süreyi verdi. SIMD'siz C++ da v2'den yaklaşık iki kat hızlı (yük altında ölçüldü). Fikir: uzunluk ve adresin döngü dışına alınması, sınır denetiminin döngüden önce bir kez yapılması (denetim kaldırılmaz; panic'in yeri ve öncesindeki yazmalar aynı kalmalı). `nqueens` (1,29 kat): her çağrıda ve her adımda kesme bayrağı okunuyor; payı ayrıca ölçülmedi. `nbody` (1,77 kat): nedenine bakılmadı.
  - **Yapıldı (2026-12-24, `dizi-hizi` dalı):** dizi döngüsü sürümleme (`docs/heavyir-lowering.md`): `bench/matmul` 549 → 171 ms (C: 92 ms); `math.sqrt` yoklaması kalktı.
  - **Kalan:** matmul'da C'ye farkın nedeni ölçülmedi. Bir sınır denetimi kanıtlanamayan döngü (`b[idx[j]]`, birleştirme döngüsü), gövdesinde çağrı ya da iç döngü olup sınırı `a.length`, `<=`, `>=` veya adımı 1'den büyük olan döngü ve `n - 1` gibi ifade sınırlı döngü olduğu gibi kalır.
  - **`nbody` (komut sayısı 2,94 / 1,88 milyar):** yoklama ve parçalama payı 0,24 milyar (`--preempt=off` ile ölçüldü). Kalan için aday nedenler, payları ölçülmedi: iç döngüde `bodies[i]`/`bodies[j]` için retain/release; sabit 5 sınırlı döngülerin parçalanınca tam açılmaması.
- **Bilinen (FFI 1):** `stdout.write` ve `print`, dolu boruda işçiyi bekletir; o sırada başka thread `exit` çağırırsa boru boşalana dek bekler. `tests/stdin.sh` yük altında bir kez düştü, nedeni bulunamadı, tekrarlanmadı.
- **`decimal` her yerde** (bitti 2026-12-24, `docs/research/decimal-slots.md`). Ertelenen: kanal ve mutex `decimal` için her değerde bir kutu ayırır; ölçülür ve sorun olursa 128 bitlik yuva.
- **Seyrek düşen sınama:** `saqut-debugger-tests broken_memory` 2026-12-23'te bir kez 194/195 verdi (toplama göre "thread listesi bulundu" denetimi), sonraki 230 koşuda hiç düşmedi; neden bilinmiyor, iletisi artık ayrıntı yazıyor.
- **Süreçlerde bilinen sınırlar:** `startProcess`'in `input`'u kapatılmazsa bir tanıtıcı program boyunca açık kalır (çocuk bitince kapatmak düşünülecek); `exec` beklerken callback grubu paniğiyle terk edilen thread borularını ve çocuğu sızdırır; TSan'ın `thread_panic_line*` raporu yanlış alarmdı (aşağıda, 2026-12-24).
- **Küçükler (2026-12-25):** logger, `forEach` yeri, `keys()` ipucu ve `5000000000 as long` düzeldi. Kalan: `3000000000 as uint` hâlâ "does not fit int" diyor, `long`'daki gibi hedeften okunmalı.
- **`Map`/`Set` küçük kalan:** `Set<struct>` yok (struct `Hashable` değil; açık soru: struct anahtar olsun mu).
- **Küçük dil kusurları:** `saqut --help` `run x.sqt`, `lsp`, `dap`'ı göstermiyor (CLI işinde); `print(bool)` hatasının ipucu `print(value as int)` diyor, bu da derlenmiyor; `sqrt(-1.0)` ekrana `-nan` yazıyor, `nan` beklenir (2026-12-23).
- **Bilinen (HeavyIR):** `var array<i64> $z = array_new_zero i64 100` ilk değer olarak "lowering error: unreachable instruction" veriyor; dilden bu biçim üretilmiyor.
- **Belge sitesi:** ayrı repo `saqut-docs`, dal `v2`; V1 içeriği silindi, site hep güncel sürümü anlatır (kullanıcı, 2026-12-23).
- (cevaplandı 2026-12-23: K-138, kesilir) SORU DEC-1: `decimal` yuvarlama.
- (cevaplandı 2026-12-23: K-139, onaylandı) SORU FFI-3: süreç yüzeyi.
- **CLI yazılırken kullanıcıya gösterilecek öneriler (karar değil; mimar uygun buluyor):** `--` yoksa derleyicinin tanımadığı bayrak hata versin; `ir` komutu import'larla derleyip yalnız istenen fonksiyonu yazdırsın; `--jit` ve `--gc-*` kalksın, `-O0`…`-O3` kalsın.
- **Bilinen (CI):** mutasyon taraması bir kez 216'dan sonra betiğin kendisi öldürülerek kırmızı oldu; sonraki üç koşu yeşil, yerelde 3 GB sınırla tekrarlanmadı. Neden kanıtlanmadı; artık her koşudan sonra geride kalan süreçler öldürülüyor ve 216'ya bellek sınırı var.
- (bitti 2026-12-22) LSP ve DAP'ın ilk sürümü: `saqut lsp`, `saqut dap`, eklenti 0.2.0; arayüzler K-136.
- **İş (LSP/DAP sonrası):** hata ayıklanan programın girdisi (dil girdi okuyabilir olunca: FFI ile birlikte), koşullu kesme noktası, değişken değiştirme, global değişkenlerin görünmesi, yeniden adlandırma, `fix` eylemleri ve ipuçları, hata ayıklayıcı için mutasyon testleri.
- (kapandı 2026-12-22) Hata ayıklanan süreçteki TSan uyarısı (`rt_channel_receive` / `destroyChannel`) yanlış alarm: üretilen her tutamaç bırakması `atomicrmw sub ... acq_rel` (`LowerCounters.cpp`), kanalı yalnız son bırakan siler; JIT kodu o kipte enstrümante edilmediği için TSan bu sıralamayı göremiyor. Enstrümante yapıda uyarı yok. **Beta öncesi TSan (2026-12-24, `1bba6d6` kodu, i5-10200H):** normal kipte 579 program 4 işçiyle, thread/kanal/süreç kullanan 206'sı 2 ve 8 işçiyle: 0 rapor. Test koşucusunun `[debug]` koşuları bu yanlış alarmı `thread_panic_line*` üçünde verdi; debug kipinde kod da enstrümante edilince üçü 20'şer koşuda, 206 program 4 işçiyle ve bütün takım (567 program) `--debug` ile 0 rapor. İki kontrol mutasyonu (194, 233) her iki kipte yakalandı. 2026-12-25'te commit edildi; TSan GitHub'da koşar (`.github/workflows/tsan.yml`).
- (bitti 2026-12-23) Temizlik 7–8: testler `saqut-tests` ikilisinde; `TypeChecker` `src/compiler/check/` altında bölündü.
- **İş (LSP, sonraki sürüm):** kullanımları bulma yalnız açık dosyanın import ettiği dosyalara bakar, onu import edenleri görmez (yeniden adlandırmadan önce şart); her sorgu ad dizinini yeniden kurar (büyük dosyada ölçülecek); imza yardımı ve tamamlamada değiştirilecek aralık yok; `override` edilen metodun kullanımları taban metottan ayrı sayılır.
- (bitti 2026-12-23) `array_map` hızı: lambda alan fonksiyonlar erken ve sınırlı açılıyor (`src/backend/CallbackInlining.*`), 900 → 386 M komut.
- **İş (2026-12-22, kullanıcı for-each ölçümü istedi):** for-each ölçümünde üç bulgu (`--time` çalışma, 7 koşu ortancası, makinede derleme sürerken): (1) `for (const c : string in s)` harf başına ~60 ns, `uint` biçimi ~2 ns; sürenin çoğu bellek ayırıcının yavaş yolunda. Şüphe: tek nesne ayır/bırak döngüsünde sayfa her seferinde boşalıp geri alınıyor; doğruysa yalnız harfleri değil her kısa ömürlü tek nesneyi etkiler. (2) Tek baytlık harfler için ölümsüz hazır string'ler (ayırma olmaz). (3) `string[]` üzerinde for-each indeksli döngüden yavaş (376 / 295 ms), `struct`/`class` dizilerinde eşit, `int[]`'de for-each 4 kat hızlı (21 / 81 ms); string elemanın döngüde neden retain edildiğine bakılacak.
- **İş (2026-12-22):** std kullanan programın derleme süresi (`at` için 72 → 88 ms; boş program 8 ms): std fonksiyonları her çalıştırmada O3'ten geçiyor. Önceden iyileştirilmiş std ya da önbellek düşünülür.
- **İş (2026-12-22):** değer ifadesinden (`if`/`switch`/`catch`) gelen korumalı değerde sahiplik denetimi gereğinden katı.
- **Temizlik planı (2026-12-22, kod kalite incelemesi; kullanıcı onayladı: elimizdeki thread işlerinden (S-2f, sürüm kipinde taşma) sonra).** Ölçüt: tanrı sınıf ve tanrı fonksiyon kalmaz (`HirEmitter`, `Lower.cpp` `inst`, `HIR.cpp` `Verifier::inst`); her sınıf ve fonksiyon tek iş yapar. Davranış değişmez, her adım tek commit; önce bütün testlerin HIR/LIR/LLVM çıktısı kaydedilir, taşımalardan sonra birebir aynı olmalı. (1) `CompilerMutation.h` ortak dizine; (2) runtime sembol/imza tabloları tek kaynağa, **FFI'den önce** (bir runtime fonksiyonu bugün 3–5 yerde elle yazılıyor); (3) `Verifier` `HIR.cpp`'den, `Lower.cpp` parçalara: debug, descriptor, sayaç, komutlar, **FFI ve DAP'tan önce**; (4) `compileProgram` denetim/üretim diye ikiye, **LSP'den önce**; (5) `HirDriver` `execute` derle/çalıştır/denetle, **DAP'tan önce**; (6) `HirEmitter` fonksiyon durumu tek yapı; (7) testler `saqut` ikilisinden ayrılır, tek ikili dağıtımından önce. Ayrıca: `applyRcOpt` doğrulama başarısızsa yalnız ileti basıp devam ediyor, durmalı; bayat yorumlar (`config.h` `kLargeReuseDivisor`, `rt.cpp` "A retain wrapped", `main.cpp` "no frontend yet").
- (cevaplandı: K-125) SORU T-S1b.
- (cevaplandı 2026-12-22: ADR-9/2) SORU T-S2b, S-2b kapısı: fark tasarımın bedeli değildi; bırakma yolu tek karşılaştırmaya indi, en kötü bench +%1,7. S-2c başlayabilir.
- (cevaplandı 2026-12-22: K-128, evet; iş S-2e) SORU T-PANIC: thread panic'i stderr'e yazsın mı.
- (cevaplandı 2026-12-22: K-80) SORU S-2c-ATOMIC-TAŞMA: sürüm kipinde sarar, `--debug`'da panic; atomic kurala uyuyor.
- **İş (yapıldı, 2026-12-22, `REPORT-T.md` "Sürüm kipinde taşma"):** K-80: sürüm kipinde `+ - *` ve tekli `-` sarar, `--debug` panic verir. Açık sorular raporda.
- **İş (yapıldı, 2026-12-22, S-2f, `REPORT-T.md`; kalanlar K-127'de):** K-127 sınırını kaldırma denemesi, yerel değişken yerlerinin thread'e kaydı. Ölçüm iyi çıkarsa sınır kalkar.
- (cevaplandı 2026-12-22: K-127, seçenek c) SORU S-2c-SIZINTI: panic'te yalnız yığında duran tutamaç ve donmuş referanslar.
- **S-2 işi:** `atomic<T>`, `mutex<T>`, kanal ve `shared<T>` sayaçları bugün tek OS thread'e güveniyor; çok çekirdekte gerçek atomik işlemler ve atomik RC gerekir (K-121/10).
- (cevaplandı: K-120/24) **SORU T-K120e** (2026-12-22): K-120/24 yerel takma ad.
  (a) `let d = b.boxData` / `cursor = current.next` her zaman `copy` isterse struct bağlı liste/ağaç gezintisi bozulur (her adımda derin kopya; tests/sqt/structs.sqt, pseudo/syntax/07). Öneri: böyle bir yerel "ödünç yerel" olur: okunur, yazılır, gezilir; ama `move`/anahtar sözcüksüz `send` derleme hatası ("copy ya da share yaz"). Sahipli yalnız literal, kurucu, `copy`, `receive` sonucu.
  (b) Fonksiyon içi analiz her takma adı göremez: getter (`return this.boxData`), `o.setInner(i)`, `let o = {inner = i}`. Güvenlik ağı olmadan iki thread aynı nesneye yazabilir (atomik olmayan RC bozulur). Öneri: taşıma anında çalışma zamanı grafiğin tekil olduğunu denetler, değilse panic ("value is still referenced elsewhere; use copy"). Sessiz kopya yok, yalnız denetim (sınır denetimi gibi); bedeli gönderimde grafik yürüyüşü, ayırma yok.
- (cevaplandı: K-120/19, K-120/21) T-K120c kanal tipi, T-K120d `send(b.boxData)`.
- (cevaplandı: K-120/14–17, K-121/10–11) **SORU T-K120b** (2026-12-22):
  1. `share x` "duruma göre hata": (a) `share` her zaman donmuş bir kopya üretir, `x` yazılabilir kalır, hata hiç yok; (b) `share` yerinde dondurur; yerel değişkende serbest (sonrası salt okunur), hâlâ yazılabilir bir nesneden ulaşılan değerde (`b.boxData`) derleme hatası. (öneri: b)
  2. Spawn edilen thread modül düzeyi globallere erişebilir mi? (öneri: yalnız `const` ilkel/string global her yerden okunur; `const` dizi/struct sığ olduğu için ve `let` global, spawn edilen koddan erişilince derleme hatası; gerekiyorsa `mutex`/`atomic`)
  3. Lambda yazımı: mevcut `void(v : int) { ... }` mı, K-120 mesajındaki `(v : int) => ...` mi? (öneri: mevcut)
  4. `share` alıcı tarafı: tip olmazsa her retain/release'e dal ve her yazmaya donmuşluk denetimi girer (bütün programlar yavaşlar, K-88). (öneri: gönderim noktasında `share` anahtar sözcüğü kalır, kanal eleman tipi `channel<shared<Box>>` olur; alıcı derleme anında salt okunur görür, maliyet yalnız paylaşılan değerde)
  5. Panic ayrıntıları (öneri: thread panic'i çıkış kodunu değiştirmez; ana thread'in panic'i, kendi geri çağrısındakiler dahil, programı panic koduyla hemen bitirir; ölen thread'in kayıtlı geri çağrıları düşer, kanalları açık kalır)
- (cevaplandı 2026-12-22: K-120/7–13) **SORU T-K120** (2026-12-22, K-120 thread modeli; öneri parantezde):
  1. Paralellik: spawn edilen thread başka çekirdekte mi koşar? (öneri: evet, her thread kendi yığınında, çekirdeklere dağılır; bu yüzden referans tipler thread sınırını yalnız `copy`/`share`/`move` ile geçer)
  2. Anahtar sözcüksüz `ch.send(b)`, `b` class/struct/array iken: derleme hatası mı? (öneri: evet; ilkeller ve kanallar olduğu gibi geçer)
  3. K-120/5 "copy/move/mutex class'larda kullanılamaz" ne demek?
  4. Kanal yazımı: tip `channel<int>`; oluşturma? (öneri: `let ch : channel<int> = channel<int>(16);`, kapasite zorunlu, 0 = buluşma)
  5. `spawn f(...)`: `f` değer döndürürse? Argüman kuralı send ile aynı mı? (öneri: yalnız `void` fonksiyon; argümanlar send kuralıyla)
  6. `main` dönünce çalışan spawn'lar: beklenir mi öldürülür mü? Açık öneri (Node gibi geri çağrı varken kapanmama) ile birlikte. (öneri: bütün thread'ler bitene ve geri çağrılı kanallar kapanana kadar beklenir)
  7. Geri çağrı ne zaman koşar? (öneri: yalnız thread boşken: fonksiyonu dönmüş ya da `receive`/`sleep`/dolu kanalda park ederken; hesaplamanın ortasında asla)
  8. Panic: yalnız o thread ölür, diğerleri sürer (K-114/4, K-116/3) kalıyor mu? Panic'leyen thread'in kanalları kapanır mı? (öneri: kalır; kanallar kapanmaz, thread'in kendisi bitmiş sayılır)
- (cevaplandı 2026-12-22, mimar: a, böyle kalır) SORU S-2e-YÜRÜYÜŞ (2026-12-22): yığın yürüyüşü (`walkPage`, `heap.cpp`), taşınmış bir bloğun sayaç kelimesini yeni sahibi onu atomik olmadan sayarken okur. C++ kuralına göre veri yarışıdır; makinede zararsızdır (kelime 8 bayt hizalı, yazılan her değer aday ve ölü denetiminden düşer). Bugün tek işlev TSan'den gizli (`no_sanitize`). Seçenekler: (a) böyle kalsın; (b) üretilen kodun bütün retain/release'leri gevşek atomik yazsın (bedeli ölçülmedi, yarış kuralen de kalkar). Öneri: a.
- (cevaplandı: K-80)
- (taşma/hız cevaplandı: K-80 release kipi)
- (panic modeli cevaplandı: K-86)
- (share cevaplandı: K-88)
- **SORU — derleme önbelleği:** proje düzeyinde modül başına önbellek (içerik + bağımlılık + derleyici sürümü özeti). Pahalı kısım O3 olduğu için HIR'dan çok nesne kodu önbelleği (ORC ObjectCache) kazandırır.

### (eski) Şimdi karar gerekenler (frontend bitmeden)

### Sonra karar verilecek
- (S2 cevaplandı: K-94, K-95)
- (2026-12-21) T1–T5 için ADR-5/6/7'deki öneriler Sonnet koşusunda uygulanır: T-0 RC'yi doğrularsa koşu T-A..T-D boyunca durmadan sürer, beklenmeyen bir sonuçta durur. Kullanıcı itiraz ederse ilgili faz geri alınır.
- **SORU T1 (ADR-5)** RC başlık bitleri (BUFFERED/renk/HAS_WEAK, release'te maske) ve TypeDesc sürüm 3 (`flags`). Runtime sözleşmesi değişikliği.
- **SORU T2 (ADR-6)** TLS yerine hizalı stack tabanından green thread/isolate bulma; isolate başına globaller; `call_runtime` T-B'de gelir (FFI değil). (Devir kısmı düştü: K-107.)
- **SORU T3 (ADR-7)** Thread yazımı: `scope`, `spawn`, `spawn detached`, `task<T>`, `isolate (yakalama listesi) { }`, `isolate<T>`, tek `channel<T>`, `share`, `shared<T>`, `mutex(…)`/`lock (m as x)`, `atomic<T>`, `weak(…)`/`weak<T>`. (Gönderim K-105, yakalama K-106 ile karara bağlandı.)
- **SORU T4 (ADR-7)** `shared<T>`: kopyalanıp tek bloğa dondurulur, alan string'i normal string olarak kullanılır, diğer referans alanlar `shared<U>`; `mutex<T>` 2.0'da yalnız referanssız T.
- **SORU T5** Bağlam değiştirme önce yalnız x86_64 mi (aarch64/arm sonra)?

### Süreç
- **S9 SORU** #309 "ajana verilmeyecek, belge issue'su" olarak açılmıştı; spesifikasyon artık `DECISIONS.md`. #309'a yalnız kendi koşusunun (lambda, class, generics, enum, modül, variadic...) raporu yazılıp kapatılsın mı?
- **S13 SORU** CI kaldırılması düşünülüyor (GitHub'da LLVM 45 dk+). Karar verilene kadar CI'daki mutasyon 12 açığı (ASan+mutasyon ikilisi yok, betik "CRASHED"i yakalandı sayıyor) askıda.
- **S14 SORU** Eski tutarsızlık listesinden kalanlar (küçük, ajan düzeltebilir): `build-asan-mutation/` `.gitignore`'da yok; #315 yorumundaki boş mutasyon numaraları bayat; dizi sabiti tanısının ipucu hâlâ `new` öneriyor olabilir (kontrol edilecek); #309 tur 1–2 örnekleri eski yazımda. Ayrı küçük bir temizlik işi açılsın mı?

### Backend / HeavyIR
- **S10 SORU** #317 "borrow parametre varsayılanı": frontend'de parametre zaten ödünç (L-4.3). #317'nin kalan kapsamı tam olarak ne (HIR çağrı sözleşmesi, rc-opt)?
- **S15 SORU (eski Q1)** İç kapsam yerelleri için `uninit`: (a) `release $x` U'ya döndürsün, (b) yeni `kill $x`, (c) kapsam başına yeni `$değişken`. Ajan önerisi (b). Kalıcı frontend bugün yuvayı bildirimde sıfırlayarak çözüyor (1132b6c); soru hâlâ açık mı?
- **S16 SORU (eski Q10)** `heavyir-ownership.md` ayrı belge kalsın mı (K-9 zaten öyle diyor; yalnız onay).
- Ölçülmemiş maliyetler (iddia değil, not): interface çağrısında doğrusal arama, yapıcıda fazladan retain, lambda kopyaları, `wrap`'in 6–10 komutu.

### Dil
- **S19 SORU** `main(args : string[])` hangi işte gelecek? Bugün derleyici parametreli `main`'i reddediyor.
- **S20 SORU** `longint` adı (dilde `long`); değişecek mi?
- **S21 SORU** Generics: generic interface, generic metot, kullanıcı interface'inin kısıt olması, açık `f<int>()`, generic overload/variadic/main, generic class'ta kalıtım/interface/virtual. Bugün hepsi hata (katı seçim).
- **S22 SORU** Class: tek yapıcı, metot aşırı yüklemesi yok (L-4.5 genel aşırı yüklemeye izin verirken), private virtual hata, override erişimi korur, downcast ve class `==` yok, lambda içinde `this` yok. Hepsi katı seçim; onay?
- **S23 SORU** Lambda: variadic yok, atanmamış geç `let`'i yakalamak hata, yakalanan parametreye sahipli kopya. Onay?
- **S24 SORU** Modül: kütüphane `main`'i sıradan fonksiyon; mutlak import yolu hata; dosya okunamazsa tip denetimi koşmaz; yeniden dışa verme yok. Onay?
- **S25 SORU** Yayma (`...arr`) çağrının tek argümanı; yayılan dizi kopyalanmaz. Onay?
- **S26 SORU** Uyarı listesi (#325, #309): ölü kod, etkisiz döngü, kullanılmayan değişken, gölgeleme; hangileri?
- **S32 SORU** `run` uyarıları göstermiyor, `check` gösteriyor; DECISIONS.md bunu karara bağlamıyor, `tests/cli.sh` bugünkü hali sınıyor ("run does not warn"). `run`/`build` de uyarsın mı?
- **S27 SORU** Comparable bugün yalnız sayı (`<` string'de yok). String sıralaması gelecek mi?

### Test, araç, dağıtım
- **S12 SORU (eski Q8/C7)** AOT için ASan: ajan önerisi evet, kalıcı frontend sonrası.
- **S28 SORU (eski Q9)** Mutasyon anahtarları üretim ikilisinden çıksın mı (`-DSAQUT_MUTATION_TESTS` bugün var; CI kararına bağlı).
- **S29 SORU (eski Q12)** DAP: green thread'ler debugger'da thread olarak nasıl görünecek; taşınmış (move) değişken nasıl gösterilecek?
- **S30 SORU** #324: glibc mi musl mı?
- **S31 SORU** `HIR.cpp`/`Lower.cpp`/`Printer.cpp` clang-format dışı eski stilde; ayrı stil işi açılsın mı?

## Sitede modül başvuru bölümleri (2026-12-25)

Modül sayfaları bir fonksiyonun ne aldığını ve ne verdiğini tam yazmıyor (örnek: `http` sayfasında `httpListen`). Yeni düzen: kısa giriş, sonra **Başvuru**, sonra bugünkü senaryolar.

- Başvuru, sınıf/struct ve fonksiyon başına bir giriştir: imza (aşırı yüklemeleriyle), kısa açıklama, parametreler, dönüş, hata durumları, varsayılan değerler.
- İmzalar elle yazılmaz: betik `std/*.sqt`'deki `export`lardan üretir. Açıklamalar iki dilde elle yazılır.
- Aynı betiğin denetim kipi, sayfada olmayan `export`u, artık bulunmayan adı ve eskimiş imzayı hata sayar; site derlemesinden önce koşar.
- Örnek sayfa `http`'dir; düzen onda oturunca öteki modüllere geçilir.
- `llms.txt` de aynı denetime girer: her modül sayfası orada olmalıdır.

## Kullanıcının öncelikleri (2026-12-27; güncel sıra budur)

Hepsi `2.0.1` dalına birleşir (K-193).

1. **Laboratuvar (Profiling sayfası), bitti:** `tui` dalındaki iş `2.0.1`'e girer; adımlar yukarıdaki "Laboratuvar" maddesinde.
2. **Formatter, bitti:** tek stil, ayar yok; örnek `pseudo/` (K-187). Oradaki 66 dosyadan çıkan düzen:
   - 4 boşluk girinti, sekme yok; `{` satır sonunda, `} else {` aynı satırda; `if (`, `for (`, `while (`, `switch (` boşlukla.
   - `ad : Tip` (iki yanda boşluk), virgülden sonra boşluk, işleçlerin iki yanında boşluk; `import { a, b }` boşluklu, struct değeri `{x = 1, y = 2}` bitişik.
   - Tek ifadelik lambda ve `yield` bloğu tek satırda kalabilir: `bool(n : int) { return n > 5; }`; `if`, döngü ve fonksiyon gövdesi her zaman alt satıra açılır.
   - `case` bir girinti içeride, gövdesi alt satırda; `case X: yield değer;` tek satırda kalır.
   - Satır en çok 100 harf; sığmayan satır virgülden ya da işleçten sonra bölünür, devamı açan parantezin hizasından başlar.
   - Üst üste en çok bir boş satır; yazılanın sırası ve yorumların metni değişmez, uzun yorum bölünmez.
   - Kabul testleri: `fmt(fmt(x)) == fmt(x)`; `pseudo/`, `std/` ve `examples/` biçimlendirilince üretilen kod aynı kalır; yorum kaybolmaz; hatalı dosyaya dokunulmaz.
   - **Komut (kullanıcı onayladı, 2026-12-27):** `saqut fmt app.sqt` dosyayı doğrudan düzeltir; `saqut fmt klasör` içindeki bütün `.sqt` dosyalarını; `saqut fmt --check` değiştirmez, düzeni bozuk dosyaları söyler. Editörde "Belgeyi Biçimlendir" aynı işi yapar.
3. **Linter, bitti:** `saqut lint`, kodun görünüşüne bakar; mekanik sorunlar `saqut check`'tedir (K-186).
   - **`lint`'in ilk kuralları (kullanıcı onayladı, 2026-12-27):** adlar (class ve struct büyük, değişken ve fonksiyon küçük harfle başlar); çok uzun fonksiyon ve dosya, çok parametre; üst üste binen `if` ve döngüler; `x == true`, `return`'den sonraki `else`, yorum satırına alınmış kod. Sınır sayıları planlanırken belirlenir.
   - **`check` LLVM'in iyileştirmesine kadar derler (kullanıcı, 2026-12-27).** Hata varsa LLVM'e gidilmez. Bugün `ir --why`, `benchmark/algorithms/*/v2.sqt` ve `examples/*.sqt` üzerinde 725 "yapılamadı" notu veriyor; 258'i "fonksiyon büyük, gömülmedi".
   - **Sorun sayılan not (ölçümle kesinleşti):** yalnız döngünün her turunda yeniden okunan alan ya da global. Ölçüt: kullanıcı kodunu değiştirerek düzeltebilmeli. `tools/tui`'den üç gerçek not uygulanınca süre 3,98 → 3,74 s, 1,43 → 1,31 s, 2,44 → 1,63 s (`makine/olc.sh`, döngüler deneme dosyasına kopyalandı; `examples/` ve benchmark'larda gerçek not yok). Vektörleşen, çağrılı ya da kilit alan döngüde ve dizi uzunluğunda susar.
     - Çıkarılan "çağrı vektörleşmeyi engelliyor": gerçek programlardaki notların (`paint`, `isRunning`, özyineli `build`) önerisi uygulanamıyor ya da programı bozuyordu.
     - Çıkarılan "erken çıkış": yapay örnekte 0,56 → 0,15 s, gerçek tek örneğinde (UTF-8 çözme) 0,12 → 0,12 s; üç gerçek not bulunamadı.
     - Sayılmayanlar: büyük ya da özyineli fonksiyonun gömülmemesi, LLVM'in "hızlanmazdı" dediği döngü.
     - `run`'da notun derleme bedeli yaklaşık %6 (1–4 ms), yalnız adayı olan programda; kabul edildi.
   - **Dikkat:** çağrılmayan fonksiyon ve hiç kullanılmayan generic için kod üretilmez, `main`'siz dosyada `export` edilenler kök sayılmalı. LLVM notları yalnız `run` ve `check`'te görünür, editörde hiç görünmez (kullanıcı, 2026-12-27); editör LLVM çalıştırmaz, hata ve uyarıları bugünkü gibi gösterir. `run`'da stderr'e yazılır, programın çıktısına karışmaz.
   - **Durum, bitti** (`lint` dalı). `check`: kullanılmayan yerel, kullanılmayan `import`, erişilemeyen kod; `saqut lint` ilk kurallarıyla. *Açık soru (kullanıcıya sorulacak):* bir `lint` kuralını satırda susturma yazımı.
4. **`static`, bitti** (K-190).
5. **`defer`, bitti** (K-192; `defer` dalında). Açık: geri çağrı grubunda düşürülen üyelerin ve `main` panic verince öteki thread'lerin `defer`'leri çalışmaz; panic `std` dizi işlemlerinin ortasında olursa (`sort` + lambda) `defer` yarım sıralanmış diziyi görür; `lock` içinde `defer` yazılamaz; geçilen her `defer` için iki runtime çağrısı var (hızlandırma: kaydı üretilen kodda bağlamak).
6. **OpenSSL ile HTTPS:** OpenSSL bizimle gelir, `extern` ile bağlanır; sistemde varsa sistemdeki, yoksa bizdeki kullanılır (K-188).
7. **Derlenmiş std önbelleği:** o işlemci için bir kez derlenir, diskte saklanır (K-188).
   **2.0.1'e girmez (kullanıcı, 2026-12-28; K-200); `onbellek` dalında bekler, birleşmedi.** Std'yi ayrı derlemek ölçüldü: değişen
   programda da hızlı derler (`json` 651 → 156 ms, üst sınır), ama küçük std fonksiyonları kullanıcı koduna gömülemez;
   `s.at(i)` döngüsü %21,5 daha çok komut çalıştırır. Onun yerine yazılan: bütün programın makine kodu saklanır. Aynı kod
   ikinci kez hızlı açılır (`json` 693 → 58 ms), çalışma hızı değişmez, ama tek satır değişince her şey yeniden derlenir.
   Açık soru: değişen program için denenmemiş yol: std ayrı derlenir, yalnız küçük sıcak
   fonksiyonların gövdesi (`at`, `letterCount`, `Map.get`) kullanıcı koduna da verilir. Ölçü: i5-10200H, `docs/research/std-onbellegi.md` (dalda).

**`http`, elle yazılan `Content-Length` (kullanıcı takıldı, 2026-12-28; öneri, kullanıcıya söylendi):** gövdenin boyuyla aynıysa kabul edilsin, farklıysa bugünkü hata kalsın.

**Büyük dizi sabiti yavaş derlenir (2026-12-28, bilinen eksik):** 4.000 elemanlı `int[]` sabiti `-O3` ile yaklaşık 6 sn, `-O0` ile 0,4 sn; süre eleman sayısından hızlı büyür. Neden: eleman başına bir `store`, LLVM'in vektörleştirmesi bunda boğuluyor. Çözüm: yalnız sabitlerden oluşan dizi salt okunur veriden kopyalansın; yeni bir HeavyIR komutu ister. O zamana kadar veriyi dosyadan okumak ya da `-O0`. **Küçük:** 255'ten uzun `else if` zinciri reddedilir (`switch` önerilir).

**Çok uzun ifade, kalan (2026-12-28):** yaklaşık 10.000 terimden uzun tek ifade tanı verir (8 MB yığında); 60.000 terimde `check` yine çöker (`run` çökmez), yani yalnız `check`'te koşan bir ağaç gezisi daha `StackHeadroom.h`'ye bakmalı.

**Laboratuvar paneli, kalanlar (2026-12-28):** `--live` görüntüsünde içe katılan (inline) fonksiyonların çağrı sayısı ve ayrı bir mutex listesi yok; panel bu yüzden onları göstermez ya da ağaçtan çıkarır. Dosya yeri yalnız dosya adıyla yazılır: aynı adlı iki dosyada sayı ilk bulunana yazılır. **F2, kalanlar:** 201 dosyalık projede bir alanın adını değiştirmek 6 sn (tek ölçüm); aşırı yüklü fonksiyonda "find references" yalnız imleçteki imzayı listeler. **İleti:** `if (a and b)` doğru ipucundan sonra gereksiz ikinci bir tanı verir.

**2.2, güncellik denetimi (kullanıcının fikri, 2026-12-28; şimdi yapılmaz):** paket yöneticisi geldikten sonra, derleyicinin güncel olup olmadığına GitHub'daki sürümlere bakarak o söyler. Arada sırada ya da istenince bakar, otomatik güncelleme yapmaz. saQut ile yazılır. Açık soru: ağa kendiliğinden mi bakar, yalnız komutla mı.

**2.0.1 yayınından önce, bilgisayar boşken bir kez:** tam `ctest`; mutasyonlar 1376–1384, 1431–1457; `scripts/package.sh` ve `tests/package.sh` (paketteki `libssl` hiç denenmedi); düz `http` hızının 2.0.0 ile karşılaştırması (kullanıcı çalışırken ölçüm gürültülüydü, belirgin yavaşlama görülmedi); GitHub'da ASan.

**Editörde yeniden adlandırma (kullanıcı bildirdi, 2026-12-28; acil değil):** F2 çalışmıyor, dil sunucusunda hiç yazılmadı. 2.1'de ya da araya sığarsa daha önce. Önce "kullanımları bul" açık dosyayı import eden dosyaları da görmeli; yoksa ad öteki dosyalarda eski kalır ve program bozulur.

**2.2'ye:** `is` ve birleşik tipler (`string | int | null`; yazımı konuşulacak). **Yapılmayacak:** struct'ın `Map` anahtarı olması.
