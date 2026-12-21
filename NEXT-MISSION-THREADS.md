# Görev S-1: spawn + kanal thread modeli (tek OS thread üzerinde, anlam eksiksiz)

## Önce oku
- `CLAUDE.md`, `docs/STYLE.md`.
- `DECISIONS.md`:
  - K-120 tamamı (1–24): kullanıcı kararları;
  - K-121 tamamı: mimar mekanizması;
  - K-98, K-103, K-115: safepoint ve kesme;
  - K-94, K-113: döngü toplayıcı;
  - K-88: `shared<T>` atomik sayaç.
- K-116/K-118/K-119 (aktör modeli) GERİ ALINDI; aktörle ilgili hiçbir şey yapılmaz.
- `pseudo/threads/*.sqt` ve `README.md`: hedef yazım. Bu örnekler K-120/24'ten önce yazıldı; ödünç yerel ve tekillik panic'i örneklerini sen eklersin (aşağıda).
- `REPORT-T.md` içindeki "FAZ AKTÖR" bölümleri: mevcut runtime parçaları ne yapıyor.

## Kurallar
- Push YOK. Küçük yerel commit'ler; `git add` yalnız açık dosya yoluyla. Mesaj kısa Türkçe, sonu `refs #321`, Claude/co-author satırı yok.
- `pseudo/threads/16-send-field.sqt` kullanıcıya ait: dokunma, commit etme.
- Test atlama, stub ve test gevşetme yok.
  - Aktör testleri ve mutasyonları (190–194), aktör özelliği kaldırıldığı için silinir ya da spawn/kanal karşılığına çevrilir. Raporda tek tek listele: hangisi silindi, hangisi neye çevrildi.
- Bir özellik için "yok" ya da "çalışmıyor" demeden önce mevcut testlerden doğru yazımı bul. Koşulmuş komutu çıktısıyla birlikte rapora koy.
- **DUR koşulları:**
  - K-120/K-121'de karşılığı olmayan, kullanıcıya görünen bir yazım ya da anlam;
  - çözülemeyen ASan bulgusu;
  - K-103 ile çelişki;
  - bir kararı değiştirme ihtiyacı.

  Dur, soruyu raporun sonuna yaz, bekle. Tahmin etme.
- Rapor `REPORT-T.md` sonuna "FAZ S-1" başlığıyla: her adım için `SON DURUM:`, değişen dosyalar, test sayıları (normal / ASan), mutasyonlar (hangi test yakaladı), sapmalar, sorular.

## Kapsam
Bu fazda bütün green thread'ler TEK OS thread'de koşar (bugünkü zamanlayıcı + kesme). Çok çekirdekli M:N (göç, ayırıcı, döngü toplayıcı kapsamı) S-2'dir; mimar ayrıca ADR-8 yazacak. Bu fazda anlam ve tanılar eksiksiz olmalı; paralellik sonra gelir.

### S-1.1 Temizlik ve kanal tipi
- Aktör runtime'ı: `rt_actor_*`, `actor.cpp`, aktör HIR girişleri. Spawn için yeniden kullanılabilecek parçaları (thread kaydı, panic'te yalnız o thread'i bitirme, `main` sonu bekleme, ikinci SIGINT) koru ve yeniden adlandır; gerisini sil.
- `std/thread.sqt` içindeki `Channel<T>` sınıfı kalkar. `channel<T>` yerleşik anahtar sözcük tipidir:
  - oluşturma `channel<T>(kapasite)`; kapasite zorunlu, 0 buluşma (K-120/23);
  - üyeler `send`, `receive`, `close`, `onMessage`;
  - kanal üzerinde for-each (K-121/8);
  - close ayrıntıları K-121/12.
- Aynı yazımla `mutex<T>(değer)`, `atomic<T>(değer)` (K-120/22, K-121/13) ve `lock (m as x) { }`.
- `thread` modülü yalnız `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning`/`maxRunning`, `setPreemption` sunar. Aktör sayacı kalkar.
- Git geçmişinde işine yarayabilecek mekanizmalar: `cfda195` (HIR `ref_bits`/`bits_ref`, kavramsız) ve `c68d108` (`copy x` ayrıştırıcısı). Yarım aktör frontend'i `git stash list` içinde "AK-1.2 aktör frontend yarım". Kullanma; yalnız fikir için bakabilirsin.

### S-1.2 spawn ve geri çağrı
- `spawn f(args)` (K-120/1, 9):
  - yalnız `void` fonksiyon;
  - argümanlar `send` kuralına uyar;
  - class metodu içinde de yazılabilir.
- `ch.onMessage(void(v : T) { ... })` (K-120/2, 11, K-121/7):
  - kaydeden thread'de, o thread boşken sırayla koşar: fonksiyonu dönmüşken ya da `receive`/`sleep`/park sırasında; hesaplamanın ortasında asla;
  - yakalanan yereller kutulanır.
