# pseudo/threads: thread/aktör sözde kodu

Amaç: sistem bittiğinde kullanıcının yazacağı kodun nasıl görüneceğini göstermek. Dosyalar çalıştırılabilir saQut
programı biçimindedir (`main`, `// OUTPUT:` / `// ERROR:` / `// PANIC:`), ama **hiçbiri bugün derlenmez**: thread
yazımı uygulanmadı. Kod yorumları İngilizce, bu belge Türkçe. Çıktılar deterministiktir (tek gönderen + FIFO, ya da
sonuçlar kimliğe göre toplanır); tek istisna `11` (sleep süreleri, 30 ms aralık).
`// ERROR:` satırlarındaki konum (`satır:sütun`) satırın ilk boş olmayan sütunudur, yaklaşıktır; tanı metinleri ve
kod adları (`UnhandledMessage`, `ActorMemberAccess`, `UseAfterMove`, `SendNonLocal`, `WeakSend`) benim önerimdir.

## Kullanıcı gözünden
- **Aktör tanımla:** `class X extends Actor { ... }` + mesaj başına bir `void onMessage(m : Tip)`; ~8 satırlık iskelet
  (ctor + bir `onMessage`). `onStart`/`onStop` isteğe bağlı.
- **Başlat / gönder / durdur:** `new X(...)` (başlatır), `x.send(msg)` (önce `let msg : Tip = {...};`), `x.stop()`:
  3 deyim. Gönderim kapı gibi çalışır: sonrasında `msg` kullanılamaz, saklamak için `copy msg`.
- **Cevap al:** isteğe `replyTo = this` (ya da bir `Channel<T>`) alanı koyulur, cevap ayrı bir `onMessage` olarak gelir
  (03, 17). Bekleyen çağrı yok; eşleme için kimlik alanı.
- **Öğrenilecek kavram sayısı:** `Actor` + `onMessage` + `send`/`stop` (çekirdek, 3); `Channel<T>(n)`, `close`,
  `receive() : opt<T>` (kanal, 06); `copy` (K-105); sonra isteğe bağlı: `shared`/`mutex`/`atomic` (15), `weak` (19),
  `sleep`/`setMaxRunning` (11). Yığın, OS thread, kopya, isolate kullanıcı kodunda **görünmez** (tek istisna P1 işareti).
- Dosyaların her biri tek bir gerçekçi iş: log toplayıcı, hesap servisi, iş havuzu, boru hattı, gözetmen, sunucu taslağı.

