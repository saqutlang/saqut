# pseudo/threads: thread/aktör sözde kodu

Amaç: sistem bittiğinde kullanıcının yazacağı kodun nasıl görüneceğini göstermek. Dosyalar çalıştırılabilir saQut
programı biçimindedir (`main`, `// OUTPUT:` / `// ERROR:` / `// PANIC:`), ama **hiçbiri bugün derlenmez**: thread
yazımı uygulanmadı. Kod yorumları İngilizce, bu belge Türkçe. Çıktılar belirlenimcidir (tek gönderen + FIFO, sonuçlar
kimliğe göre toplanır, `onStop` yazdıran en çok bir aktör vardır); tek istisna `11` (sleep süreleri, 30 ms aralık).
`// ERROR:` satırlarındaki konum (`satır:sütun`) satırın ilk boş olmayan sütunudur, yaklaşıktır; tanı metinleri ve
kod adları (`UnhandledMessage`, `ActorMemberAccess`, `UseAfterMove`, `SendNonLocal`, `WeakSend`, `LambdaNotSendable`) önerimdir.
Güncelleme: K-118 (2026-12-21) kararlarına göre yazıldı.

## Kullanıcı gözünden
- **Aktör tanımla:** `class X extends Actor { ... }` + mesaj başına bir `void onMessage(m : Tip)`: ~8 satırlık iskelet
  (ctor + bir `onMessage`). `onStart`/`onStop` isteğe bağlı. CPU ağır iş için sınıfın başına `isolated`.
- **Başlat / gönder / durdur:** `new X(...)` (başlatır), `x.send(msg)` (önce `let msg : Tip = {...};`; sayı/string/bool/enum
  doğrudan `x.send(5)`), `x.stop()`: 3 deyim. Gönderilen nesne tüketilir, saklamak için `copy msg`. Tutamaç serbestçe çoğaltılır.
- **Bitiş:** ayrıca bekleme/kapatma kodu yok: `main` dönünce her aktöre `stop` gider, `onStop`'lar çalışır, program çıkar.
  Gözetmen çocuklarını, ebeveyn çocuklarını kendiliğinden kapatır. Kanal sinyali yalnız gerçek bir sonuç ya da "mesaj işlendi" bilgisi için kalır.
- **Cevap al:** isteğe `replyTo = this` (ya da bir `Channel<T>`) alanı koyulur, cevap ayrı bir `onMessage` olarak gelir (03, 17). Bekleyen çağrı yok.
- **Öğrenilecek kavram:** `Actor` + `onMessage` + `send`/`stop` (çekirdek, 3); `Channel<T>(n)`, `close`, `receive() : opt<T>` (06);
  `copy` ve "gönderim tüketir" (K-105); isteğe bağlı: `isolated` (14), `shared`/`mutex`/`atomic` (15), `weak` (19), `sleep`/`setMaxRunning` (11).
  Yığın, OS thread, kopya/devir kullanıcı kodunda görünmez; tek işaret `isolated`.