- `main` sonu (K-120/10): bütün thread'ler bitene ve geri çağrı bağlı açık kanallar kapanana kadar bekler.
- Panic (K-120/12, 17):
  - yalnız o thread ölür; kanallar açık kalır; ölen thread'in geri çağrıları düşer;
  - ana thread'in panic'i programı panic koduyla bitirir;
  - thread panic'i çıkış kodunu değiştirmez;
  - sebep koda gitmez; `--debug`'da konum stderr'e yazılır.
- Kilitlenme tanısı (K-121/8). Kapanışta ikinci Ctrl-C ile çıkış.

### S-1.3 Gönderim kuralları (frontend, fonksiyon içi akış analizi)
- **Gönderilebilir tip** (K-120/8, K-121/1, 6):
  - derin kural: class ya da lambda'ya ulaşan tip gönderilemez;
  - `weak` gönderilemez;
  - kanal, `mutex`, `atomic` tutamaçları gönderilebilir;
  - `opt`/`Result` içindeki tip gönderilebilirse gönderilebilir;
  - `channel<Class>` tip hatası.
- **Sahiplik** (K-120/18, 21, 24):
  - sahipli değer: literal, kurucu, `copy`, `receive` sonucu, ilkel parametre;
  - ödünç değer: alandan, elemandan, ödünç parametreden atanan yerel. Ödüncü `move` etmek ya da anahtar sözcüksüz göndermek derleme hatası ("copy ya da share yaz");
  - sahipli yerelin anahtar sözcüksüz ya da `move` ile gönderimi taşımadır; sonrasında kullanım akış analiziyle hata (dal, döngü, lambda yakalama dahil).
- **`copy`/`share`/`move`** yalnız `send`/`spawn` argümanında ve `let d : T = copy ...` biçiminde yazılır. Normal atama V1 gibi kalır (K-120/24a).
- **`share`** (K-120/14, K-121/10):
  - yalnız sahipli yerelde; alan ya da eleman üzerinde her zaman hata;
  - sonrasında `x` `shared<T>` sayılır: yazma hata, retain/release atomik;
  - kanal tipi `channel<shared<T>>` (K-120/19); alıcı salt okunur görür.
- **Globaller** (K-120/15, K-121/11): spawn edilen koddan (çağrı grafiğiyle, muhafazakâr) yalnız `const` ilkel/string, `atomic`, `mutex` ve share'lenmiş globallere erişilir; diğerleri hata.
- **`lock` kaçış kuralı** (K-121/13).
- Hata metinleri İngilizce; kod adları `DiagnosticCodes.def`'e.

### S-1.4 Çalışma zamanı gönderim mekanizması
- **Taşıma** (K-120/24c, K-121/5):
  - Tekillik denetimi: her düğümde toplam sayaç = grafik içinden gelen kenar sayısı; kökte +1. Döngülü ve paylaşımlı grafik doğru sayılmalı.
  - Tekil değilse panic: `value is still referenced elsewhere; use copy`.
  - Tekilse işaretçi devri. Sessiz kopya YOK.
  - Taşınan grafikteki string'ler: tekilse devredilir, değilse kopyalanır (string ilkel, gözlemlenemez).
  - Taşınan düğümler döngü toplayıcının aday kaydında kalmamalı (mor bit / aday bayrağı temizlenir).
- **`copy`:** derin kopya; paylaşım ve döngü yapısı korunur.
- **`share`:** yerinde derin dondurma (başlık bayrağı) ve atomik sayaç (K-88). Donmuş düğüm döngü toplayıcıya girmez.
- Kanal tamponu değeri taşır. Alıcı bir öğeyi aldığı anda park etmiş gönderen uyanır (K-120/2).

### S-1.5 Bench (K-120/24d)
- `bench/` altına gönderim bench'leri yaz:
  - (a) N elemanlı `int[]` alanı olan struct;
  - (b) N düğümlü struct bağlı liste;
  - (c) N düğümlü ikili ağaç;
  - (d) dizi içinde N küçük struct.
- N = 10, 1 000, 100 000, 1 000 000.
- Her biri için gönderim başına süre ölçülür (gönder + al, tek thread, `taskset -c 2`, 5 koşu medyan):
  - taşıma, denetim açık;
  - taşıma, denetim kapalı. Bu yalnız ölçüm içindir: `config.h`'de derleme zamanı bayrağı olur, varsayılanı açık, ürün yolu olarak sunulmaz;
  - `copy`.
- Raporda tablo ve makine bilgisi. Denetimin ayırma yapmadığını ASan ya da sayaçla göster.