## Dosyalar
| Dosya | Açıklama |
|---|---|
| `01-hello-actor.sqt` | onStart/onMessage/onStop sırası, `stop` (kuyruğun sonuna girer) |
| `02-log-collector.sqt` | çok mesaj tipi, tip başına `onMessage`, cevap kanalı mesajın alanında |
| `02e-unhandled-message.sqt` | ERROR: karşılığı olmayan mesaj tipi |
| `03-request-reply.sqt` | tell, `this` ile geri adres, kimlikle eşleme (3 bekleyen istek) |
| `04-worker-pool.sqt` | dağıt-topla: 3 işçi, sonuçlar kanaldan, kimliğe göre sıralı yazım |
| `05-pipeline.sqt` | Splitter → Summer → Reporter, `Finish` mesajı zincirde ilerler |
| `06-channels.sqt` | 3 üretici 2 tüketici, `close`, `receive` null, for-each (öneri) |
| `07-supervisor.sqt` | panic, yalnız o aktör kapanır, `onStop` ile haber, kullanıcı kodunda gözetmen yeniden kurar |
| `08-onstop-panic.sqt` | `onStop` panic'i sessizce kapanır, program sürer |
| `09a-error-field-access.sqt` | ERROR: dışarıdan alan okuma/yazma |
| `09b-error-use-after-send.sqt` | ERROR: gönderilmiş değeri kullanmak |
| `09c-error-method-call.sqt` | ERROR: `send`/`stop` dışında metot çağrısı |
| `10a-preemption.sqt` | sonsuz döngüdeki aktör başkasını engellemez (K-98/K-115) |
| `10b-preemption-off.sqt` | `setPreemption(false)`: kooperatif davranış, çıktı sırası sabit |
| `11-sleep-and-limits.sqt` | `sleep`, uyanma sırası, `setMaxRunning`, `cpuCount`, `actorCount` |
| `12-deadlock.sqt` | iki aktör birbirini bekler: `// PANIC: fatal: all green threads are asleep (deadlock)` |
| `13-server-draft.sqt` | **TASLAK**, hayali `net` modülü: işleyici verilir, bağlantı başına thread yok; çalışmaz |
| `14-parallelism-open-p1.sqt` | OPEN P1: CPU ağır havuz; B/A/ara yol farkı yorumda |
| `15-shared-state.sqt` | P3: `shared<T>`, `mutex<T>` + `lock`, `atomic<T>` (hepsi öneri) |
| `16-send-field.sqt` | P2: alan/eleman gönderme: yerel ya da `copy` |
| `16e-error-send-field.sqt` | ERROR: `send(box.note)` |
| `17-calculator-interface.sqt` | P5: `this` mesajda, alan tipi interface, iki farklı istekçi |
| `18-closed-actor.sqt` | P6: kapanmış aktöre `send` → `false`; sınırlı kutu varyantı yorumda |
| `19-weak-helper.sqt` | aktör olmayan yardımcı ağaçta `weak<T>` geri referans |
| `19e-error-weak-send.sqt` | ERROR: `weak<T>` mesaj alanında |

## Dayandığı kararlar
K-116 (tamamı: `Actor`, tiplı mesajlar, tip başına `onMessage`, dış erişim yalnız `send`/`stop`, tell, panic + `onStop`,
`Channel<T>(n)`, sunucu işleyicisi), K-105 (`send` tüketir, `copy x`), K-95 (`weak`), K-98/K-103/K-115 (kesme),
K-107 (bloklayan I/O ayrı thread), K-86 (panic yalnız kendini öldürür), K-88 (`shared<T>`), K-79 (`as int` panic'i, 07'de).
K-114 (`scope`/`spawn`) **yazılmadı**: ertelendi, hiçbir dosyada yok.

## Açık sorular ve karşılaştırıldığı yer
- **P1 paralellik** → `14`. Kullanıcı kodu üç seçenekte aynı; fark yalnız (a) hız: B'de havuz hızlanma vermez, A'da çok çekirdek;
  (b) paylaşılan nesnede değişikliğin görünürlüğü: B'de alıcı gönderenin nesnesini değiştirir ve gönderen görür, A'da
  alıcı kopyayı değiştirir, görünmez (tek güvenli yol: cevap mesajı ya da `shared`/`mutex`); (c) maliyet: A'da büyük grafikte kopya,
  büyük `byte[]`'da sahiplik devri. Ara yolda yalnız sınıf başlığına işaret eklenir (`isolated class Worker extends Actor`).
- **P2** → `16`, `16e`. **P3** → `15` (`shared<T>`, `mutex<T>`, `atomic<T>`). **P4** ad listesi → `10b`, `11`.
  **P5** → `17`. **P6** → `18` (sınırsız kutu + yorumda sınırlı kutu ve karşılıklı kilitlenme riski). Bu beşi için ayrı varyant dosyası
  yazılmadı: kullanıcı kodunun görünüşü değişmiyor.