## Dosyalar
| Dosya | Açıklama |
|---|---|
| `01-hello-actor.sqt` | onStart/onMessage/onStop sırası; `main` dönünce örtük `stop` ve `onStop` |
| `02-log-collector.sqt` | çok mesaj tipi, tip başına `onMessage`, cevap kanalı mesajın alanında |
| `02e-unhandled-message.sqt` | ERROR: karşılığı olmayan mesaj tipi |
| `03-request-reply.sqt` | tell, `this` ile geri adres, kimlikle eşleme (3 bekleyen istek) |
| `04-worker-pool.sqt` | dağıt-topla: 3 işçi, sonuçlar kanaldan, kimliğe göre sıralı yazım |
| `05-pipeline.sqt` | Splitter → Summer → Reporter, `Finish` mesajı zincirde ilerler |
| `06-channels.sqt` | 3 üretici 2 tüketici, `close`, `receive` null, for-each (öneri) |
| `07-supervisor.sqt` | worker panic'ler, `onStop` ile haber, gözetmen yeniden kurar; kapatma protokolü yok (çocuklar ebeveynle kapanır) |
| `08-onstop-panic.sqt` | `onStop` panic'i sessizce kapanır, program sürer |
| `09a-error-field-access.sqt` | ERROR: dışarıdan alan okuma/yazma |
| `09b-error-use-after-send.sqt` | ERROR: gönderilmiş değeri kullanmak |
| `09c-error-method-call.sqt` | ERROR: `send`/`stop` dışında metot çağrısı |
| `10a-preemption.sqt` | meşgul aktör başkasını engellemez; `atomic` bayrakla çıkışı olan döngü |
| `10b-preemption-off.sqt` | `setPreemption(false)`: kooperatif davranış, çıktı sırası sabit |
| `10c-stop-cannot-interrupt.sqt` | AÇIK (Q15): hiç bitmeyen mesaj; `main` dönünce kapanış sonsuza asılır |
| `11-sleep-and-limits.sqt` | `sleep`, uyanma sırası, `setMaxRunning`, `cpuCount`, `actorCount` |
| `12-deadlock.sqt` | iki aktör birbirini bekler: `// PANIC: fatal: all green threads are asleep (deadlock)` |
| `13-server-draft.sqt` | **TASLAK**, hayali `net` modülü: işleyici verilir, bağlantı başına thread yok; çalışmaz |
| `14-isolated-workers.sqt` | `isolated` CPU işçileri + varsayılan toplayıcı (K-118 (1)) |
| `15-shared-state.sqt` | `shared<T>`, `mutex<T>` + `lock`, `atomic<T>` |
| `16-send-field.sqt` | alan/eleman gönderme: yerel ya da `copy` |
| `16e-error-send-field.sqt` | ERROR: `send(box.note)` |
| `17-calculator-interface.sqt` | `this` mesajda, alan tipi interface, iki farklı istekçi |
| `18-closed-actor.sqt` | kapanmış aktöre `send` → `false`; posta kutusu sınırsız |
| `19-weak-helper.sqt` | aktör olmayan yardımcı ağaçta `weak<T>` geri referans |
| `19e-error-weak-send.sqt` | ERROR: `weak<T>` mesaj alanında |
| `20-stop-drops-queue.sqt` | `stop`: işlenen mesaj biter, kuyruk atılır (mesaj kaybı örneği) |
| `21-parent-closes-children.sqt` | ebeveyn kapanınca çocuk kapanır; `main`'de kurulan aktör bağımsız yaşar; tutamaç kopyası |
| `22-error-lambda-send.sqt` | ERROR: değişken yakalayan lambda gönderilemez |
| `23-send-values.sqt` | `send(5)`, string, bool, enum: değer tipleri doğrudan gönderilir |

