# saQut v2: kararlar

> Kararların **tek doğruluk kaynağı** bu dosyadır. Planlar, durum ve açık sorular `PLAN.md`'de.
> Derlendiği kaynaklar (2026-12-18): eski `docs/HANDOFF.md` §4, `docs/LANGUAGE.md`, `docs/open-questions.md`,
> `docs/CONFLICTS.md`, `docs/INCONSISTENCIES.md` (bu dosyalar silindi, git geçmişinde duruyor), v2 issue'ları #306–#333 ve yorumları.
> Kapanmış karar yeniden açılmaz. Burada olmayan bir konu karara bağlanmamıştır: tahmin edilmez, `PLAN.md`'ye soru yazılır.
>
> Numaralar: **K-n** = eski `HANDOFF.md` §4 madde n (aynı numara korunur; commit ve belgelerdeki "HANDOFF #n" atıfları
> K-n'ye karşılık gelir); K-52 ve sonrası issue'lardan eklenenlerdir. **L-x.y** = eski `LANGUAGE.md` madde x.y.
> "değişti" notu olan maddelerde yalnız son hâl geçerlidir.

## 1. Konumlandırma ve hedef

- **K-27** Hedef: OOP + generics, hız odaklı sistem dili. JIT; ileride AOT/wasm. Derleme hızı önemsiz; çalışma hızı ve kararlılık öncelikli.
- **K-52** "Linux'un C#'ı, C++'ın kardeşi". Asıl değer çalışma ortamıdır. **Yalnız Linux** hedeflenir. (#306)
- **K-53** İlk hedef uygulamalar: not defteri, küçük medya oynatıcı, küçük kod editörü, komut satırında xml/json/csv ayrıştırıcı. Sonra: web sunucusu, dns, udp/tcp, basit redis. (#306)
- **K-54** "Pil dahil" stdlib: SDL, masaüstü ve ağ modülleri standart kütüphanede gelir. (#306)
- **K-55** Tek ikili dağıtım: derleyici + JIT + runtime + stdlib tek dosya, `/usr/bin`'e atılır, `saqut main.sqt` anında çalışır. Ana ikili ~100 MB'a kadar. AOT: `saqut build main.sqt` tek ELF üretir; sistemde derleyici/linker/devel paketi gerekmez (gömülü LLD + glibc stub). Opsiyonel kütüphaneler (SDL, OpenSSL, libsodium) gömülmez, çalışma anında `dlopen` ile tembel yüklenir (sistem `.so` ya da `--bundle`). (#306, #324)
- **K-130** Lisans MIT (2026-12-22, kullanıcı). `v2` dalı için geçerli; `1.0.1` dalı kendi eski lisansında kalır.
- **K-131** Kanal üyeleri (2026-12-22, kullanıcı): `ch.length` (alınmayı bekleyen değer sayısı, 0…kapasite; uyuyan göndericinin değeri sayılmaz, kapasite 0'da hep 0) ve `ch.capacity`; ikisi salt okunur. `trySend` yok; `send` dolu kanalda uyur. `length` okunduğu anda doğrudur, güvence değildir.
- **K-132** FFI davranışları (2026-12-22, kullanıcı onayı): (1) başarısız olabilen işlem `Result` döndürür, `Result<void>` eklenir; (2) `removeDirectory` yalnız boş dizini siler, özyinelemeli silme ayrı `removeAll`; (3) `exit(n)` çıktıyı boşaltır ve hemen biter, thread'leri beklemez; (4) metin sınırdan olduğu gibi geçer: arka planda çevirme, doğrulama, düzeltme yok; dosya okuma `byte[]` verir, UTF-8/Latin-1 encode/decode geliştiricinin çağırdığı ayrı fonksiyonlardır. Sıra: dosya sistemi, işletim sistemi bilgisi, süreçler, en son ağ. **Mimar:** ilk sürüm düz `extern "C"` sembol (bitcode yok); hazır olma beklemesi (süreç boruları, süreç bitişi, sinyal, dosya izleme, terminal, soket) havuzda değil tek `epoll` bekçisinde, havuz yalnız normal dosya işi yapar. Süreç yüzeyi (bayt akışı tipi mi kanal mı) kod yazılmadan kullanıcıya gösterilir. Ayrıntı: `docs/research/hazirlik-ffi-lsp-dap.md`.
- **K-133** Sonsuz generic (2026-12-22, mimar): tip parametreleri grafında genişleyen kenar taşıyan döngü (`N<T>` içinde `N<T[]>`) derleme hatasıdır (`InfiniteGeneric`, Go/.NET kuralı), örneklenmese de. Derinlik sayacı yok.
- **K-134** Sürüm kipinde kalan denetimler (2026-12-22, mimar; K-80'i tamamlar): `MIN / -1` ve `MIN % -1` iki kipte de panic verir (donanım tuzağı, sıfıra bölme gibi); kaydırma miktarı ≥ genişlik iki kipte de panic (2.7). Sürümde sonsuz özyineleme, LLVM döngüye çevirirse yığın taşması yerine bitmeyebilir; kabul.
- **K-135** Hata ayıklayıcının tekniği (2026-12-22, mimar; hedef kullanıcının: kesme noktası programı yavaşlatmaz, LLDB'ye bağımlılık yok): `saqut dap` programı ayrı süreçte, iyileştirmesiz derleyip `ptrace` ile izler. Kesme noktası tek baytlık `int3`; satır, değişken ve tip bilgisi JIT'in verdiği DWARF'tan LLVM'in okuyucusuyla alınır. Runtime'a hata ayıklama kodu girmez. Adım, OS thread'ini değil green thread'i izler. Bir thread durunca hepsi durur. x86-64'e özgü kısım tek dosyada kalır.
- **K-136** Editör araçlarının sınırı (2026-12-22, mimar): dil sunucusu yalnız `src/language/Analysis.h`'yi, hata ayıklama bağdaştırıcısı yalnız `src/debugger/Debugger.h`'yi bilir; ikisi `src/support/MessageStream.*` ileti katmanını paylaşır. Protokol bilgisi bu arayüzlerin altına inmez.
- **K-56** Ajan dostu iç gözlem: `saqut tokens`, `saqut ast`, `saqut ir`, açık uyarılar, yerleşik `saqut docs`; ajan dili komuttan öğrenir. MCP sunucusu düşük öncelik, CLI yüzeyinin ince sarmalayıcısı. (#306, #325–#327)

## 2. Mimari ve IR

- **K-1** Katmanlar: Frontend → HeavyIR → LightIR → LLVM. Backend'e kavram değil mekanizma eklenir.
- **K-2** LightIR: SSA'sız/phi'siz LLVM alt kümesi, tipler açık, parser çıkarım yapmaz.
- **K-3** HeavyIR'da sınıf, generic, closure yok; frontend desugar eder.
- **K-4** `opt<T>` null olabilen tek tip; düz obj/string/array asla null değil.
- **K-5** string: değiştirilemez, UTF-8, NUL sonlu (NUL `len`'e sayılmaz).
- **K-44** Frontend kütüphane olarak yazılır; LSP ile derleyici aynı kodu kullanır; parse hata toleranslı.
- **K-57** HeavyIR Builder API'si (`src/heavyir/Builder.h`) tek kurma yolu; `.hir` ayrıştırıcısı da onu kullanır. (#310)
- **K-58** `as<wrap>` için backend dönüşüm komutu (`conv_wrap`, mekanizma) eklenecek; bugün frontend birkaç komutla kuruyor. (#332 onayı)
- **K-72** Modül düzeyi değişken mekanizması (2026-12-18): HIR'da modül düzeyinde `global T @ad` bildirimi; okuma `global_load` (ödünç değer, `field_get` gibi), yazma `global_store` (değeri sahiplenir, `field_set` gibi; eski değeri okuyup bırakmak frontend'in işidir: oku → yaz → release). Yığın referansı ailesi (`var_ref`/`ref_*`) globale UYGULANMAZ, onun kaçamama kuralı ayrı kalır. Başlangıç değeri sıfır; ref tipli globalin başlatılmadan okunmaması frontend'in garantisidir (L-11 başlatılmadan kullanım analizi), backend sıra bilmez. Frontend bir başlatma fonksiyonu üretir ve `main`'den önce çağırır; program normal bittiğinde ref tipli globaller ters sırayla bırakılır (sızıntı sayacı sıfır kalır). Globaller isolate'e yereldir (K-29).

## 3. Bellek

- **K-6** Açık retain/release (Swift SIL modeli), atomik değil. Backend RC eklemez/silmez (rc-opt hariç).
- **K-7** İteratif drop: `rc` alanı ölü listesi olarak yeniden kullanılır. — **ek (2026-12-21):** T-B'de "tembel bırakma" denenebilir (K-108): ölen nesnenin çocukları, o bellek yeniden ayrılırken azaltılır. Ölçümle kazandırırsa ve bekleyen çöp sınırlıysa benimsenir.
- **K-8** Heap başlığı `{rc, desc}`; `desc` sürümlü, salt okunur tip tanımlayıcısı.
- **K-9** `docs/heavyir-ownership.md` sahiplik için tek kaynak; her komutun tabloda satırı olmak zorunda (test).
- **K-10** Geç başlatma: `var T $x = uninit` + `init`, verifier'da kesin atama analizi.
- **K-11** `array_new_zero`: yalnız sıfırın geçerli olduğu tiplerde.
- **K-12** RC optimizasyonu HeavyIR'da `rc-opt` geçişi (bugün: blok içi, Kural A/B).
- **K-39** RC iyileştirme sırası: önce borrow parametre varsayılanı, sonra Perceus tarzı reuse.
- **K-40** (kaldırıldı, 2026-12-18) RC döngülerinde ne yapılacağı yeniden karar verilecek (`PLAN.md`); `weak` kararı ve #319 silindi. — **değişti (2026-12-20):** K-94, K-95.
- **K-93** RC kalır, tracing GC yok (2026-12-20). Gerekçe: belirleyici bırakma (dosya/soket/kilit kapsamda kapanır), stack haritası gerektirmez, C hızı ilkesi, mevcut altyapı. Ayrıntı `docs/ADR.md` ADR-1. — **kesinleşti (2026-12-21, T-0/T-0b ölçümü):** RC kalır, karar artık ölçüme bağlı değildir. Kanıt: sayaç işlemleri süreyi belirlemiyor (düğüm başına 7 → 1 retain+release, süre farkı < %2); C'ye 2× farkın büyük kısmı glibc malloc'tan (boyut sınıflı ayırıcıyla binary-trees C'ye 1,13×); kalan fark ölü nesneye dokunma (çocuk sayacı azaltırken önbellek ıskalaması, örneklerin %21'i) ve bırakma sırası (C'de aynı sıra +%34). NORC'a oran (1,98 / 1,81) ideal GC tavanına göredir; gerçek GC büyük canlı yığında işaretleme/kopyalama öder, bu yüzden GC üstünlüğü kanıtlanmadı. GC sorusu yalnız ileride gerçek bir GC prototipi ölçümüyle yeniden açılabilir.
- **K-94** RC döngüleri (PLAN S2 kapandı, 2026-12-20): yalnız döngü kurabilen tiplere uygulanan, isolate başına çalışan döngü toplayıcı (Bacon-Rajan deneme silmesi, Nim ORC yaklaşımı). Backend HIR tip grafiğinden "döngülü olabilir" bilgisini çıkarır (statik tipe atanabilen tüm somut alt tipler, önek tipi ve `anyobj<T>` dahil); döngüsüz tipler sıfır maliyet öder. Döngülü tipte sayaç sıfır olmayan bir değere düşünce nesne aday olur; toplayıcı safepoint ya da ayırma noktasında koşar. Kipler: `auto` (varsayılan), `manual` (`collectCycles()`), `off` (debug'da isolate sonunda sızan döngü raporu); program düzeyinde seçilir, isolate başlatılırken ezilebilir. ADR-1.
- **K-109** Döngü adayı maliyeti (2026-12-21, kullanıcı onayladı). T-A ölçümü: öz döngülü ağaç tipinde (`Tree { left : opt<Tree> }`) her geçici retain/release çifti aday kaydı üretti; binary_trees +%23, tree_parse +%145 (T-A öncesine göre). Karar:
  (1) **Sayaç kelimesi:** sayı bit 0–31, aday tampon indeksi bit 32–58 (ADR-5 değişti). Adayken ölen nesne tampondan O(1) çıkar; tamponda ölü nesne (zombi) kalmaz. Retain'de 32 bit sayı taşması panic verir (bellek güvenliği, soğuk dal).
  (2) **Geçici ödünç kuralı:** aynı fonksiyonda bir değeri ödünç kopyalayan retain ile onu dengeleyen release (ödünç alınan değerin yerelde tutulması, çağrı argümanı için geçici retain) bir çifttir; çiftin release'i aday kaydı yapmaz. Ancak retain anında okunan isolate toplama sayacı release anında değişmişse (arada toplama koştuysa) release normal kurala döner. Gerekçe: ödünç değer canlı bir yerden okunur; çift kendi eklediğini geri alır; arada nesneyi çöp yapan başka bir release zaten aday kaydı yapar; arada koşan toplama onu canlı görüp tampondan çıkarmış olabilir, sayaç karşılaştırması bunu kapatır.
  (3) **Toplama tetiği** (K-94 eki): tampon ≥ canlı nesne/2 ve verimsiz toplamada ×4 geri çekilme; sabitler `config.h`'de.
  (4) `collectCycles()` toplamanın bıraktığı string dışı tüm grafik düğümlerini (obj, dizi) sayar.
  **Kullanıcıya işaret yok:** `acyclic` gibi tip niteleyicisi reddedildi (bellekle ilgili bir sorunu geliştiriciye sormak RC'nin amacına ters). `weak<T>` isteğe bağlı hızlandırmadır: gerçek geri referansı `weak` yapan toplayıcı maliyetinden kurtulur, yapmayan sızıntı değil yalnız biraz yavaşlık alır. Yalnız `weak` modeli (Swift) reddedildi: unutulan `weak` sessiz sızıntıdır. Hedef: işaretsiz ağaç bench'leri ve tree_build T-A öncesine göre ≤ %5.
- **K-110** rc-opt kural C, son kullanımda taşıma (2026-12-21, kullanıcı onayladı): blok içinde `retain A … release V` (A, V'nin kendisi ya da `opt_unwrap`/`opt_some`/`copy` takma adı) silinir; aralıkta sayaç düşürebilecek komut (release, call, array_pop …) yok, V aralıkta ve release'ten sonra okunmuyor/yazılmıyor, A'nın en çok bir taşıyan kullanımı var. Dar istisna: release, retain bloğunun her ardılının başındaysa (ardılın tek öncülü o blok, arada nötr komutlar) blok dışına da uygulanır. Genel bloklar arası hâli PARKING P3. `docs/heavyir-lowering.md`. — **düzeltme (2026-12-21, birleştirmede bulundu):** "net sıfır" gerekçesi döngü toplayıcı için eksikti. Release, nesnenin son dış referansının düştüğü andır ve aday kaydının tek tetiğidir; değer var olan bir yığın nesnesine (`field_set`, `array_push`, `array_push_reserved`, `array_set`, `array_fill`) taşınırsa ve oradaki tek referans bir döngünün parçasıysa (`node.kids.push(node)`) çift silindiğinde döngü sızar. Kural: **döngülü olabilen tipte, taşıyan kullanım yığın yazması ise çift silinmez.** Taşıyan kullanım `ret`, `init`, `opt_some`, `global_store`, `obj_new`/`struct_new` alanı ya da `owned` parametre ise silinebilir: hedef ya kökdür ya yeni kurulan nesnedir, döngü kapanamaz (K-112 gerekçesi).
- **K-111** Sahipli (`owned`) parametre (2026-12-21, kullanıcı onayladı): HIR parametre niteliği; girişte +1 sahipli, her yolda taşınır ya da bırakılır; çağıran sonradan kullanılmayan +1 geçiciyi doğrudan verir, diğerlerini çağrıdan önce retain eder (Swift kurucu argümanları, Nim `sink`, Perceus). Frontend bugün yalnız kurucu `init` fonksiyonlarında çıkarır ve **katıdır**: parametre gövdede tam bir kez, bütün olarak `this.f = p` ya da `super(p)` olarak geçmeli; iki alana saklanan ya da ayrıca okunan parametre ödünç kalır (genişletme PLAN PARKING). Sanal metot, interface, lambda ödünç kalır. `docs/heavyir-ownership.md` §d.
- **K-112** Döngü analizinde kuruluş kenarları (2026-12-21, kullanıcı onayladı): `obj_new`/`struct_new` ile kurulan alan kenarı döngüyü kapatamaz (nesne o an yoktur, ona işaret eden yoktur); bir obj alan kenarı ancak modülün (std dahil) herhangi bir yerinde o alana `field_set` varsa değişebilirdir; dizi eleman kenarları her zaman değişebilir. Tip ancak içinde değişebilir kenar olan bir SCC'deyse "döngülü olabilir". Kurucu-yalnız ağaçlar işaretsiz döngüsüz olur. Ölçüm (2026-12-21, K-109 hedefi): K-110+K-111+K-112 ile T-A öncesine göre binary_trees −%2…−%5, tree_build −%7…−%9, aday 0. tree_parse için ilk ölçülen +%1,2 sızan döngüye dayanıyordu (K-110 düzeltmesi); düzeltmeyle +%17, aday 19,2 M. K-113 ile T-B'de kapatılacak. Taşma kontrolü kalır (kaldırmanın etkisi gürültü düzeyinde).
- **K-113** Aday kaydı tamponsuz (2026-12-21, mimar kararı; T-B'de ayırıcıyla birlikte uygulanır): aday = sayaç kelimesinde bir bit (bugünkü BUFFERED biti, "mor"); tampon dizisi, tampon indeksi ve ölü adayı tampondan çıkarma kalkar. Toplayıcı adayları isolate yığınının sayfalarını gezerek bulur (T-B ayırıcısı yürünebilir olmalı: boş blok işareti, büyük nesneler ayrı listede). Tetik: mor bit sayacı ve canlı yığın payı, verimsizlikte geri çekilme (K-109/3). Döngülü olabilen tipte yığın yazmasıyla taşınan değer (K-110 düzeltmesinin silmediği çift) sayaç düşürmeden mor bit alır; böylece K-110 bu çiftleri de silebilir. Sayaç tekrar bit 0–58 olur, retain taşma kontrolü kalkar (K-109/1 değişir). Gerekçe: kayıt maliyeti başlığa bir OR'a iner (azaltma zaten o önbellek satırına dokunuyor), ölü nesne için iş yok. Ölçüt: aynı ikilide döngü mekanizması açık ile kapalı (deney anahtarı) arasındaki fark tree_parse, binary_trees ve tree_build'de ≤ %5. Tutmazsa ölçümle rapor, bugünkü tampon tasarımı kalır.
- **K-95** `weak<T>` vardır, zorunlu değildir (2026-12-20): doğruluk ona dayanmaz. `w.get()` `opt<T>` döner; isolate'e yereldir, isolate'ler arası gönderilemez. ADR-1.
- **K-59** Frontend RC güvencesi: `heavyir-ownership.md` §b'deki 12 RC kuralının her biri mutasyonla bozulduğunda bir test düşmek zorunda (kalıcı frontend kabul şartı). (eski Q11, #307, #312)

## 4. Güvenlik ve hata

- **K-13** Taşma, sıfıra bölme, sınır aşımı panic verir; kapatılamaz. — **değişti (2026-12-17):** `as` dönüşümü panic vermez (§9 L-3).
- **K-14** Panic kurtarılamaz (unwinding yok). Hata modeli: `Result` + panic.

## 5. Debug

- **K-15** SrcLoc tüm katmanlarda taşınır. Debug etiketleri semantikten ayrı satırlar.
- **K-16** DWARF hem JIT (ORC GDB JIT arayüzü) hem AOT'de; tipler `saqut::` ad alanında; `.saqut_debug` bölümü.
- **K-17** lldb ve llvm-dwarfdump test bağımlılığı zorunlu: yoksa test FAIL, atlanmaz.
- **K-22** `saqut dap`: liblldb SB API üzerinde; sınıflar DWARF `class_type`. — **geçersiz (2026-12-22, kullanıcı):** LLDB'ye bağımlılık yok, hata ayıklayıcıyı kendimiz yazarız.

## 6. Eşzamanlılık (karar verildi, uygulanmadı)

- **K-18** Gelecekte M:N zamanlayıcı (G/M/P, kooperatif, sabit mmap stack, chan ile move, `shared<T>` atomik RC); ayrıntı K-29–K-34. — **değişti (2026-12-20):** green thread'ler kendi isolate'inde kalır (taşınmaz); paralellik isolate'lerle (K-84, K-99). Kesme var (K-98).
- **K-19** I/O: io_uring + epoll yedeği; API senkron görünür, async/await renklenmesi yok.
- **K-29** Isolate modeli; normal RC atomik değil. Go tarzı green thread, renklenme yok. v2.0: tek OS thread + green thread'ler; I/O ve FFI ayrı OS-thread havuzunda. — **değişti:** K-84 (isolate = OS thread, birden çok isolate).
- **K-30** Thread'ler arası gönderim, gönderim anında 4 açık seçenekle: **move** (backend'de `rc == 1` kontrol opcode'u), **copy** (derin kopya), **share** (grafik derin dondurulur, başlık bayrağı, atomik RC, donmuşa yazma panic), **`mutex<T>`**. Engelsiz paylaşım yok.
- **K-31** Frontend move-sonrası kullanımı statik yakalar.
- **K-32** Zamanlayıcı: tek OS thread'de FIFO kuyruk + boşta io_uring yoklama, asm context switch; döngü geri dönüşlerinde `safepoint` (sayaç + yield).
- **K-33** Blocking FFI: keyword yok; Go tarzı syscall bayrağı + sysmon devri. — **değişti (2026-12-21):** K-107.
- **K-34** Green thread başına büyük sanal mmap stack + guard page; taşmada panic.
- **K-66** Thread'ler arası move/copy/share/mutex (#322) backend'in veri paylaşım planıdır: değerin öbür thread'e nasıl geçeceğini belirleyen tek bir işaret gibi çalışır, RC buna göre davranır. 2.0 frontend'i thread sözdizimini uygulamaz. (2026-12-18) — **değişti (2026-12-20):** frontend thread yazımını uygular (K-102).
- **K-60** Thread gönderimi çağrı yerinde yazılır: `channel.send(move a)` / `channel.send(copy a)`; işaretsiz `send(a)` hata. Lambda kaçamadığı için görev lambda ile başlatılamaz (üst düzey fonksiyon + move/copy argüman). (#309 t1/9, t4) — **değişti (2026-12-21):** K-105 (gönderim her zaman tüketir, `move` işareti yok; görev blokla başlatılır, K-97).
- **K-96** Isolate yığınları ve gönderim (2026-12-20, K-30 ve K-86'ya ek): her isolate'in kilitsiz kendi yığını vardır, ölünce toptan bırakılır. Isolate'ler arası gönderimde küçük grafik kopyalanır (paylaşım ve döngü yapısı korunur); büyük tampon (eşik `config.h`) `move` ile ve tekilse sahiplik devriyle, kopyasız gider. Ölen isolate'in tuttuğu paylaşılan tutamaçlar (shared, kanal, mutex, atomic) isolate başına sayaç tablosuyla düşürülür; ölüm anında tutulan mutex zehirli işaretlenir, sonraki kilit `Result` hatası görür. Gerekçe: yerinde taşınan grafik gönderenin toptan bırakılan bölgesinde kalırdı ve iç düğümler atomik olmayan sayaçla iki thread'den yazılabilirdi. ADR-2.
- **K-97** Yapılandırılmış eşzamanlılık varsayılan (2026-12-20): green thread ve isolate bir `scope` bloğu içinde başlatılır, scope hepsi bitmeden bitmez; kapsamsız başlatma açıkça yazılır (`detached`). Başlatma anında yakalanan değerlerin anlık görüntüsü alınır (sayı kopyalanır, referans retain edilir); ebeveynin yerellerini sayaçsız ödünç almak güvenli değildir (ebeveyn çalışmayı sürdürür). Join edilmemiş ve panic ile ölmüş isolate scope sonunda ebeveyni panic ile durdurur. ADR-3. — **değişti (2026-12-21):** yakalama kuralı K-106.
- **K-98** Green thread kesmesi varsayılan açık (2026-12-20): döngü geri dönüşü ve fonksiyon girişinde safepoint bayrak kontrolü; `--preempt=off` ile kapanır. Green thread stackful'dur, async/await yoktur; panic'i kendi isolate'ini öldürür. Tüm thread'ler uyuyor ve bekleyen zamanlayıcı yoksa program deadlock tanısıyla durur. ADR-3.
- **K-99** Thread API'si (GOMAXPROCS karşılığı, 2026-12-20): aynı anda çalışan isolate sınırı (varsayılan CPU sayısı), stack boyutu, kesme açık/kapalı, CPU sayısı, sayaçlar std'de (`thread` modülü) ve CLI'da. Bloklanan isolate çalışma yuvasını bırakır (sınır deadlock üretmez). ADR-3.
- **K-100** Ödünleşim ilkesi (2026-12-20): performans/güvenlik/konfor arasında kararsız kalınan yerde, ayarlanabiliyorsa seçimi geliştirici yapar (CLI, `config.h`, std API); varsayılan güvenli ve konforlu taraftır. Bellek güvenliği hiçbir ayarla kapanmaz. ADR-4. — **değişti (2026-12-21):** öncelik sırası hız, sonra konfor; determinizm hedef değil. Varsayılanlar hızlı taraftır, bellek güvenliği yine hiçbir ayarla kapanmaz. Döngü toplayıcı varsayılanı `auto` kalır.
- **K-101** Sıra (2026-12-20): RC döngüleri → isolate altyapısı (yığın, TLS'siz erişim) → green thread → isolate'ler arası → FFI en son. Öne/geri alma yok. Green thread testleri sahte bir bloklayan çağrıyla yapılır. RC ve thread'ler "mükemmel" olmadan sonraki aşamaya geçilmez.
- **K-102** Thread'lerde frontend konforu (2026-12-20): frontend tip ve veri sızıntısında katıdır, ama thread açmak ve thread'ler arası veri göndermek kolay olmalıdır; bunun için dile yeni tip/anahtar sözcük eklemek serbesttir. Altyapıyı etkileyen yazımlar sorulur (ADR-7).
- **K-103** Safepoint değişmezleri (2026-12-21; green thread'ler arası ödünç güvenliği bunlara dayanır, ADR-8):
  1. Safepoint yalnız fonksiyon girişinde ve döngü geri dönüş kenarında bulunur; HIR doğrulayıcısı başka yerde reddeder. Sinyalle/asenkron (komut ortasında) kesme yapılmaz.
  2. Yoklama: `load volatile` bayrak + soğuk dalda opak, dış, `noinline` `rt_yield_preempted` çağrısı. Yield fonksiyonu `memory(none)`/`inaccessiblememonly`/`readonly` bildirilmez; bağlam değiştirme opak kalır (ayrı `.S` ya da `"memory"` clobber'lı asm), runtime satır içine alınsa bile.
  3. rc-opt (bugün ve çağrılar arası hâli) safepoint'i çağrı gibi engel sayar; retain/release çifti safepoint'in iki yanından silinmez.
  4. Başka green thread'lerin görebileceği belleğe işaret eden parametreye `noalias` konmaz; yoklama içeren fonksiyona `readonly`/`readnone`/`nosync`/`nofree` konmaz; değişebilen alana `!invariant.load` konmaz.
  5. Alan/eleman/parametreden gelen ödünç değer çağrı boyunca retain edilir (heavyir-ownership.md §b kural 1–2); geçici değer döngü geri dönüşünü aşmaz (blok-yerel `%`). Bu iki kural ve (1) birlikte, safepoint'te kardeş thread'in yaptığı yeniden atamanın ödünç değeri sarkıtamayacağını garanti eder.
- **K-104** RC/GC ölçüm kapısı (2026-12-21): döngü toplayıcıdan (T-A) önce NORC tavan ölçümü yapılır: sayaç işlemsiz, önceden doldurulmuş (`MAP_POPULATE`; boyut, sayaç kipiyle ölçülen toplam ayırmanın 1,1 katı) bump ayırıcılı deney derlemesi; doldurma süresi zamanlayıcı dışında; THP iki kipte aynı. binary-trees küçük (L2'ye sığan) ve büyük (L3 üstü) derinlikte ayrı raporlanır, **karar büyük boydan**. RC payı = normal/NORC − 1: ≤ %20 RC kalır; %20–40 önce RC iyileştirilir (#317, #318, ertelenmiş sayaç) ve yeniden ölçülür; iyileştirme sonrası ≥ %40 ise isolate başına Immix prototipi yazılır, ≥ 1,3× hız ve ≤ 2× bellekte geçilir. Nesne başına retain+release > 4 ise önce frontend fazlası düzeltilir. Ölçüm bitene kadar K-93 "ölçüme bağlı"dır. — **değişti (2026-12-21):** ilk kriter yanlıştı: "normal/NORC" sayaç işlemlerini değil bellek yönetiminin tamamını (malloc/free + bırakma yolu + sayaç) ölçüyor; T-0'da sayaç işlemlerinin süreye etkisi ölçülemeyecek kadar küçük çıktı (düğüm başına 7 → 1 retain+release, süre aynı), fark ayırıcı ve bırakma yolundan. Yeni kriter (T-0b): boyut sınıflı hızlı ayırıcılı saQut (`fast`) ile NORC karşılaştırılır; büyük binary-trees ve ağaç-ayrıştırma bench'inde `fast`/NORC ≤ 1,5 ise RC kalır, > 2,0 ise isolate başına tracing GC prototipi ciddi aday olur, arası birlikte değerlendirilir. C (malloc/free) karşılaştırması bilgi amaçlıdır, kapı değildir (K-74). Nesne başına retain+release > 4 kuralı kaldırıldı (süreyi belirlemiyor). — **kapandı (2026-12-21):** ölçüm kapısı kaldırıldı (K-93 kesin). Ayırıcı hedefleri T-B'nin performans hedefidir (K-108), GC kapısı değildir.
- **K-105** ~~Gönderim her zaman tüketir (2026-12-21, K-60'ın yerine)~~ — **değişti (2026-12-22, K-120/4):** `copy`/`share`/`move` gönderim noktasında açık yazılır; `copy`/`share` sonrası değer kullanılabilir kalır, yalnız `move` tüketir. Tarihçe: `ch.send(x)` ve isolate yakalama listesindeki ref yerel tüketilir; sonrası kullanım derleme hatası (K-31). Alan/eleman/parametre doğrudan gönderilemez (taşınacak yer yok): `copy x` ifadesi derin kopya üretir, kopya tüketilir. `move` işareti yoktur. Kopya mı devir mi runtime'ın iç işidir (K-96), gözlemlenebilir fark yoktur. Sayılar ve tutamaçlar (kanal, shared, mutex, atomic) olduğu gibi geçer.
- **K-106** Spawn yakalama kuralı (2026-12-21, K-97'nin yakalama kısmının yerine): bir `scope` içindeki `spawn`'a yakalanan yerel, scope bitene kadar hem çocukta hem ebeveynde salt-okunurdur (frontend statik denetler); yakalama sayaçsız ödünçtür (retain yok). Nesnenin alanları yazılabilir; alan üzerinden ödünç güvenliği K-103'e dayanır. `spawn detached` yakalananları retain eder (anlık görüntü). Isolate yalnız açık yakalama listesini alır, ödünç alamaz. Green thread isolate değiştirmez; havuz isolate'lerden oluşur.
- **K-107** Bloklayan FFI ve I/O (2026-12-21, K-33'ün yerine): ayrı OS thread'lerde (io_uring + epoll yedeği) yürür; green thread park eder, tamamlanınca kendi isolate'inde devam eder. Isolate OS thread değiştirmez (devir yok). Green thread testlerindeki sahte bloklayan çağrı aynı yolu kullanır.
- **K-115** Safepoint döngü bölme (2026-12-21, mimar kararı; K-103'ün uygulama ayrıntısı): T-C ölçümünde döngü geri dönüş yoklaması sayılı iç döngülerde vektörleştirmeyi bozdu (aynı ikili `--preempt=off/on`: foreach_sum 347 → 647 ms, array_map +%44). Yineleme sayısı döngü girişinde belli olan döngüler (for-each, sınırı döngüde değişmeyen sayılı `for`) parçalara bölünür: iç döngü en çok N tur (`config.h`, başlangıç 4096) yoklamasız koşar, yoklama dış döngüdedir. Diğer döngüler her geri dönüşte yoklar. Ölçüt: aynı ikilide `--preempt` açık/kapalı farkı referans bench'lerde ≤ %3. Kesme gecikmesi üst sınırı = N tur. PARKING'deki madde kapandı. — **ek (2026-12-21, ölçüm sonrası):** bölmeden sonra array_map +%59 (std `map`'te for-each indeksi ile ayrı `at` sayacı bölünmüş döngüde birleşmiyor), string_split +%14 (sayılamayan std döngüleri). Kural: **`std/` içindeki, döngü gövdesinde kullanıcı kodu (lambda parametresi) çağırmayan döngüler geri dönüş yoklaması almaz** (fonksiyon girişi yoklaması kalır); gecikmeleri girdinin boyuyla sınırlıdır, bir C kütüphane çağrısı (`memchr`) gibi. Kullanıcı lambdası çağıran std döngüleri (`map`, `filter`, `forEach` …) normal kurala uyar; `map`'in tek sayaçla yazılması std işidir. `--preempt` varsayılanı açık kalır (K-98). Bunun için yeni gizli std ilkeli `__foreach_index()` (yalnız `std/` içinde, yalnız bir for-each gövdesinde; en içteki for-each'in o anki indeksini verir, L-6.7 boy kontrolü değişmez) kabul edildi (2026-12-21, mimar kararı; K-73 gizli ilkel kuralı).
- **K-114** Thread yazımı, ilk kararlar (2026-12-21, kullanıcı; ADR-7'nin 5–10. soruları açık): — **değişti (2026-12-22, K-120):** spawn öne çekildi, `scope` yok, yazım `spawn f(args)`. — **değişti (2026-12-21, K-116):** yanlış anlaşılmıştı. `scope`/`spawn` şimdi yapılmaz, PLAN PARKING'e geçti; yapıldığında panic bildirimi `spawn { … } else …` ile olur, `else`'e "kapandı" bilgisi null olarak gelir. Aşağıdaki (1)–(4) ertelenen spawn tasarımının notudur; (5) kanal modeli geçerlidir.
  (1) `scope { spawn { … } }`: `spawn` yalnız bir `scope` içinde; dışında `spawn detached { … }`. Her scope yalnız kendi içinde doğrudan başlatılanları bekler. `spawn` green thread açar; kullanıcı OS thread görmez, tek ayar `setMaxRunning`.
  (2) Döngü başlığı değişkeni spawn'a her tur ayrı bağlanır (her turun kendi kopyası). Diğer yakalananlar K-106'daki gibi scope bitene kadar salt-okunur.
  (3) **`task<T>` yok.** Spawn değer döndürmez: `yield`, `join`, `task<T>` yok. Sonuçlar yalnız tipli kanallarla döner (`channel<Mesaj>`, mesaj tipi kullanıcının struct/class'ı). Bitişi scope sonu bekler.
  (4) **Panic, Erlang modeli** (K-86'yı green thread düzeyine indirir): panic yalnız o green thread'i öldürür; aynı isolate'teki diğer green thread'ler sürer. Panic'i sahibi olan scope yakalar ve scope bitince yukarı taşır (ebeveyn green thread o noktada panic'ler). Isolate'lerde `join` yok; isolate panic'inin bildirimi 7. soruyla birlikte açık.
  (5) Kanallar thread'lerden bağımsızdır (Go): bir thread birden çok kanala yazar/dinler, birden çok thread bir kanalı paylaşır.
  Ertelenenler PLAN PARKING'de: spawn tutamacı, `spawn … then`, aktör sınıfları, `select`.
- **K-117** Boş sayfa havuzu süreç genelinde (2026-12-21, mimar kararı, T-B): isolate yığınının boş sayfa önbelleği isolate başına 64'ten 1024 sayfaya çıkarılınca binary_trees 1392 → ~1000 ms oldu (sayfa başına `munmap`/`mmap` kalktı). Ama isolate başına 64 MiB boş bellek çok isolate'li (aktör) programda kabul edilemez. Karar: isolate başına küçük yerel önbellek (`config.h`, 16 sayfa) + süreç genelinde sınırlı ortak havuz (`config.h`, 1024 sayfa = 64 MiB toplam); yerel önbellek taşınca ortak havuza, havuz dolunca `munmap`. Ölçüt: binary_trees ve tree_parse bugünkü süreye göre ≤ %3.
- **K-116** ~~Şimdiki thread modeli: sınıf tabanlı thread'ler, aktör modeli (2026-12-21, kullanıcı)~~ — **geri alındı (2026-12-22, K-120):** aktör/sınıf modeli tamamen bırakıldı. Aşağısı tarihçedir:
  (1) `class X extends Actor` (taban sınıf adı `Actor` ya da `Thread`, açık) ve `onStart` / `onMessage` / `onStop` metotları. Thread `stop` ile durdurulabilir.
  (2) Mesajlar tiplidir: kullanıcının struct/class'ı, iki tarafta import edilir, frontend uyumu denetler.
  (3) **Panic:** thread anında kapanır, diğerleri etkilenmez. Geliştiriciye yalnız "kapandı" bilgisi gider (`onStop`), sebep gönderilmez; yeniden kurmak geliştiricinin işi. stderr raporu, panic taşıma gibi ek mekanizma yok. Kapanan kanaldan `receive` null döner.
  (4) **Soket/sunucu API'leri:** gelen bağlantı ya da mesaj için kullanıcı thread açmaz, işleyici verir. Çalışma zamanı her seferinde yeni thread açmaz: o anki thread boştaysa onu kullanır, doluysa yeni thread açar ya da başka thread'i kullanır.
  (5) **Kanal:** `thread` modülü import edilir, kanal oradan gelir: `Channel<JobClass>(16)`, kapasite verilir.
  (6) **İstek-cevap:** cevap ayrı bir mesaj olarak gelir (Erlang/Akka `tell`); `ask` yok, bekleyen çağrı yok. Gerekirse cevap kanalı mesajın alanı olarak gönderilebilir.
  (7) Taban sınıf adı **`Actor`**.
  (8) Bir aktör birden çok mesaj tipi alır: her tip için ayrı `onMessage(m : Tip)`. Gönderilen tipin karşılığı yoksa derleme hatası.
  (9) Aktörü kuran ve aktöre referans tutan dış kod yalnız `send` ve `stop` yapabilir; alanlarına ve metotlarına dışarıdan erişilemez.
  (10) Panic'te `onStop` yeni bir green thread'de çağrılır; o da panic'lerse sessizce kapanır.
  (11) Panic anında bellek temizliği (ölen thread'in yerellerinin bırakılması, kullanıcıya `try/catch` açmadan) mimar tarafından ölçülüp karara bağlanacak.
  Açık: ADR-7'nin 6–10. soruları.
- **K-118** ~~Aktör modeli, ikinci karar grubu (2026-12-21, kullanıcı)~~ — **geri alındı (2026-12-22, K-120).** Aşağısı tarihçedir:
  (1) **Paralellik, ara yol:** varsayılan aktörler tek yığında, tek OS thread'de koşar, mesajlar referansla geçer. `isolated` işaretli aktör kendi yığınında, başka çekirdekte koşar; ona giden mesajlar kopyalanır ya da sahipliği devredilir.
  (2) **`main` dönünce** program biter: tüm aktörlere `stop` gider, `onStop`'lar çalışır, sonra çıkış.
  (3) **`stop()`:** o an işlenen mesaj biter, kuyruktaki mesajlar atılır, sonra `onStop`. Mesaj ortasında kesme yok.
  (4) Aktör tutamacı çoğaltılabilir (yalnız `send`/`stop` yapabildiği için).
  (5) **Gönderilebilen tipler:** değer tipleri (sayı, bool, enum; string değiştirilemez olduğu için değer gibi), sahipliği devredilen nesneler (`send` = taşıma, K-105), aktör tutamaçları, `shared`/`mutex` ile sarılmış veri. Değişken yakalayan lambda ilk sürümde gönderilemez.
  (6) Ebeveyn aktör kapanınca onun kurduğu çocuk aktörler de kapanır; bağımsız yaşaması gereken aktör en üst seviyede (`main`'de) kurulur.
  (7) ADR-7'nin 6–10. soruları önerildiği gibi:
      - alan ya da eleman doğrudan gönderilmez (yerele al ya da `copy`);
      - `isolate (…)` yakalama listesi kalkar;
      - `share`/`shared<T>`, `mutex<T>` + `lock (m as x)`, `atomic<T>` kalır;
      - `thread` modülü: `Actor`, `Channel`, `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning`/`maxRunning`, `setPreemption`, `actorCount`;
      - cevap adresi mesaja `this` ile konur (tip: aktör sınıfı ya da aynı `onMessage`'ı bildiren interface);
      - kapanmış aktöre `send` `false` döner;
      - posta kutusu sınırsızdır.
- **K-119** ~~Aktör modeli, üçüncü karar grubu (2026-12-21, kullanıcı)~~ — **geri alındı (2026-12-22, K-120);** aktöre bağlı olmayan (1) ikinci Ctrl-C zorla çıkış, (5) panic'te mutex zehirlenmesi ve atomic işlemleri, (8) panic sebebinin koda gönderilmemesi genel kural olarak K-120'ye taşındı. Aşağısı tarihçedir:
  (1) **Bitmeyen mesaj:** `main` sonunda ya da `stop`'ta o an işlenen mesaj hiç bitmezse program asılı kalır (kesme yok, K-118/3). İkinci Ctrl-C zorla çıkar.
  (2) **Aktör sınıfı thread'in temsili ve API'sidir.** Kurucu ve diğer metotlar (`stop` dahil) normal sınıf mekaniğiyle, çağıran tarafta çalışır. Çalışma zamanı yalnız `onStart`/`onMessage`/`onStop` gövdelerini aktörün thread'inde koşturur, başka hiçbir metodu oraya taşımaz. Kurucuya özel yasak yok. `onStart` içinde `this.stop()` sıradan bir çağrıdır: `onStart` bitince kuyruk atılır, sonra `onStop`. Bir aktörün ebeveyni, onu kuran kodu çalıştıran aktördür (`main` ise en üst seviye).
  (3) Aynı mesaj tipi için iki `onMessage` derleme hatası. Eşleme yalnız tam tiple; alt sınıf mesajı üst sınıfın `onMessage`'ına düşmez.
  (4) `onStart` içinde bloklayan döngü sürerken aktör mesaj işlemez, `stop` da döngü bitene kadar bekler. Belgelenir, uyarı yok.
  (5) Kilit tutarken panic'leyen aktörün `mutex`'i zehirlenir; sonra onu kilitlemeye çalışan panic'ler. `atomic` adları: `get`, `set`, `add`, `sub`, `compareExchange`.
  (6) `actorCount()`, `onStop`'u hâlâ çalışan aktörü de sayar; `onStop` bitince düşer.
  (7) `main` sonunda `onStop`'lar kuruluşun tersi sırayla çalışır: önce çocuklar, sonra ebeveynler.
  (8) Panic sebebi geliştiriciye gönderilmez. Yalnız `--debug` kipinde stderr'e panic konumu yazılır; release'te hiçbir şey yazılmaz.
  Kendiliğinden kapananlar:
  - aktör panic'i çıkış kodunu etkilemez;
  - `isolated` aktörün kendi yığınında `weak` serbesttir;
  - `isolated` yalnız `Actor` alt sınıfında geçerlidir;
  - `isolated` aktöre giden mesaj taşınan nesne ve tutamaç karışımı olabilir.
  Mimar eki (2026-12-22, AK-1): `onStart` her zaman koşar; `new`'in hemen ardından `stop` gelse de `onStop` yalnız `onStart` bittikten sonra çalışır (kuyruk o arada atılır). `Channel<T>` ve `Actor` `std/thread.sqt` içinde sıradan (generic) sınıflardır, yerleşik tip değil; `onMessage` toplama, `send` tip denetimi ve dış erişim kısıtı derleyicidedir. `for (const v : T in ch)` yalnız `Channel<T>` için derleyici indirgemesidir (`receive()` `null` dönene kadar); genel yineleyici protokolü açılmadı.
- **K-120** Thread modeli, son hâl (2026-12-22, kullanıcı; K-116/K-118/K-119 geri alındı, spawn öne çekildi):
  (1) **Başlatma:** `spawn calculate(ch1, ch2, ...)`.
  (2) **İletişim yalnız kanallarla, `select` yok.** Alma iki biçimde: bloklayan `ch.receive()` ya da geri çağrı `ch.onMessage((v : int) => ...)`. Geri çağrı ve gövdesi kaydı yapan thread'de çalışır, o thread'in yerellerini yakalayabilir. Thread'ler arasında geçen tek şey gönderilen değerdir, kanal tamponundan kopyalanır. Gelen mesajların thread'in kendi işlerine önceliği yoktur. Tampon dolunca gönderen park eder; alıcı bir öğeyi aldığı anda (işlemeyi bitirmeden) gönderen devam eder.
  (3) **Kanal bir anahtar sözcüktür**, `new` ile oluşturulmaz.
  (4) **`copy x` / `share x` / `move x` tip değil, gönderim noktasında (send/spawn) anahtar sözcüktür:** `istek.send(copy b)`, `istek.send(share b)`; sonrasında `b` kullanılabilir kalır. `share` o anın donmuş, salt okunur görüntüsüdür. `move` yalnız thread sınırında (send/spawn anı) geçerlidir, fonksiyon parametresinde değil; taşıdıktan sonra kullanım derleme hatasıdır (akış analiziyle).
  (5) **Parametre geçişi V1 ile aynı:** ilkel tipler (`int`, `long`, `uint`, `string`, `bool`) kopyalanır; class/struct/array referansla geçer. "copy/move/mutex class'larda kullanılamaz" (anlamı soruldu, PLAN T-K120).
  (6) Paylaşılan yazılabilir durum için `atomic` / `mutex` + `lock`. K-119'dan kalanlar: panic'te tutulan mutex zehirlenir (sonraki `lock` panic); atomic işlemleri `get`/`set`/`add`/`sub`/`compareExchange`; panic sebebi koda gönderilmez (`--debug`'da konum stderr'e); kapanışta ikinci Ctrl-C zorla çıkar.
  Cevaplar (2026-12-22, kullanıcı; PLAN T-K120 1–8):
  (7) **Zamanlama Go gibi:** zamanlayıcı green thread'leri OS thread'lerine kendisi dağıtır; ana thread boştaysa iş ona da verilebilir, doluysa diğerlerine. Tek garanti: ana thread diğer thread'lerden etkilenmez. 100 bin thread açmak sorun olmamalı. Uyurken birden CPU yakmaya başlayan thread ayrı bir OS thread'ine alınabilir.
  (8) **Class veri değildir, gönderilemez:** class değeri `send`'e, `spawn` argümanına, kanal tipine konamaz; `copy`/`share`/`move`/`mutex` class'a uygulanamaz (derleme hatası). Struct'ta hepsi serbest. Anahtar sözcüksüz `send`: ilkel kopyalanır, struct/array taşınır. Class'ın struct alanı gönderilebilir: `send(b.boxData)` ve `send(copy b.boxData)` geçerli; `send(share b.boxData)` "duruma göre hata" (PLAN T-K120b).
  (9) `spawn f(...)` yalnız `void` fonksiyonla; argümanlar `send` kuralına uyar. `spawn` her yerde (class metodu içinde de) yazılabilir.
  (10) `main` dönünce program bütün thread'ler bitene ve geri çağrı bağlı açık kanallar kapanana kadar bekler (Node önerisi kabul).
  (11) Geri çağrı kaydeden thread'de, o thread boşken sırayla koşar: fonksiyonu dönmüşken ya da `receive`/`sleep`/dolu kanalda beklerken; hesaplamanın ortasında asla. Gelen mesajın önceliği yoktur.
  (12) Panic yalnız o thread'i öldürür, diğerleri sürer. Kanallar thread'e ait olmadığı için panic'te kapanmaz.
  (13) Kanal anahtar sözcüktür, `new` yoktur. Çalışma yazımı (mimar önerisi, sözde kodda kullanıcıya gösterilecek): tip `channel<T>`, oluşturma `channel<T>(kapasite)`, kapasite 0 buluşma.
  (14) **`share x` yerinde dondurur ve gönderir** (T-K120b/1, kullanıcı): `share`'den sonra gönderen o değere yazamaz, yazarsa derleme hatası. Değer sonradan bir yoldan değiştirilebilecekse (ör. class alanı `share b.boxData`, class onu sonra yazabilir) derleyici durdurur. Struct referanstır; normal yol `copy`.
  (15) **Spawn edilen thread globallere erişebilir** (T-K120b/2, kullanıcı); erişimde `share`/`move`/`copy`/`atomic` kuralları geçerlidir.
  (16) **Lambda yazımı değişmez** (T-K120b/3, kullanıcı): `void(v : int) { ... }`, dönüş tipi yazımın parçası; `=>` yok.
  (17) **Panic ayrıntıları** (T-K120b/5, kullanıcı, öneri kabul): thread panic'i çıkış kodunu değiştirmez; ana thread'in panic'i (kendi geri çağrıları dahil) programı panic koduyla hemen bitirir; ölen thread'in kayıtlı geri çağrıları düşer, kanalları açık kalır.
  (18) **Sahiplik kuralı: sahibi olmadığın şeyi taşıyamazsın** (2026-12-22, kullanıcı). Parametreler V1 gibi: ilkel kopya, struct/class/dizi referans. Referansla gelen struct/dizi parametresi ödünçtür; `move` etmek derleme hatası. `move` yalnız fonksiyonun sahip olduğu değerde serbest: kendi `let` yereli ya da kanaldan aldığı değer; ilkel parametre kopya olduğu için sahiptir. Ödünç değeri anahtar sözcüksüz `send(a)` ile göndermek derleme hatası ("`copy` ya da `share` yaz"); örtük kopya yok. Kendi yerelini anahtar sözcüksüz göndermek taşımadır. Analiz yalnız fonksiyonun kendi gövdesine bakar, fonksiyonlar arası takip yok. Bu kural K-121/2'deki örtük kopyayı kaldırır.
  (19) ~~Kanal eleman tipi yazımı AÇIK~~ — **kapandı (2026-12-22, kullanıcı):** `channel<Box>` (alıcı değerin sahibi olur; gönderen taşır ya da `copy` yapar) + `channel<shared<Box>>` (alıcı salt okunur görür; gönderen `share` yapar). Ayrı `move` etiketi yok. Eski seçenekler: `channel<move<Box>>` etiketi ya da `channel<Box>` (alıcı sahip olur; gönderen taşır ya da `copy` yapar) + `channel<shared<Box>>` (alıcı salt okunur; gönderen `share` yapar) ikilisi. Uygulama bu teyitten sonra.
  (20) "100 bin thread" kaba hedeftir, şimdi onun için ayar yapılmaz. Thread başına yığın gibi sınırlar `src/runtime/config.h`'de ayarlanabilir kalır.
  (21) `send(b.boxData)` derleme hatası (alan fonksiyonun malı değil, örtük kopya yok); `send(copy b.boxData)` yazılır (T-K120d, kullanıcı). K-120/8'deki "OK" örneği bununla değişti.
  (22) `mutex<Stats>({jobs = 0})` ve `atomic<int>(0)` `new` olmadan oluşturulur, kanal gibi (kullanıcı).
  (23) Kanal kapasitesi zorunludur: `channel<int>(16)`; 0 buluşmadır; gizli varsayılan tampon yok (kullanıcı). K-120/10 (main sonunda bekleme) yeniden onaylandı.
  (24) Yerel takma ad (T-K120e, kullanıcı, 2026-12-22; ilk önerisi "alandan yerele atama `copy` ister" geri çekildi):
   (a) `copy`/`share`/`move` yalnız thread sınırının anahtar sözcükleridir; thread kullanmayan kod onlara hiç bulaşmaz. Normal atama V1 gibi: ilkel kopya, struct/dizi referans (`cursor = current.next` düz referans).
   (b) **Ödünç yerel:** alandan, elemandan, ödünç parametreden ya da başka sahip olunmayan değerden atanan yerel ödünçtür: okunur, yazılır, gezilir; ama `move` edilemez ve anahtar sözcüksüz gönderilemez ("copy ya da share yaz"). Sahipli değer literal, kurucu, `copy`, `receive` ya da fonksiyon/metot çağrısı sonucundan gelir (çağrı sonucu 2026-12-22'de eklendi, kullanıcı): `ch.send(build())` ve `let b : Box = build(); ch.send(b);` geçerlidir. Çağrı başka yerde tutulan bir değeri döndürdüyse (getter) (c)'deki denetim panic verir.
   (c) **Taşıma anında çalışma zamanı denetimi:** getter, struct literal ya da metot çağrısıyla oluşan takma adları fonksiyon içi analiz göremez. Taşınan değer başka yerden de tutuluyorsa panic: "value is still referenced elsewhere; use copy". Sessiz kopya kesinlikle yok.
   (d) Denetimin gönderim maliyeti bench'le ölçülür (büyük struct ve listeler).
- **K-121** K-120'nin mekanizması (2026-12-22, mimar):
  (1) **Gönderilebilir tip derindir:** ilkel, string, enum, kanal; alanlarının ve elemanlarının hepsi gönderilebilir olan struct ve array. İçinden class'a ya da lambda'ya ulaşılabilen struct/array gönderilemez (yoksa class struct içinde thread sınırını geçerdi, K-120/8).
  (2) ~~Alan, eleman ya da parametre yerinden taşınamaz: bunların anahtar sözcüksüz gönderimi örtük kopyadır.~~ — **değişti (2026-12-22, K-120/18):** örtük kopya yok; sahip olunmayan değerin (ödünç parametre, alan, eleman) anahtar sözcüksüz gönderimi ve `move`'u derleme hatası. Yerel değişkenin anahtar sözcüksüz ya da `move` ile gönderimi taşımadır; sonrası kullanım akış analiziyle derleme hatası. Yerelin başka bir yerden gelen takma ad olması (`let d : BoxData = b.boxData;`) K-121/5 ile güvenli: grafik tekil değilse çalışma zamanı kopya gönderir.
  (3) Atomik olmayan RC geçerli kalır: thread'ler arasında yazılabilir nesne paylaşılmaz (class gönderilemez, struct/array taşınır ya da kopyalanır, `share` donmuş ve atomik sayaçlı, yazılabilir paylaşım yalnız `mutex`/`atomic`).
  (5) — **değişti (2026-12-22, K-120/24c):** sessiz kopya yok; grafik tekil değilse panic. Tekillik ölçütü: her düğümde toplam sayaç = grafik içinden gelen kenar sayısı (kökte +1, gönderenin tuttuğu); döngülü ve paylaşımlı grafik doğru sayılır. String K-120/5 gereği ilkel (değer anlamlı, değişmez): tekilse devredilir, değilse kopyalanır; bu gözlemlenemez ve panic sebebi değildir. Eski metin: **Taşıma çalışma zamanında güvenlidir:** taşınan değerin erişilebilir grafiğindeki her düğüm tekilse (sayaç 1) işaretçi devredilir, değilse derin kopya gider; gözlemlenebilir fark yoktur. Böylece takma ad (`let a : Box = b; ch.send(a);`, `b` aynı nesneyi tutar) iki thread'in aynı nesneye yazmasına yol açmaz.
  (6) Gönderilebilir tiplere ekler: `mutex<T>`/`atomic<T>` tutamaçları; `opt<T>` ve `Result<T>` yalnız `T` gönderilebilirse. `weak<T>` gönderilemez (K-95).
  (7) `ch.onMessage(lambda)` derleyiciye özel tek kaçan lambda çağrısıdır: yakalanan yereller yığına (heap) kutulanır, anlam normal lambda yakalamasıyla aynıdır (okur/yazar). Genel lambda kaçmazlık kuralı (L-5) değişmez.
  (8) Kanal üzerinde `for (const v : T in ch)` derleyici indirgemesidir (`receive()` null dönene kadar; K-119 ekinden taşındı). Bir mesaj tek alıcıya gider: bekleyen `receive` ya da kayıtlı geri çağrı, sıra FIFO. Bütün thread'ler bekliyor ve uyanma kaynağı (zamanlayıcı, geri çağrılı açık kanal) yoksa kilitlenme tanısı (K-98 geçerli).
  (9) Ana thread kendi OS thread'inde koşar; zamanlayıcı ona başka green thread'i yalnız ana thread beklerken koyar (K-120/7 garantisi). `setMaxRunning` işçi OS thread sayısıdır, ana thread hariç.
  (10) K-120/14 uygulaması: yerel değişkende `share x` yerinde dondurur; `x` sahipli olmalı (ödünç yerelde derleme hatası, "copy yaz") ve grafik tekil değilse K-120/24c'deki gibi panic (sessiz donmuş kopya yok). Sonrasında `x` akış duyarlı olarak `shared<T>` sayılır: salt okunur (yazma derleme hatası) ve retain/release'i atomik (alıcılarla aynı nesneyi tutar). İlk sürümde alan ya da eleman üzerinde `share` her zaman derleme hatasıdır: derleyici class'ın o alanı ya da içini sonra yazmayacağını kanıtlayamaz (katı seçim; kanıtlayan analiz sonra gelebilir). Yol: `let d : BoxData = copy b.boxData; ch.send(share d);`.
  (11) K-120/15 uygulaması: spawn edilen koddan (spawn edilen fonksiyondan çağrı grafiğiyle ulaşılan her fonksiyon, muhafazakâr) bir globale erişim yalnız şunlarda serbest: `const` ilkel/string global; `atomic<T>` ve `mutex<T>` global; `share` ile dondurulmuş global (okuma, `copy` ile yazılabilir kopya alınabilir). Diğer globaller (`let` ilkel, struct/array) spawn edilen koddan erişilince derleme hatası: başka thread aynı anda yazabilir, kopyalamak bile yarıştır.
  (12) `close` ayrıntıları (mimar, K-116/3 ve K-118/7'deki kullanıcı kurallarının devamı): kapalı kanala `send` `false` döner ve değeri almaz (taşınan değer gönderende düşer); `close` anında dolu kanalda park etmiş gönderen uyanır ve `false` alır; tampondakiler kapanıştan sonra da alınır, tampon boşalınca `receive` `null` döner; ikinci `close` etkisizdir.
  (13) `lock (m as x) { ... }`: `x` ve ondan türeyen her yerel bloğa bağlı ödünçtür; bloktan kaçamaz (dış değişkene, alana atanamaz, gönderilemez, döndürülemez); dışarı değer `copy` ile çıkar. `atomic<T>` yalnız `int`/`long`/`uint`/`bool`.
  (14) Taşıma denetiminden önce, gönderimden sonra bir daha okunmayan yereller değeri tutuyor sayılmaz (2026-12-22): `let o : Outer = {inner = i}; ch.send(o);` sonrasında `i` kullanılmıyorsa panic olmaz, kullanılıyorsa olur. Kararı optimizasyon geçişi değil frontend canlılık analizi verir; davranış `-O0`..`-O3`, `--no-rc-opt` ve `--debug`'da aynıdır. Yalnız `send`/`spawn` noktasında uygulanır, thread kullanmayan kod etkilenmez.
  (4) K-120/7 göçü gerektirir: K-84 (isolate = OS thread, nesneler isolate'te) ve K-18 değişikliği (green thread isolate'inde kalır) bu modelde yeniden tasarlanır. Yığın ayırıcısı, döngü toplayıcının kapsamı ve 100 bin thread için yığın (stack) boyutu ADR-9'da karara bağlandı (K-124).
- **K-124** Çok çekirdek tasarımı (2026-12-22, mimar, ölçümle): ayrıntı ADR-9. Yığın, toplayıcı durumu ve epoch green thread'e (geri çağrı grubuna) aittir; taşınan blok uzak bırakma listesiyle döner; `shared<T>` grup sayaçlı; kanal/mutex/atomic C++ runtime nesnesi. K-84'ün "isolate = OS thread" ve K-18'in "green thread taşınmaz" kısımları düşer. Kabul ölçütü: thread kullanmayan bench'lerde medyan gerileme ≤ %3.
- **K-125** S-1b sorularının cevapları (2026-12-22, mimar): (1) katı `lock` kaçış kuralı kalır; çok çekirdekte korunan veriye giriş zaten yeni ya da kopya değer ister (ADR-9/7). (2) Ödünç değerin iletisi yalnız `copy` önerir. (3) Geri çağrı bekleyen açık kanal varken kilitlenme tanısı yok (sunucu gibi bekler). (4) Geri çağrının parametresi sahiplidir (kanaldan alınan değer, K-120/18): `move` edilip gönderilebilir. (5) `onMessage` yakalama eksikleri kapatılır (`this` dahil; genel lambda kısıtı değişmez). (6) Aynı sahipli yerel döngüde tekrar `share` edilebilir: dondurma bir kez olur, sonraki `share` yalnız yeni referanstır. **(5) eki:** yakalanan değişken sonradan yeni değer alsa da taşınamaz ve paylaşılamaz; `copy` serbest.
- **K-126** Paylaşılan değerlerin sayaçları (2026-12-22, mimar; ADR-9/5, 6): (1) atomik sayaç bedelini yalnız `share` edilebilen tipler öder; hangi tiplerin olduğu derlemede bellidir, thread kullanmayan program etkilenmez. (2) String dilde değerdir: sınırda tek sahipliyse taşınır, değilse kopyalanır; kullanıcı bir şey yazmaz, hata görmez. (3) Hesaplanmış `const` string global bütün thread'lerden okunabilir (sayacı değişmez). (4) Kendini taşıyan alınmamış mesajlı kanal döngü toplayıcının kapsamında değildir.
- **K-127** Panic'te kalan sınır (2026-12-22, mimar): panic'le ölen thread'in yalnız yığınında (stack) duran kanal, mutex, atomic, donmuş ve taşınmış değer referansları sızar; referans tablosu ya da canlı referans listesi yapılmaz (her retain/release'e ya da derleyiciye sürekli bedel). Panic programcı hatasıdır, beklenen hata `Result` ile taşınır (K-86). — **daraldı (2026-12-22, S-2f):** yerel değişken, parametre kopyası ve doğrudan çağrı argümanı olan kanal, mutex, atomic ve `shared<>` struct/dizi referansları artık thread kaydındaki listede izlenir ve ölümde bırakılır. Kalanlar: taşınmış struct/dizi yerelleri (ölçüm pahalı), donmuş string, adresi alınan (lambda yakaladığı) değişken, dolaylı/sanal çağrı argümanı ve diğer ara değerler.
- **K-128** Thread panic'i görünür (2026-12-22, kullanıcı): panic'le ölen thread stderr'e **tek satır** yazar: panic mesajı, dosya:satır ve hangi `spawn`'dan doğduğu. Kipe bağlı değildir (sürüm ve `--debug` aynı); K-120/6 içindeki "sebep yalnız `--debug`'da yazılır" kısmının yerine geçer. Yalnız o thread ölür; diğer thread'ler ve çıkış kodu etkilenmez, sebep koda gönderilmez.
- **K-129** FFI, ilk sürüm (2026-12-22, kullanıcı): v1'in sistemi aynen kurulur: imzalar gömülü bir `.sqt` dosyasında, gövdeler derleyicinin içinde (C++), bildirimler `main()` çalışmadan hazırdır. Yazım v2'ye uydurulur (kullanıcı, aynı gün): `ffi` anahtar sözcüğü yoktur, gövdesiz imza + `from` yeter: `int abs(x : int) : abs from "...";` (`:`'den sonraki ad C sembolü, `from`'dan sonraki kaynağın adı; kesin biçimi mimar faz başında yazar). Asıl amaç **tek kaynak**: saQut ile C++ arasındaki köprü tek bildirimdir, tip denetimi ve LSP aynı bildirimi okur. v1 kaynağı: `1.0.1` dalında `src/internal/ffi.sqt`, `src/ffi/host_registry.cpp`. Kullanıcı şimdilik `ffi` bildirimi yazamaz ve dış kütüphane bağlayamaz. v1'in `rt_host_call(entryId, HostCallFrame*)` katmanı iki backend içindi, v2'de yoktur; gövdeler LLVM bitcode olarak gömülebilir. Sıra değişmez (K-101).
- **K-122** FFI yönü (2026-12-22): yazımı kullanıcı mimara bıraktı. v1'den alınan fikir: host fonksiyonlarının bildirimi gömülü bir `.sqt` dosyasındadır (gövdesiz imza + C sembolü), bu yüzden tip denetimi ve LSP ayrıca iş istemez. v1'den farkı: tek backend olduğu için ara kayıt tablosu ve ortak çağrı çerçevesi yok, LLVM C sembolünü doğrudan çağırır; bildirim ile C++ imzasının uyuşmazlığı derlemede yakalanır. Host kodu tek klasörde toplanır. Kesin yazım (anahtar sözcük dahil) FFI fazının başında yazılır; sıra değişmez (K-101). — **yazım kararlaştı (2026-12-22):** K-129.
- **K-108** Ayırıcı performans hedefleri (2026-12-21, T-B): isolate yığını ayırıcısı (1) sık yolda satır içi (ayırma/bırakmada çağrı yok; yavaş yol çağrı), (2) bırakma sırası ölçülerek seçilir (bugünkü LIFO, ters itme, tembel bırakma), (3) tembel bırakma: çocuk azaltımı o bellek yeniden ayrılırken; bekleyen çöp `config.h` sınırıyla, program/isolate sonunda tamamen boşaltılır (sızıntı sayacı 0). Hedef: büyük binary-trees ve tree_parse'ta NORC'a oran ≤ 1,5 (`scripts/t0b_measure.py`); tutmazsa rapor nedenini sayıyla söyler, iş durmaz, GC sorusu açılmaz. C oranı bilgi amaçlı (K-74).

## 7. Host sınırı ve stdlib

- **K-20** C FFI birinci sınıf; C++ birlikte çalışma hedef değil. Crypto/TLS: OpenSSL veya libsodium sarmalanır.
- **K-35** Host sınırı için üç HIR opcode'u (dolaylı çağrı bunlardan biri değildir, K-42 `call_table`): `call_intrinsic` (LLVM intrinsic), `call_runtime` (bitcode gömülü C++ runtime; hata kanalı yok, yalnız panic; inline edilebilir), `call_foreign` (C FFI; C hatasını stdlib sarmalayıcısı `Result`'a çevirir).
- **K-36** Stdlib (dosya, ağ, env) saQut'ta, FFI üzerinden yazılır.
- **K-37** ~~`native fn ... = intrinsic | rt "..."` kaydı~~ — **değişti (2026-12-18):** K-73; kullanıcıya açık `native` bildirimi yok.
- **K-38** OOP host tipleri: `native class` opak handle; desc'te drop fonksiyonu.
- **K-73** Yerleşik üyeler ve stdlib tamamen saQut'ta yazılır (`replace`, `split`, `map`, `filter`...; 2026-12-18). C++ runtime yalnız çekirdekte kalır: bellek ayırma, drop, panic. String'in bayt/kod noktası dönüşümleri gizli yardımcı değil, dilin `as` dönüşümleridir (L-3.10–3.13); stdlib kullanıcının da yazabileceği kodla yazılır. Gizli ilkel olarak yalnız ondalık sayı biçimleme/ayrıştırma kalır (C++ runtime). `native` anahtar sözcüğü yoktur. C FFI'nin (`call_foreign`) yazımı FFI gelince konuşulur.
- **K-74** Hız ilkesi (2026-12-18): kurallara uyan saQut kodu, aynı işi yapan C kodu hızında çalışmalıdır. Stdlib bunun kanıtıdır: stdlib'deki bir işlem yavaşsa sorun dil/backend'dedir ve orada düzeltilir. Gizli ilkel komutlar en az sayıda tutulur; stdlib'in hızı, kullanıcının da yazabileceği koddan gelmelidir (ör. döngüde bayt erişimi, LLVM'in kanıtlayıp kaldırabileceği sınır kontrolleri). Her stdlib dilimi bir C karşılığıyla bench'lenir (dosya + makine + komut). — **netleşti (2026-12-21):** hedef C ile birebir eşitlik değil, C'ye yaklaşmaktır; yakın olmak yeterince iyidir. Büyük fark (ör. 2×) yine incelenir ve nedeni bulunur.
- **K-75** Callhost hata kuralı ve hızlı yol (2026-12-18): indeksle erişen üyeler sınır dışında panic verir (`a[i]` gibi: `s.byteAt(i)`, `s.at(i)`); arama/bulma üyeleri bulamazsa `null` döner (`opt<T>`: `indexOf`, `find`, `first`, `pop`...). Elle indeksli döngüde sınır kontrolü kalır, derleyici onu kaldırmaya çalışmaz; bu kullanıcının sorumluluğudur. Kurala uyan hızlı yol for-each'tir: frontend onu indirgediği için erişimin sınırda olduğunu bilir ve kontrolsüz erişim üretir. Stdlib de kendi içinde bu yolu kullanır.
- **K-76** String üzerinde for-each (2026-12-18/19): `for (const c : uint in s)` her harfi kod noktası numarası olarak verir; `for (const c : string in s)` tek harflik string verir; `for (const b : byte in s.bytes())` baytları gezer. `uint` ve `bytes()` biçimleri kopyasızdır (string'in kendisi gezilir). `s.bytes()` dönüşüm değil gezmedir: yalnız for-each başlığında yazılır, dizi oluşturmaz. Kopya isteyen `s as byte[]` yazar (L-3.10). `T` başka tip olursa hata.
- **K-77** for-each'in ayrıcalığı (2026-12-18): for-each eleman erişiminde sınır kontrolü ÜRETMEZ; frontend indirgerken kontrolsüz erişim kullanır. Elle indeksli döngüden farkı budur. Döngü sırasında boy değişimi panic'i (L-6.7) ayrı bir kontroldür ve kalır. Bu davranış testle ve üretilen HIR/LLVM üzerinde doğrulanır.
- **K-79** Metinden sayıya dönüşüm hatası (2026-12-19): `s as int` (ve diğer tam sayı/ondalık tipler, tüm kipler) geçersiz metinde veya hedef tipe sığmayan değerde **panic** verir; 0 dönmek ya da alt bitleri almak yasaktır (sessiz yanlış değer). Panic seçildi çünkü null'dan hızlıdır: sonuç düz tiptir (`opt` sarmalı ve kullanıcı tarafı null kontrolü yok), hata yolu soğuk daldır. Biçim kuralları: başta yalnız `-`, `+`/boşluk geçersiz; önek yalnız kipinin öneki (hex `0x/0X`, ikili `0b/0B`); sayı→string onluk işaretli, hex/ikili bit deseni küçük harf öneksiz; `double as string` en kısa geri dönüşlü yazım. Numerik kipler (`wrap` vb.) string dönüşümünde derleme hatası. L-3'teki "düz `as` panic vermez" kuralının istisnasıdır.
- **K-80** Debug/release kipi (2026-12-19, ilk hâli "yalnız derleyici geliştiricisi kapatır" değişti): Varsayılan release: `saqut app.sqt` bayraksız release çalışır (programı yalnız çalıştıran kullanıcı bayrak bilmek zorunda değildir). Geliştirici `saqut app.sqt --debug` ile debug kipine geçer; LSP ve DAP (`saqut dap`) varsayılan olarak debug kullanır. Release her zaman debug'dan daha az kontrol içerir: taşma kontrolü kalkar (sayı sarar, tanımlı davranış) ve debug'a özgü diğer ek kontroller kapanır. Bellek güvenliğini koruyan kontroller release'te de kalır: sınır kontrolü (for-each zaten kontrolsüz), sıfıra bölme, null. Kipe bağlı tüm ayarlar `config.h`'de toplanır. K-13 debug için aynen geçerlidir; testler (`sqttest`) iki kipte de koşar.
- **K-81** İki ayrıştırma yolu ve `create` kapsamı (2026-12-19): `s as int` hızlı yoldur, hata panic (K-79); `int.parse(s)` güvenli yoldur, hatayı değer olarak döner (L-10.2), bozuk olabilecek girdi içindir. `T.create(...)` üreticileri yalnız ilkel tipler içindir (byte/uint/int... buffer'ları), ileride artacak; dizi/struct/class için `create` yok, class kurucuları 2.0.1'de ayrıca tasarlanır.
- **K-82** Backend mekanizma kuralları (2026-12-19, P6): `array_new_uninit`/`string_new_uninit` sonucu aynı blokta kalır, ilk kullanımı aynı uzunlukla tam `bytes_copy`'dir (döngüyle doldurma için ayrı karar). LightIR load/store alias sınıfı taşır (`arrayheader`, `arrayelement`), yanlış sınıf tanımsız davranıştır. `func alwaysinline` özniteliği var. Test ilkelleri (`__probe`) yalnız `saqut sqttest` sürerken kayıtlıdır, üretim ikilisinde yoktur. Jenerik std üyesi alıcının şekline göre eşleşir (`T[]` her diziye).
- **K-83** Std bağlama ve derleme (2026-12-19, P7): `as` dönüşümleri derleyicide yalnız bağlamadır; derleyici std işlevini adıyla çağırır ve `alwaysinline` işaretler (sözleşme: `letterCount`, `stringToCodePoints`, `formatInteger`, `parseInteger`). `s as double` K-79'a tam uyar: tam metin `-?rakam[.rakam][e[+-]rakam]`, aksi panic; taşma panic; alttan taşma 0. Lambda alan std üyesinin örneği satır içine alınır. Yalnız kullanıcı kodundan erişilebilen std işlevleri derlenir. Std ilkelleri (`__ad`) her biri bir HIR komutuna/doğrulayıcı kuralına bağlı bellek mekanizmalarıdır; yenisi gerekçeyle eklenir.
- **K-84** Isolate = OS thread (2026-12-19). Globaller isolate'e yereldir; aynı isolate'teki green thread'ler globalleri ve nesneleri paylaşır (tek OS thread, atomik olmayan RC güvenli). move/copy/share yalnız isolate'ler arası gönderimde gerekir.
- **K-85** RC döngüleri kararı (PLAN S2) class tasarımından (2.0.1) önce verilir; thread sistemiyle birlikte ele alınır. (2026-12-19) — **karara bağlandı:** K-94.
- **K-86** Panic modeli (2026-12-19): panic yalnız kendi isolate'ini (OS thread) öldürür; unwind ve yakalama yok. Isolate'in belleği toptan bırakılır (isolate başına bellek bölgesi; ayırıcı tasarımı buna göre). Başlatan taraf işçinin ölümünü join/kanaldan öğrenir. Beklenen hatalar panic değil `Result<T>` + `catch`/`?`/`??` (L-8) ile yönetilir.
- **K-87** String harf sayısı başlıkta (L-10.4'ün uygulaması, 2026-12-19): `length` O(1). Harf sayısı == bayt sayısı ise saf ASCII: `at`/`slice`/`indexOf` bayt ofsetiyle doğrudan. ASCII olmayan metinde `at(i)` baştan sayar (O(n)); emoji gibi çok kod noktalı karakterler birden çok harf sayılır.
- **K-88** `share` sonucu ayrı tiptir (ör. `shared<T>`, 2026-12-19): paylaşılan (donmuş, salt-okunur) nesnenin sayacı atomiktir; tip derleme anında bilindiği için normal nesnelerin retain/release'i dal ve atomik işlem içermez. Yazılabilir paylaşım `mutex<T>` ile (K-30). Kesin yazım thread planlamasında.
- **K-89** Std'de tip üyeleri (2026-12-19): `int.parse`, `int.max` gibi tip adıyla çağrılan üyeler std'de "tipi anan ilk parametre" yazımıyla tanımlanır (ör. `export Result<int> parse(type : int, text : string)`). `self` gibi yalnız `std/` içinde geçerlidir, kullanıcıya açılmaz; dil yüzeyi değişmez.
- **K-90** `toString()` kapsamı (2026-12-19): şimdilik basit tipler ve diziler. Struct/class `toString`'i class tasarımıyla (2.0.1) gelir (ezilebilir üye olarak).
- **K-91** String sıralama (2026-12-19): string `<`/`>` ile karşılaştırılabilir; sıra bayt sırasıdır (UTF-8'de kod noktası sırasıyla aynı), yerel ayar yok. `sort`/`sortBy` string'de çalışır. Dile duyarlı alfabetik sıralama ileride ayrı std fonksiyonu.
- **K-92** P8 mekanizmaları (2026-12-19): string başlığı `{rc, desc, len, letters, bytes}`; harf sayısı tembel önbellektir (-1 = bilinmiyor), literal derleme anında, birleşim toplamla yazılır; immortal string'e yazılmaz. `share` ile dondurulan string'in sayısı dondurma sırasında hesaplanır (donmuş nesneye tembel yazma yarış olur). `bytes_copy` 5 işlenenli (`dst, dstFrom, src, srcFrom, n`); uninit sonucun ilk kullanımı sabit 0 ofsetli tam kopya. Boyu belli std üyeleri önceden yer ayırır; `array_push_reserved` kapasite denetlemez, yalnız std. `__panic`'e ya da dizi for-each'ine ulaşan std işlevi üç gizli çağrı-konumu parametresi alır. Bayt arama (memchr benzeri) `bytes_copy` gibi genel bellek mekanizmasıdır, üyeye özel ilkel sayılmaz.
- **K-78** Stdlib yerleşimi (2026-12-18): kaynaklar repoda `std/*.sqt`, derlemede ikiliye gömülür (K-55). Yerleşik üyeleri tanımlayan dosyalar (ör. `std/string.sqt`, `std/array.sqt`) her programa örtük yüklenir, kullanıcı import yazmaz. Diğer modüller açık import ister (`import { abs } from "math";`, L-10.5). Gizli ilkel komutları (K-73) yalnız `std/` altındaki dosyalar çağırabilir; kullanıcı kodunda derleme hatası.
- **K-21** ~~Yerleşik derleme ve paket aracı (cargo gibi).~~ — **değişti (2026-12-22, kullanıcı):** paket yöneticisi plandan çıktı; çok sonra ele alınabilir, hiç olmayabilir.

## 8. OOP, generics, lambda (backend tarafı)

- **K-41** Generics: monomorphization, frontend üretir; backend'de generic yok.
- **K-42** Tekli kalıtım + interface (C# modeli). Backend sınıf/OOP bilmez. — **netleşti (2026-12-18, #309):** HIR'a kavramsız tablo mekanizması girdi: düzen öneki (`obj D : P`), `fntable`, `fntables`, `anyobj<T>`, `obj_view` / `anyobj_from` / `call_table` (dolaylı çağrı tek komutta). TypeDesc sürüm 2 (tablolar). Anlam frontend'de (`heavyir-lowering.md` "Fonksiyon tabloları").
- **K-43** ~~`fn` birinci sınıf pointer, closure = struct + fn~~ — **değişti (#309 t4, tur 8, tur 9):** L-5. HIR'a kaçamayan yığın referansı mekanizması girdi: `stackref<T>`, `bound(P...) -> R`; `var_ref`, `ref_load`, `ref_store`, `bind`, `call_bound`; verifier kaçamama kuralı.

## 9. Dil (yazım ve anlam)

### L-1 Temel yazım
- **1.1** Tip her zaman yazılır; `auto`/tip çıkarımı yok (`let a = 5;` hata). Tek istisna: generic çağrıda tip argümanı (L-7.7).
- **1.2** `let isim : tip = değer;`, değişmez `const isim : tip = değer;`. `const`'a atama hata. Başlatıcı zorunlu; başlatıcısız yalnız yerel `let`, kesin atama kuralıyla.
- **1.3** `const` sığdır: yalnız bağ değişmez (`const a : int[]` → `a[0] = 1` serbest, `a = b` hata).
- **1.4** Toplu tanım virgülle, soldan sağa: `let x : int = 5, y : int = x + 1;`.
- **1.5** Komutlar `;` ile biter; `}` ile biten bloktan sonra gerekmez; değer olarak kullanılan `if`/`for`/`switch` sonunda `;` ister.
- **1.6** `if`, `while`, `for`, `switch` koşulu parantezli.
- **1.7** Ternary `a ? b : c` yok; `?` yalnız hata iletme.
- **1.8** `++`/`--` yok. Bileşik atama yalnız `+= -= *= /= %=`.
- **1.9** `let` yalnız komut olarak ve `for` başlığında. `if let` yok.
- **1.10** Sayı sabitleri: onluk, `0x` (büyük `0X` yok), `0.07e+3`. Baştaki sıfır, `_`, `0b`, `0o` hata. `char` tipi yok.
- **1.11** Kaçışlar: `\n \t \r \\ \" \xHH`; `{{`/`}}` düz parantez. String içine değer gömme PARKING'de.

### L-2 Tipler ve sayılar
- **2.1** `byte` (u8), `int` (i32), `uint` (u32), `long` (i64), `ulong` (u64), `double` (f64). `float`, `decimal` yok.
- **2.2** `bool`, `string` (değiştirilemez UTF-8), `void` (yalnız dönüş).
- **2.3** Örtük dönüşüm yok; işaretli/işaretsiz karışık işlem hata; iki taraf birebir aynı tip.
- **2.4** Tam sayı sabitinin tipi bağlamdan; sığmıyorsa hata. Bağlam yoksa `int`; noktalı sabit her zaman `double`; kesirli sabit tam sayıya yazılamaz.
- **2.5** `as` operandı bağlam almaz: `4294967295 as ulong` hata.
- **2.6** Aritmetik taşma, sıfıra bölme, dizi sınır aşımı panic; kapatılamaz. — **değişti (K-80):** `+ - *` ve tekli `-` taşması yalnız `--debug` kipinde panic verir, sürümde sayı sarar.
- **2.7** Kaydırma miktarı ≥ bit genişliği panic; işaretli `>>` aritmetik.
- **2.8** Tekli `-` yalnız işaretli tam sayı ve `double`; `~` yalnız tam sayı; `!` yalnız `bool`.
- **2.9** Öncelik (düşükten yükseğe): `??` · `||` · `&&` · `== !=` · `< <= > >=` · `|` · `^` · `&` · `<< >>` · `+ -` · `* / %` · `as` · tekli · sonek. Karşılaştırmalar zincirlenmez.
- **2.10** `&&`, `||` kısa devre; işlenenler soldan sağa.

### L-3 `as` dönüşümü (düz `as` panic vermez)
- **3.1** Genişletme: değer korunur.
- **3.2** Tam sayı daraltma ve işaret değişimi: alt bitler (`300 as byte == 44`, `-1 as uint == 4294967295`).
- **3.3** `double → int/uint/long/ulong`: kesir atılır (sıfıra doğru), sığmayan sınıra yapışır, `NaN → 0`.
- **3.4** `double → byte` derleme hatası (`x as int as byte`).
- **3.5** `string → sayı`: baştaki geçerli kısım (`"12x" → 12`), rakam yoksa `0`. Katı ayrıştırma `int.parse(s) : Result<int>`.
- **3.6** `as<wrap>`: alt bitler (yalnız tam sayı). **3.7** `as<clamp>`: sınıra yapıştırır (yalnız tam sayı).
- **3.8** `as<truncate|round|floor|ceil>`: `double → tam sayı`; `round` .5'i sıfırdan uzağa; sığmayan sınıra, `NaN → 0`.
- **3.9** `promotion` modu yok; `double` kırpma `Math.trunc(x)`.
- **3.10** String dönüşümleri `as` ile (2026-12-19): `s as byte[]` (UTF-8 baytları), `s as uint[]` (kod noktaları), `bytes as string`, `"ff" as<hexadecimal> int`, `255 as<hexadecimal> string`, `as<binary>` aynı biçimde. Fonksiyon çağrısı değildir; her biri bir backend komutuna iner ve yerinde açılır. Dönüşüm **her zaman kopyadır** (for-each kaynağında da).
- **3.11** `bytes as string` UTF-8 doğrulaması yapmaz, düzeltmez, panic vermez (`255 as byte`'ın bit kesmesi gibi: veri neyse o). Bu yüzden string geçersiz UTF-8 taşıyabilir; kod noktası çözücü bozuk girdide yanlış sayı üretebilir ama belleğin dışına okumaz (string ayırması sonda dolgu baytı taşır, ek kontrol yok).
- **3.12** Kipler kaynak/hedef tipine özeldir: `as<hexadecimal>` / `as<binary>` yalnız string ↔ tam sayı arasında geçerli; `int as<hexadecimal> int` gibi anlamsız birleşim derleme hatası. `octal` yok.
- **3.13** Parça parça string kurmak için ayrı tip yok: `byte[]`'e `push` edip sonunda `as string`, ya da `+` ile birleştirme. Ondalık sayı ↔ string dönüşümü (kısa ve doğru biçimleme) tek istisna olarak C++ runtime çağrısıdır; tam sayı ↔ string yerinde açılır.

### L-4 Fonksiyonlar
- **4.1** `DönüşTipi isim(p : tip, q : tip) { }`; dönüş yoksa `void`. `fn` yazımı ve `inline` yok.
- **4.2** İç içe fonksiyon tanımı yok.
- **4.3** Parametre ödünçtür (çağıran sahibi). Parametreye atama serbest, yalnız yerel bağı değiştirir.
- **4.4** İç blokta gölgeleme serbest; gövdenin üst düzeyi parametre kapsamındadır.
- **4.5** Aşırı yükleme: aynı ad, farklı parametre listesi; seçim yalnız tam eşleşme; birden fazla aday `ambiguous call`; çıplak sabit `int`/`double`.
- **4.6** Yalnız dönüş tipiyle ayrılan iki fonksiyon hata (2.0.2'de yeniden konuşulacak, #330).
- **4.7** Değişken sayıda parametre: `...isim : T[]`, yalnız son parametre, bir kez; sıfır argüman boş dizi; hazır dizi `...arr` ile; `sum(xs)` ve `sum(1, ...xs)` hata; yalnız `...` tipiyle ayrılan aşırı yüklemede sıfır argüman belirsiz. Frontend diziye indirger. Uygulandı ve onaylandı (2026-12-18, #329 kapandı).
- **4.8** `main`: `int main()` ya da `void main()`. Giriş dosyasında `main` zorunlu; üst seviye serbest kod yoktur (K-47).

### L-5 Lambda
- **5.1** `DönüşTipi(p : tip) { ... }`; parametresiz `int() { ... }`. Parametre tipi zorunlu.
- **5.2** Fonksiyon tipi `bool(int)` yalnız parametre tipi olarak yazılır.
- **5.3** Lambda yalnız bir çağrının argümanı olarak yerinde oluşturulur; alan fonksiyon onu çağırabilir ya da argüman olarak iletebilir.
- **5.4** `let`'te tutulamaz, `return` edilemez, alana/diziye konamaz, generic argümanı olamaz.
- **5.5** İsimli fonksiyon değer olarak verilemez; lambda ile sarılır.
- **5.6** Lambda dış yerelleri doğrudan okur ve yazar; `const` yerele yazmak hata.
- **5.7** Fonksiyonların veri olarak saklanması 2.7'de yeniden konuşulacak.
- **5.8** Uygulama: yakalanan yereller çağıranın yığınındaki ortamda; lambda = fonksiyon adresi + ortam adresi (K-43).

### L-6 Kontrol akışı ve ifadeler
- **6.1** `if/else if/else`, `while`, klasik `for(;;)`, `break`, `continue`, `return`.
- **6.2** `if`, `switch`, `while`, `for` ifade olabilir; değer `yield` ile.
- **6.3** Değerli `if`: `else` varsa tip `T`, yoksa `opt<T>`. Dalların tipi aynı; biri `opt<T>` ise sonuç `opt<T>`. Dal `return`/`break`/panic ile çıkabilir.
- **6.4** Değerli `switch`: `default` ya da enum'un tüm değerleri varsa `T`, değilse `opt<T>`.
- **6.5** Döngü ifadesi: her `yield` bir eleman; 0 tur boş dizi; `break` toplamayı bitirir; tip `T[]`.
- **6.6** `switch (x) { case 1: ...; case 2, 3: ...; default: ...; }`; düşme yok. Enum switch'i tüm değerleri ele almak zorunda.
- **6.7** for-each: `for (const e : T in dizi)` / `for (let e : T in dizi)`; `T` eleman tipiyle birebir; indeks yok; `let e` yerel kopya; döngüde dizi boyu değişirse panic; frontend klasik `for`'a indirger.
- **6.8** Atama/bildirimde tip birebir aynı; tek örtük adım `T → opt<T>`.

### L-7 Struct, class, enum, generics
- **7.1** `struct Ad { alan : tip; }`: yalnız alan; metot ve varsayılan değer yok. Struct **referans** tipidir (atama/parametre aynı nesneyi paylaşır).
- **7.2** Struct sabiti yalnız isimli `{x = 1, y = 2}`; tip bağlamdan; sıra serbest; `opt` olmayan her alan zorunlu, verilmeyen `opt` alan `null`; sıralı/eksik/fazla/yinelenen/bilinmeyen alan hata.
- **7.3** Nominal; struct'ta `==` hata; tuple yok (K-48).
- **7.4** Alanlar referans içerebilir. Kendine referans yalnız `opt` ile (`next : opt<Node>`); döngü kurulabilir ve bugün RC ile serbest kalmaz. Döngülerde ne yapılacağı açık soru (`PLAN.md`).
- **7.5** Class: alanlar `public`/`private` (varsayılan private), `public { }`/`private { }` grupları, alan varsayılan değeri serbest. Yapıcı `Ad(p : tip) { this.x = p; }`; sonunda her alan atanmış olmalı. `new Ad(...)`; `new` yalnız class için.
- **7.6** `class Dog extends Animal implements Pet`; tekli kalıtım + interface; metotlar varsayılan non-virtual; `virtual` ve `override` zorunlu.
- **7.7** Generics: `class Box<T>`, `T first<T>(items : T[])`; tip argümanı argümanlardan çıkarılır; çıkmayan yerde açık yazılır (`new Box<int>()`). Monomorphization.
- **7.8** Enum: `enum Color { Red, Green = 2 }`; `Color.Red`; `c as int`; `Color.from(n) : Result<Color>`; örtük enum↔int yok (K-49, K-50).
- **7.9** Taban yapıcı `super(...)`; interface metodu gövdesiz; niteleyici sırası `public virtual string f()`; alana erişimde `this.` zorunlu; `private`/`protected`/`public`.
- **7.10** Generic kısıtı tanımda: `<T : Equatable>`; kısıtsız `T` üzerinde `==`/`<` hata; yerleşik kısıtlar `Equatable`, `Comparable`.
- **7.11** Yapıcının varsayılan erişimi `public`; bir sınıfta tek yapıcı.
- **K-48** Struct'lar nominal. **K-49** enum→int yalnız `as`. **K-50** int→enum kontrollü, `Result` döner.
- **K-61** `copy` yalnız thread gönderimi içindir (K-30, #322 ile gelir). Değer kopyası gerekirse ileride `clone` (PLAN.md PARKING).

### L-8 Null ve hata
- **8.1** Null olabilen tek tip `opt<T>`; `int?` yok; `null` yalnız `opt` beklenen yere.
- **8.2** `x ?? y`: `x` `opt<T>` ya da `Result<T>`; sonuç `y`'nin tipi; solu null olamayan `??` hata; tek katman.
- **8.3** `x else { ...; yield y; }`: `??`'nin blok hâli.
- **8.4** Alan yolunda daraltma yok.
- **8.5** Hata dönen fonksiyon `Result<T>` döndürür; `return Error("mesaj")` hata, düz `return değer` başarı.
- **8.6** `?` hatayı yukarı iletir; `catch e { ...; yield v; }`; `e.message : string`; yerleşik `Error { message : string }`.
- **8.7** Panic yakalanmaz; try-catch yok. Stdlib `Result<opt<T>>` sırasını kullanır.

### L-9 Diziler
- **9.1** `T[]` (iç içe `T[][]`); dizi referans tipidir.
- **9.2** Sabit `[1, 2, 3]`; eleman tipi bağlamdan; `[]` yalnız tipi belli yerde; `[1, 2.0]` hata.
- **9.3** `a[i]`, `a[i] = v`; indeks `int`; sınır dışı panic.
- **9.4** n elemanlı dizi: `T.create(n)` sıfır/boş dolu, `T.create(n, değer)`; negatif `n` panic; referans elemanlı tiplerde `create` hata. (#331'in kararı, issue kapandı)

### L-10 Yerleşik üyeler
- **10.1** `x.ad(...)`; derleyicide tek tablo (tip → üye → imza); bilinmeyen üye "available: ..." önerisiyle hata.
- **10.2** Tip üyeleri: `int.parse(s) : Result<int>`, `int.max`, `int.min`, `T.create(...)`.
- **10.3** Dizi: `length` (yazılamaz), `push`, `pop`/`first`/`last` (`opt<T>`), `insert`, `removeAt`, `indexOf` (`opt<int>`), `contains`, `sort`/`reverse` yerinde, `slice`/`concat`/`map`/`filter` yeni dizi, `fill`, `clear`, `find`, `findIndex`, `any`, `all`, `count`, `forEach`, `reduce`, `sortBy`, `join` (string[]).
- **10.4** String: harf = Unicode kod noktası (grafem düzeyi desteklenmeyecek, 2026-12-18); `length`, `at`, `slice`, `indexOf` kod noktası sayar; başlıkta kod noktası sayısı tutulur (`length` O(1)); bayt sayısı `byteLength`; "bulunamadı" `null`.
- **10.5** Matematik modüldür: `import { abs, sqrt } from "math";`.
- **10.6** `toString()` her tipte; dizi/struct sığ; ilk 100 eleman, sonra `... N more`; `toString(n)`.
- **10.7** `print(string)` ve `print(int)` yerleşik.

### L-11 Modüller
- **K-45** Önişlemci yok. Dosya = modül; `import`/`export`, varsayılan private.
- **K-46** Parse dosya başına bir kez, sonra bağımlılık sırasıyla çözümleme. Döngüsel import serbest; global başlatıcı döngüsü hata.
- **K-47** `main` zorunludur (giriş dosyasında). Script modu ve üst düzey serbest komut yoktur; tanı: "put the code in main". (2026-12-18)
- **11.1** `export` fonksiyon, struct, class, enum, `let`, `const` önüne gelir; `public`/`private` yalnız class içinde.
- **11.2** `import { ad, diğer as takma } from "dosya.sqt";`; yıldızlı/isimsiz import yok; export edilmemiş ad ya da aynı adın iki kez gelmesi hata.
- **11.3** Modül düzeyinde `let` ve `const` serbesttir; `export let` / `export const` de. Başlatıcı herhangi bir ifade olabilir (çağrı, `math.pi * 3`). Başka modülden import edilen `let` yazılabilir; import edilen `const`'a yazmak hata. (2026-12-18)
- **11.4** Başlatma sırası: modüller import bağımlılık sırasıyla (döngüsel import serbest, K-46), modül içinde yazılış sırasıyla. Tüm globaller `main`'den önce başlatılır; başlatıcı panic verirse program `main`'e girmeden biter.
- **11.5** Başlatılmadan kullanım analizi frontend'dedir ve derleme hatasıdır; kod backend'e ulaşmaz. Bir global başlatıcı, başlatma sırasında henüz başlatılmamış bir globali (kendisi dahil) okursa hata. Okuma dolaylı da sayılır: başlatıcının çağırdığı fonksiyonların (geçişli; özyineleme, modüller arası, lambda gövdesi ve metot dahil) okuduğu globaller. Sembol tablosu + çağrı grafiği üzerinde tek analiz, muhafazakâr (emin değilse hata). Mesaj zinciri gösterir: "`a` reads `b` before it is initialized (a -> f -> b)". `main` ve `main`'den çağrılan kod analiz dışıdır.

### L-12 PARKING'e alınan dil fikirleri (v2.0'a girmez)
`Ref<T>` (gerekirse yalnız parametrede `ref`), `new { }` / `export { }` toplu blokları, sınıf dışı metot (`Array::Set`), `===`, string içine değer gömme, `decimal`, tuple (iptal; PARKING'de de değil).

## 10. Süreç

- **K-23** Bir özellik ancak hedef programlardan biri onsuz yazılamıyorsa eklenir; fikirler `PLAN.md` PARKING bölümüne.
- **K-71** Kararların tek kaynağı `DECISIONS.md`, planların ve açık soruların tek kaynağı `PLAN.md` (repo kökü). `docs/` altındaki teknik belgeler (ARCHITECTURE, heavyir-*, STYLE, BUILD) ayrıntıdır. (2026-12-18)
- **K-24 / K-26** frontend0 silindi (#307); geri dönüş etiketi `v2.0.0-alpha`.
- **K-25** Tek performans referansı `bench/sort5000.*`; iddia bench dosyası + makine + komutla.
- **K-28** Kod stili `docs/STYLE.md` zorunlu.
- **K-51** Örnek programlar `pseudo/syntax/`, `pseudo/callhost/`.
- **K-62** İş = issue gövdesi, rapor = issue yorumu; durum panosu #306. Issue başlığı `[Alan] Eylem: konu`; gövdenin ilk 1–3 cümlesi insan için düz açıklama. Commit'leri yalnız yerel ajan atar. Issue, koordinatörün "onaylandı" yorumundan sonra yerel ajan tarafından kapatılır. (#306)
- **K-63** Tam mutasyon/ASan/fuzz taramaları birkaç iş biriktikten sonra toplu koşulur; iş sırasında yalnız yeni mutasyonlar tek tek denenir. Gerekçe: ajanların en verimli çalıştığı ritim bu (saQut, 2026-12-18). Kanıt her issue'nin kendi raporuna yazılır. (#306, `CLAUDE.md`)
- **K-67** Bir issue'nun kodu başka bir koşuda yazılmış olsa da raporu kendi issue'suna yazılır. (2026-12-18)
- **K-68** Sıra: dil sözdizimi tamamlanınca callhost sistemine (yerleşik üyeler, host sınırı) geçilir. (2026-12-18)
- **K-69** Kodu yerel Claude Code ajanı yazar; tasarım kararları sohbette verilir. Fikir istendiğinde prompt yazılmaz, yalnız konuşulur; prompt açıkça istenince yazılır. Repo `github.com/saqutlang/saqut` (public), v2 `v2` dalında. (eski HANDOFF §1)
- **K-70** Kaçınılacak tuzaklar: backend'in hiç bitmemesi; zor işlerin sessizce frontend'e itilmesi; her gün başka bir katmana zıplamak. (eski HANDOFF §6)
- **K-64** CI: `lldb-23` sürümü sabitlenmez; "lld yok" için otomatik test yok. (#308)
- **K-65** Geliştirici yüzeyleri `saqut sqttest` ve `--dump-hir` şimdilik kalır; #325'te gözden geçirilir. (#312 → #325)