## Önerilen yazım (yeni icat ettiklerim, hepsi karar bekler)
1. `protected override void onStart()` / `onStop()`; `void onMessage(m : T)` **`override`'sız** (`Actor` `onMessage` bildirmez).
2. `new X(...)` aktörü kurar **ve başlatır**; değişken tutamaçtır, tutamaçta yalnız `send`/`stop` vardır (tutamaç tipi sınıfın kendisi).
3. `send(m) : bool`, `stop()` kuyruğa girer (daha önce gönderilenler işlenir). `onStop` normal `stop`'ta da çağrılır.
4. Mesaj gönderimi yerelden: `let m : T = {...}; a.send(m);` (sabit literal doğrudan `send({...})` yazılmadı: tipi çıkarılamaz).
5. `copy x` ifadesi (K-105'te var), `send(copy box.note)` ve `let s : Note = copy box.extras[0]` biçimi.
6. `for (const v : T in ch)` kanalda; `close()`; kapalıya `send` `false`; `ch.receive() : opt<T>`.
7. `import { Actor, Channel, sleep, yieldNow, cpuCount, setMaxRunning, maxRunning, setPreemption, actorCount, shared, mutex, atomic } from "thread";`
8. `share x`, `mutex(x)`, `atomic<long>(0)` + `add`/`get`, `lock (m as st) { ... }`, `shared<T>` alanına düz değer gibi erişim.
9. `isolated class X extends Actor` (yalnız yorumda, 14).
10. Interface alanlı geri adres: `interface Listener { void onMessage(m : Answer); }`, uygulayan sınıfta `public void onMessage`.
11. `let w : T = opt değer else { return; };` (özetteki `x else {…}`'in opt'a uygulanması, 07).

## Yazarken çıkan sorular (tahmin ettiklerim dahil)
- **Q1** Program `main` dönünce biter mi, çalışan aktörleri (10a'da sonsuz döngüdeki) öldürür mü? Tahmin: evet.
- **Q2** `stop()` kuyruğun sonuna mı girer (01 böyle yazıldı), yoksa hemen mi keser? Beklemeyi/bitişi öğrenmek için kanal gerekiyor (`onStop` sinyali); `stop` bekleyen sürüm yok.
- **Q3** Aktör sınıfında kurucu ne zaman çalışır (çağıranda), `onStart` yeni green thread'de mi? Tahmin: evet. Kurucuda `this`'i başkasına vermek serbest mi (07'de `onStart` içinde yapıldı, kurucuda değil).
- **Q4** `this`'in mesaja konulması gönderim tüketimi sayılmaz (03, 17); aynı aktörün tutamacının çoğaltılması serbest. Doğru mu?
- **Q5** Mesaj tipinin sınırı: sayı/string doğrudan `send(5)` olur mu, yalnız struct/class mı? (09c'de bilerek çıkarıldı.)
- **Q6** Aynı mesaj tipi için iki `onMessage` ya da alt-sınıf mesajı (miras) davranışı? Yalnız tam tip eşleşmesi varsaydım.
- **Q7** `onStart` içinde engelleyen `receive()`/döngü (06, 12) mesaj kutusunu o sürede işlemez; kabul mü, yoksa derleyici uyarısı mı?
- **Q8** Panic mesajı (stderr) `// OUTPUT:` ile ölçülmez; test yönergesi gerekir mi (`// STDERR:`)? Aktör panic'inde çıkış kodu 0 varsaydım.
- **Q9** `onStop` panic'i ve ana thread dışındaki panic'in süreç çıkış kodunu etkilemediği varsayımı (07, 08).
- **Q10** `weak` aktör içinde serbest; aynı aktörün iki nesnesi arasında geçerli. P1 (A) seçilirse aktör içi tek yığın olduğu için değişmez.
- **Q11** `atomic<T>` için `get()` adı, `mutex` için `tryLock`/zehirlenme (D6 testlerinde var) bu örneklerde kullanılmadı.
- **Q12** İç içe yapı: aktör kendi içinde başka aktör kurup `this`'ini ona veriyor (07); yaşam süresi: ebeveyn kapanınca çocuk ne olur? Çocuğu kimin durdurduğu açık.
- **Q13** `actorCount()` sayacına ölü ama `onStop`'u çalışan aktör girer mi (11'de yalnız canlı üç aktör yazıldı).
- **Q14** 13'teki `net` API'si tamamen hayal: işleyici, `ConnectionHandler` interface'i ve `Server.listen` adları örnektir.