### S-1.6 Testler
- `pseudo/threads` örnekleri `tests/sqt/thread_*.sqt` olarak koşar (13 yoktur).
  - `// OUTPUT:` ve `// ERROR:` → `; OUTPUT:` ve `; ERROR:`.
  - Kopyalanan örnek, derleyicinin gerçek satır/sütun ve hata metniyle eşleşecek şekilde düzeltilebilir. Anlam farkı varsa raporda yaz.
- Ek örnekler:
  - ödünç yerel (okuma, yazma ve gezinti serbest; `move` ve anahtar sözcüksüz send hata);
  - getter, struct literal ve metot çağrısıyla takma ad → `; PANIC:` tekillik;
  - `share` sonrası okuma serbest, yazma hata;
  - `channel<shared<T>>` alıcısında yazma hata;
  - `lock` kaçış hatası.
- `SAQUT_SCHED_SEED=1..20` ile aynı çıktı.
- **Kırma testleri:** taşıma sonrası kullanım (dal, döngü, erken return, lambda); döngülü struct grafiğinin taşınması (tekil ve tekil olmayan); boş dizi; `opt` alanı null; kapasite 0; kapalı kanalda for-each; `close` sırasında park etmiş gönderen; geri çağrı içinde `spawn`; geri çağrı içinde panic.
- **Mutasyonlar:** her yeni frontend kuralı ve her runtime denetimi için tek tek denenmiş bir mutasyon ve onu yakalayan test. `scripts/` altındaki mevcut düzene uy.
- **Faz sonu:**
  - `sqttest`, `hirtest`, `saqut test`, `sqt_cli.sh` normal + ASan;
  - parser-golden;
  - bench gerilemesi (`taskset -c 2`, 5 koşu medyan): eski ikiliye göre ≤ %2; thread kullanmayan programlar etkilenmemeli.

S-1 bitince dur ve raporla. S-2'ye başlama.

# Görev S-1b: S-1'in kalanı (2026-12-22)

S-1 kuralları, DUR koşulları ve commit düzeni aynen geçerli. Yapılmış işi yineleme.

1. **Ölü yerel (K-121/14):** gönderimden sonra okunmayan yerel, taşıma denetiminde referans sayılmaz. Bugün panic veren ama vermemesi gerekenler:
   - `let i : Inner = {x = 1}; let o : Outer = {inner = i}; ch.send(o);`
   - döngüde `items.push(i)`, sonra `let b : Bag = {items = items}; ch.send(b);`
   - `let cur : Inner = o.inner; print(cur.x); ch.send(o);`
   Yerel sonra kullanılıyorsa panic sürmeli; dal, döngü geri kenarı ve lambda yakalaması dahil. Her durum `-O0`, `-O1`, varsayılan, `--no-rc-opt`, `--debug` ile aynı sonucu vermeli; test et.
2. **Kalan özellikler:** `ch.onMessage`, `share`/`shared<T>`/`channel<shared<T>>`, `mutex<T>`, `atomic<T>`, `lock` ve kaçış kuralı, bunların global kuralı, 11g/23e iletilerindeki `share`/`atomic`/`mutex` önerileri. Kopyalanmayan sözde kod örnekleri de teste girer (04, 04a, 05, 05a, 09, 12, 12s, 14, 15*, 16b, 16c, 18, 18a, 20, 20a, 23).
3. **Stack overflow:** spawn edilen thread'de yalnız o thread ölür (K-120/12 bunu zaten söylüyor); ana thread'de program biter.
4. **`weak<channel<T>>`** engellenmeli mi, davranışı ne? Güvenli değilse derleme hatası yap.
5. **Debug derlemesinde 114 `llvm-dwarfdump --verify` hatası:** neden `libsaqutrt.a`'nın g++ `-g` ile derlenmesi (atılan COMDAT fonksiyonlar 0 adresinde çakışıyor); Release ve ASan'da hata 0. Çalışma zamanı kitaplığını AOT bağlaması için hata ayıklama bilgisiz üret. Testi ya da `--verify` denetimini gevşetme. Hedef: Debug'da da 0 hata.
6. **Fonksiyon sonucu sahiplidir (K-120/24b, kullanıcı onayladı):** `ch.send(build())` ve `let b : Box = build(); ch.send(b);` `copy` istemez. Getter tutulan bir alanı döndürürse tekillik panic'i sürer; ikisini de test et.
7. **Tekillik denetimi** kalır; hızlandırma bu görevin işi değil.

Uzun testleri bağımsız parçalara bölüp paralel koş (makineyi boğmadan); bench ölçümlerini yalnız koş. "Eskiden de vardı" gibi bir iddiada karşılaştırılan ikilinin commit'ini ve derleme tipini yaz.
Yarım bırakma: bir madde bitmediyse nedenini ve kalan işi yaz. Rapor `REPORT-T.md` "FAZ S-1b".