## Dayandığı kararlar
K-116 (`Actor`, tiplı mesajlar, tip başına `onMessage`, dış erişim yalnız `send`/`stop`, tell, panic + `onStop`, `Channel<T>(n)`,
sunucu işleyicisi), **K-118** (ara yol paralellik, `main` dönünce kapanış, `stop` kuyruğu atar, tutamaç çoğaltma, gönderilebilir tipler,
ebeveyn-çocuk kapanışı, thread modülü adları, posta kutusu sınırsız), K-105 (`send` tüketir, `copy x`), K-95 (`weak`),
K-98/K-103/K-115 (kesme), K-107 (bloklayan I/O ayrı thread), K-86, K-88 (`shared<T>`), K-79 (`as int` panic'i, 07).
K-114 (`scope`/`spawn`) yazılmadı: ertelendi.

## Kapandı (K-118)
| Eski soru | Karar | Dosya |
|---|---|---|
| P1 paralellik | ara yol: varsayılan tek yığın/tek OS thread, `isolated class` kendi yığınında başka çekirdekte; mesaj kopyalanır ya da sahiplik devredilir. Taşınan değer için kullanıcı fark görmez; `shared`/`mutex` iki türde aynı | 14, 15 |
| Q1 `main` bitince | program biter: tüm aktörlere `stop`, `onStop`'lar, çıkış | 01, tümü |
| Q2 `stop` | işlenen mesaj biter, kuyruk atılır, `onStop`; mesaj ortasında kesme yok | 20, 18 |
| Q4 tutamaç | çoğaltılabilir | 21, 23 |
| Q5 gönderilebilir tipler | sayı/bool/enum/string, taşınan nesne, aktör tutamacı, `shared`/`mutex` verisi; yakalayan lambda gönderilemez | 23, 22 |
| Q12 ebeveyn–çocuk | ebeveyn kapanınca çocuklar kapanır; bağımsız aktör `main`'de kurulur | 21, 07 |
| P2 alan gönderme | gönderilmez, yerel ya da `copy` | 16, 16e |
| P3 | `shared`/`mutex`/`atomic` kalır; `isolate (…)` yakalama listesi kalkar | 15 |
| P4 | thread modülü adları: `Actor`, `Channel`, `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning`/`maxRunning`, `setPreemption`, `actorCount` | 10b, 11 |
| P5 | cevap adresi `this`; tip aktör sınıfı ya da `onMessage`'ı bildiren interface | 03, 17 |
| P6 | kapanmış aktöre `send` `false`; posta kutusu sınırsız | 18 |

## Önerilen yazım (hâlâ karar bekleyen, benim icat ettiklerim)
1. `protected override void onStart()` / `onStop()`; `void onMessage(m : T)` **`override`'sız** (`Actor` `onMessage` bildirmez); değer tipi için de (`onMessage(n : int)`, 23).
2. `new X(...)` aktörü kurar **ve başlatır**; değişken tutamaçtır (tip sınıfın kendisi), tutamaçta yalnız `send`/`stop`.
3. `send(m) : bool`; `onStop` normal `stop`'ta, panic'te ve `main` dönünce çağrılır.
4. Gönderim yerelden: `let m : T = {...}; a.send(m);` (literal doğrudan `send({...})` yazılmadı); değer tipleri doğrudan.
5. `copy x` ifadesi: `send(copy box.note)`, `let s : Note = copy box.extras[0]`.
6. `for (const v : T in ch)` kanalda; `close()`; kapalı kanala `send` `false`; `receive() : opt<T>`.
7. `import { Actor, Channel, sleep, yieldNow, cpuCount, setMaxRunning, maxRunning, setPreemption, actorCount, shared, mutex, atomic } from "thread";`
8. `share x`, `mutex(x)`, `atomic<long>(0)` + `add`/`get`, `lock (m as st) { ... }`, `shared<T>` alanına düz değer gibi erişim.
9. `isolated class X extends Actor` (sınıf başlığında niteleyici, 14).
10. Interface alanlı geri adres: `interface Listener { void onMessage(m : Answer); }`, uygulayan sınıfta `public void onMessage`.
11. `let w : T = opt değer else { return; };` (`x else {…}`'in `opt`'a uygulanması, 07).
12. Kurucuda `new Child(...)` ile kurulan aktör o aktörün çocuğudur (21); `onStart` içinde kurulan da öyle.

## Kalan sorular
- **Q3** Aktörün kurucusu nerede çalışır (çağıranda mı)? `onStart` yeni green thread'de mi (tahmin: evet)? Kurucuda `this`'i başkasına vermek serbest mi (07'de yalnız `onStart`'ta yapıldı)? 21'de çocuk kurucuda kuruluyor: hangi aktörün çocuğu sayılır (kuran, yani `Team`)?
- **Q6** Aynı mesaj tipi için iki `onMessage`; alt sınıf mesajı (miras) hangi işleyiciye gider? Yalnız tam tip eşleşmesi varsaydım.
- **Q7** `onStart`'ta bloklayan döngü/`receive()` (06, 12) o sürede mesaj kutusunu işlemez; `stop` onStart'ı bekler mi? Kabul mü, uyarı mı?
- **Q8** Panic mesajı stderr'e gider, `// OUTPUT:` ölçmez; test yönergesi (`// STDERR:`) gerekir mi? Aktör panic'inde çıkış kodu 0 varsayıldı.
- **Q9** `onStop` panic'i ve `main` dışındaki panic'in süreç çıkış kodunu etkilemediği varsayımı (07, 08).
- **Q10** `weak` aktör içinde serbest; `isolated` aktör kendi grafiğinde de serbest mi (tahmin: evet)?
- **Q11** `atomic<T>` için `get()` adı; `mutex` için `tryLock`, kilit tutarken panic ve zehirlenme; `mutex<T>` yalnız referanssız T.
- **Q13** `actorCount()` ölü ama `onStop`'u çalışan aktörü sayar mı (11'de yalnız canlı üç aktör yazıldı)?
- **Q14** `net` API'si (ileride): `ConnectionHandler`, `Server.listen` adları örnek (13).
- **Q15 (yeni)** O an işlenen mesaj hiç bitmezse: `stop` kesemez (K-118 (3)), `main` dönünce kapanış (K-118 (2)) o mesajı bekler, program asılır (10c). Kesme gecikmesi için K-98 yalnız başka aktörleri aç bırakır. Seçenekler: kapanışta zaman aşımı + zorla sonlandırma, ya da "kullanıcı hatası". 10a bu yüzden atomic bayrakla çıkışlı yazıldı.
- **Q16 (yeni)** Birden çok aktörün `onStop`'u `main` sonunda hangi sırayla çalışır (çocuklar ebeveynden önce mi)? Şimdilik tüm örneklerde `onStop`'ta yazdıran en çok bir aktör var; sıra verilirse yeniden düşünülür.
- **Q17 (yeni)** `isolated` aktöre giden mesaj alanında aktör tutamacı/`shared`/`mutex`/kanal olduğu gibi geçer, nesne kopyalanır/devredilir: iç içe grafikte nesne ile tutamacın karışımı (14'te `Range` içinde tutamaç) onaylı mı?
- **Q18 (yeni)** `isolated` sınıf yalnız `Actor` alt sınıfında mı geçerli, `isolated` aktörün `isolated` olmayan ebeveyn/çocuğu olabilir mi (çocuk kapanma kuralı iki yığın arasında nasıl)?
- **Q19 (yeni)** Fonksiyon tipli alan (`work : int()`, 22) bugün zaten geçersiz; 22'deki tanı metni mevcut kural metni mi olacak yoksa gönderim kuralına özel mi?
