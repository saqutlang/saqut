# saQut 2: sürüm defteri

> Kullanıcının göreceği her değişiklik buraya yazılır; sürüm notu ve site bu listeden güncellenir.
> **Kural:** bir özellik `v2`'ye birleşirken satırı da aynı push'ta eklenir. "Site" sütunu `bekliyor` olan
> satır varken sürüm çıkmaz. Kararlar `DECISIONS.md`'de, yapılacaklar `PLAN.md`'de durur.

## 2.0.1 (yayımlanmadı)

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| Editör: yeniden adlandırma | F2; projenin bütün dosyalarında, `import` satırlarıyla; bozacaksa hiçbir şey değişmez | birleşti (2.0.1) | editor-setup: anlatıldı |
| VS Code: laboratuvar paneli | "saQut: Measure in Laboratory": alev grafiği, zaman şeridi, kanal/mutex/C tabloları, fonksiyon üstünde "N calls, X ms" | birleşti (2.0.1) | editor-setup, lab: anlatıldı |
| Editör: hover tipin içini gösterir | değişken, alan, değer üstünde struct, class, interface, enum gövdesi; `channel`, `mutex`, `atomic`, kısıt adları | birleşti (yerel) | editor |
| Editör: yazarken tamamlama ve imza yardımı | eksik argüman, `Map<`, sınıf gövdesi, `extends`, `extern`; enum beklenen yerde `Color.Red`; imzada gerçek tipler | birleşti (yerel) | editor |
| Debugger: `lock (m as v)` içinde enum adıyla görünür | eskiden `22`, artık `Color.Green` | birleşti (yerel) | anlatılmaz |
| Editör: imleçteki adın kullanımları boyanır; tipe git, gerçekleyen sınıflara git | `interface` adında "Go to Implementations" | birleşmedi (lsp-ozellik dalı) | editor-setup, lab: anlatıldı |
| Editör: projede sembol arama, katlama, seçimi büyütme, `import` yolu bağlantısı, çağrı hiyerarşisi | Ctrl+T, Shift+Alt+H | birleşmedi (lsp-ozellik dalı) | editor-setup, lab: anlatıldı |
| Editör: satır içi parametre adı ve yazılmayan tip ipuçları; anlamsal renk | `area(width: 3)`, `let n: int`; `saqut.inlayHints.*` ayarları | birleşmedi (lsp-ozellik dalı) | editor-setup, lab: anlatıldı |
| Editör: seçili satırları biçimleme | Format Selection | birleşmedi (lsp-ozellik dalı) | editor-setup, lab: anlatıldı |
| Editör: hızlı düzeltmeler: `;` ekle, kullanılmayan `import`u sil, yok sayılan `Result`ı `catch` ya da `?` ile ele al | ampul (Ctrl+.) | birleşmedi (lsp-ozellik dalı) | editor-setup, lab: anlatıldı |
| VS Code eklentisi: `/* */` yorumları yorum renginde | çok satırlı yorumun içi kod gibi renkleniyordu | birleşti (yerel) | anlatılmaz |
| `opt<T>` yereli `null` denetiminden ya da dolu atamadan sonra `T` sayılır (K-194); iki yeni uyarı | `if (e != null) { e.reply(h); }` | birleşti (yerel) | optional (yayında) |
| `defer` (K-192) | `defer db.close();`, `defer { … }`: blok nasıl bitirilirse bitsin, panic'te de çalışır | birleşti (yerel) | errors (yayında) |
| `saqut fmt` `share [1, 2]` ve `defer (f)()` arasındaki boşluğu korur | eskiden `share[1, 2]` | birleşti (yerel) | anlatılmaz |
| `static` fonksiyon ve `static const` (K-188) | `Color.black()`, `Color.max`, `Box<int>.empty()`; `private` kurucu artık kullanılabilir | birleşti (yerel) | classes, coming-from (yayında) |
| Kod biçimlendirici (K-187) | `saqut fmt app.sqt`, `saqut fmt klasör`, `saqut fmt --check`; editörde Format Document | birleşti (yerel) | cli (yayında) |
| `check` ve `build`: kullanılmayan kod uyarıları (K-186) | okunmayan yerel, kullanılmayan `import`, erişilemeyen kod; editörde soluk | birleşti (yerel) | cli (yayında) |
| `check` LLVM iyileştirmesine kadar derler; döngü notu (K-186) | `note: \`totals.step\` is read from memory again on every turn of this loop` | birleşti (yerel) | cli (yayında) |
| `saqut lint` (K-186) | `saqut lint app.sqt`, `saqut lint klasör` | birleşti (yerel) | cli (yayında) |
| HTTPS istemcisi (K-188) | `httpGet("https://…")`, `HttpFetch.certificates` (PEM içeriği, `byte[]`); sertifika hep denetlenir; paket `libssl.so.3` de taşır | birleşti (yerel) | http, openssl (yayında) |
| HTTPS sunucusu (K-197) | `HttpServerOptions.certificate` / `.key` (PEM içeriği); `httpListen` aynı | birleşti (yerel) | http (yayında) |
| Sunucu sertifikasını kapatmadan yenileme (K-199) | `server.setCertificate(certificate, key)` | birleşti (yerel) | http (yayında) |
| Green thread sayısı (K-199) | `threadCount()` (`thread` modülü) | birleşti (yerel) | thread-module (yayında) |
| Editör `opt<T>` ve `Result<T>` değerinde `T`'nin üyelerini de önerir; `check`'in hatası ipucu verir | `e.` yazınca `HttpExchange` üyeleri; değer önce `const value : T = e else { … };` ile alınır | birleşti (yerel) | anlatılmadı |
| `saqut <dosya>`, `run` ve `exec` uyarı basmaz (K-195) | ekranda yalnız program çıktısı, panic ve hata; `check` ve `build` uyarır | birleşti (yerel) | cli, errors (yayında) |
| Dil sunucusu çökünce nedenini yazar; yarım `export` bildirimi artık çökertmez (eklenti 0.2.6) | Output penceresinde sürüm, sinyal, işlenen istek, belge, imleç ve yığın izi; yalnız duran `true` satırı yok | birleşti (yerel) | editor-setup: anlatılmadı |
| `math`: `floor`, `ceil`, `round` `long` döndürür (K-196). **Eski kodu bozar** | `let d : double = floor(x)` derlenmez: `floor(x) as double`; `int` için `floor(x) as int` | birleşti (yerel) | math (yayında) |
| Editör gömülü üyelerde parametre adını ve tipini gösterir, altında bir satır açıklama | `byte[] create(length : int, value : byte)`, `void push(value : T)` | birleşti (yerel) | anlatılmadı |
| Hata ayıklayıcı: program çalışırken adım isteği hata kutusu çıkarmaz; `x.length` değerini gösterir, üstüne gelmek kutu çıkarmaz | `accept()` beklerken F10; `bitmap.length` | birleşti (yerel) | anlatılmaz |
| Değer atanmadan okunan değişkende ve alanda üyeler yine önerilir | `let h : HttpResponse; h.` (hata aynen kalır) | birleşti (yerel) | anlatılmadı |
| `buffer` yeniden yazıldı (K-198). **Eski kodu bozar** | `createBuffer(data)` verilen `byte[]` üstüne oturur; `b.writeInt(0, 7, true)`, `b.readInt(0, true)`; karşılıklar aşağıda | birleşti (yerel) | buffer (yayında) |
| `run --debug` sonundaki `saqut-desc:` satırı artık basılmaz | yalnız programın çıktısı | birleşti (yerel) | anlatılmaz |
| `Result<T>` değeri `T` yerinde kullanılınca ipucu `?`, `?? value`, `catch` biçimlerini söyler | eskiden "`as` ile çevir" | birleşti (yerel) | anlatılmadı |
| Bayrak komuttan ya da dosyadan önce de yazılabilir | `saqut --debug app.sqt`, `saqut -O0 run app.sqt` | birleşti (yerel) | cli: güncellendi (repo), yayında değil |
| `run` ve `fmt`: `.sqt` uzantısız ya da olmayan dosyada açık hata, çıkış 2 | `'hi' is not a .sqt file (rename it to hi.sqt)` | birleşti (yerel) | anlatılmadı |
| Yanlış komutta öneri; `help run`; `check klasör` ne yazılacağını söyler; `-o x.sqt` reddedilir | `saqut biuld` → `Did you mean \`build\`?` | birleşti (yerel) | anlatılmadı |
| Hata düzeltmesi: işçi sayısı kadar thread hiç beklemeden hesap yaparken `sleep` eden thread (ve `main`) uyanır | `sleep(100)` hiç dönmüyordu; `while` içinde yalnız `yieldNow()` eden thread’ler de uyuyanı bekletmez | birleşti (yerel) | anlatılmaz |
| `saqut help` `lab`'ın `--live` bayrağını ve rapor dosyasını (`-o`) yazar | `saqut lab app.sqt --live now.json` | birleşti (yerel) | anlatılmadı |
| Başka dilden gelen yazımlarda ne yazılacağını söyleyen tanılar; kalmış Türkçe ipuçları İngilizce | `int x = 5;`, `main() {`, `int f(int n)`, `println`, `len`, `and`, `elif`, `0..10`, `1.toString()`, `"a".toBytes()` | birleşti (yerel) | anlatılmadı |
| `int.parse` ailesinin hatası okunamayan metni gösterir | `the text is not a valid number: "12a"` | birleşti (yerel) | anlatılmadı |
| Düzeltme: `defer` içindeki atama blok bitince `opt<T>` daraltmasını düşürür; önceden boş `opt<int>` sessizce 0 okunuyordu | `{ defer { n = null; } } let m : int = n;` artık derleme hatası | birleşti (yerel) | anlatılmaz |
| Düzeltme: `lock` içinde panic olunca aynı kilidi isteyen `defer` 2 saniye beklemez, "mutex is poisoned" panic'i verir; öteki `defer`'ler çalışır | `defer { lock (m as x) { … } }` | birleşti (yerel) | errors: anlatılmadı |
| Düzeltme: `defer` içinde yerel taşıma ya da paylaşma hatası "lambda" değil `defer` der | `defer c.send(a);` | birleşti (yerel) | anlatılmaz |
| Çok uzun `else if` zinciri tek hata verir ve `switch` önerir | 255'ten uzun zincir | birleşti (yerel) | anlatılmaz |
| Çok uzun ifade zinciri derleyiciyi çökertmez, tek hata verir | on binden fazla parçalı `x + x + …` | birleşti (yerel) | anlatılmaz |
| Hata düzeltmesi: program beklemeye geçince `print` çıktısı dosyaya ya da boruya gider | `print("listening"); sleep(5000);` sırasında TERM ile durdurulan sunucunun günlüğü boş kalıyordu | birleşti (yerel) | anlatılmaz |

### `buffer`: eski ve yeni

2.0.0'daki büyüyen `Buffer` ve `BufferReader` kalktı. Yenisi dizinizin üstünde bir görünümdür: büyümez, her işlem yeri ve bayt sırasını alır (`true` küçük uçlu), sığmayan işlem panic'tir.

| 2.0.0 | 2.0.1 |
|---|---|
| `newBuffer()` | `createBuffer(byte.create(n))` |
| `newBuffer(true)` (büyük uçlu) | `createBuffer(byte.create(n))`, her çağrıda `false` |
| `out.writeByte(v)` | `b.writeByte(at, v)` |
| `out.writeShort(v)`, `writeInt`, `writeLong`, `writeDouble` | `b.writeShort(at, v, true)` … |
| `out.writeInt(u as int)`, `writeLong(u as long)` | `b.writeUint(at, u, true)`, `b.writeUlong(at, u, true)` |
| `out.writeBytes(data)` | `b.set(at, data)` |
| `out.writeString(s)` (uzunluk + metin) | `b.writeInt(at, s.byteLength, true); b.writeString(at + 4, s);` |
| `out.toBytes()` | `b.bytes` (kopyasız), kopya için `b.clone().bytes` |
| `out.data.length` | `b.bytes.length` |
| `newBufferReader(data)` | `createBuffer(data)` |
| `input.readByte()?` | `b.readByte(at)` (`Result` değil) |
| `input.readShort()?` (işaretsiz) | `b.readUshort(at, true)`; işaretli: `b.readShort(at, true)` |
| `input.readInt()?`, `readLong`, `readDouble` | `b.readInt(at, true)` … |
| `input.readBytes(n)?` | `b.bytes.slice(at, at + n)` |
| `input.readString()?` | `b.readString(at + 4, b.readInt(at, true))` |
| `input.remaining()` | `b.bytes.length - at` |
| (yoktu) | `readUint`, `readUlong`, `writeFloat`, `readFloat`, `a.copy(hedef, at)`, `clone`, `concat([a, b])` |
| `bench --runs <n>`: program toplam n kez koşar; `bench --profile` kaç kez koşturduğunu, örnek sayısını ve açılış/kapanış payını ayrı yazar | `saqut bench app.sqt --profile --runs 1000` | birleşti (yerel) | cli (yayında) |
| Laboratuvar: program bir kez ölçülerek koşar (çağrı ağacı, beklemeler, C çağrıları, ayırmalar; çalıştırmadan bulunan kullanılmayan fonksiyonlar ve en büyük dosyalar). Ölçüm programı yavaşlatır, `run` ve `build` etkilenmez | `saqut lab app.sqt -o report.txt` | birleşti (yerel) | lab (yayında) |

## 2.0.0 (2026-12-27)

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| Terminal ekranı (`tools/tui`, kaynak kodda) | `saqut tools/tui/main.sqt`: klasör ve kaynak, Run, Build, Bench, Docs; fare ve klavye | birleşti, denetlendi | anlatılmaz (pakette yok; 2.1'de anlatılır) |
| Yok sayılan `Result` ipucu `yield` istemez | `handle it with work(...) catch e { ... };` (değerli `Result` için de) | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| Editörde tip adının üstüne gelince üyeleri listelenir | enum'un bütün değerleri, class'ın alan ve metot imzaları (gövdesiz), struct alanları, interface ve `extern` bloğu imzaları | birleşti, denetlendi | editor-setup |

## 2.0.0-rc.1 (2026-12-26)

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| `check` her dosyayı denetler | `main` istemez (`run`, `build` ister); import edilen kendi dosyalarının uyarılarını da gösterir | birleşti, denetlendi | cli |
| Yığın taşması uydurma yer yazmaz | `panic: stack overflow` (thread'de `(thread spawned at …)`); eskiden `at <unknown>:0:0` | birleşti, denetlendi | what-stops-when (stack overflow bölümü) |
| Hata ayıklayıcı `Error.type`'ı adıyla gösterir | `type = ErrorType.NotFound` (eskiden `1`) | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| `saqut docs <ad>` çoğul adlı sayfayı üyeden önce gösterir | `saqut docs error` → `errors` sayfası, altında `Logger.error` | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| `Random` yöntemlerinin panic'i çağıran satırı gösterir | `r.randomInt(5, 1)` → `… at app.sqt:4:11` | birleşti, denetlendi | anlatılmaz (sürüm notu) |

## 2.0.0-beta.3 (2026-12-26)

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| Blok yorum editörde görünür | bildirimin üstündeki `/** … */` ya da `/* … */` içine yazılan her şey üzerine gelince, tamamlamada ve imza yardımında çıkar (`//` gibi); `@param` gibi etiketler olduğu gibi gösterilir, ayrıca işlenmez (kullanıcı, 2026-12-25) | yayında | yazıldı (sitede yayında): editör kurulumu |
| Kısa ömürlü tek nesne döngüsü daha hızlı | aynı boydaki nesneler sayfaları doldurmuşken `new`/bırak döngüsü | yayında | anlatılmaz (sürüm notu) |
| Sondaki virgül | `[1, 2,]`, `enum E { A, B, }` | yayında | yazıldı (sitede yayında): diziler, enum |
| `run` ve `build` da uyarı gösterir | `saqut run x.sqt`: bakılmayan `Result` uyarısı stderr'e, program başlamadan önce; çıkış kodu ve stdout aynı | yayında | yazıldı (sitede yayında): hatalar ("saqut check and the editor warn" cümlesi), komut satırı |
| Kaynak açılırken ölen thread de bir şey sızdırmaz | bağlanırken, dosya açarken, `exec` beklerken panic | yayında | anlatılmaz (sürüm notu; beta.2'nin "bilinen sorunlar"ı) |
| `build` işlemci hedefi | `saqut build x.sqt -o x --cpu v3` (`v1 v2 v3 v4 native skylake znver3`; `ir` de alır); yazılmazsa `v1`, her x86-64'te çalışır; yetmeyen bilgisayarda program açılışta eksiği söyleyip durur | yayında | yazıldı (sitede yayında): komut satırı (`build`) |
| Küçük düzeltmeler | dosyaya yazan `log.with(…)` thread'e gönderilir; `forEach` içindeki değişiklik panic'i çağıran satırı gösterir; `atomic<decimal>` taşması çağıran satırı gösterir; hata ayıklayıcıda `Error.stack` metin olarak görünür; `ir --why`de vektörleştirme nedenleri sade dille; `\x00` hatasının ipucu NUL'u anlatır; `saqut help` `check`in uyarı da verdiğini söyler; `saqut docs <ad>` imza bloklu başlıkları ad sayar ve yalnız o girişi gösterir; `saqut docs struct` doğrudan sayfayı açar, `saqut docs array-members.push` yalnız ilgili bölümü gösterir; istemcide eksi `HttpFetch.maxBody` `InvalidArgument` ile reddedilir; `mutex` değerine yalnız `lock` ile ulaşılır (`m.get()`, `m.lock()`, `m.unlock(x)` derleme hatası) ve std'nin `__` sınıfları import edilemez; `5000000000 as long`, `3000000000 as uint`; `Error.type` tutarlılığı (iletiler aynı): `terminal.size` terminal yokken `Unsupported` (Other idi); `stdin.read(0)`, `Process.signal` ve `sendSignal` geçersiz sinyal numarası, `streamBodies` olmayan sunucuda `HttpExchange.read` `InvalidArgument` (Other); `parseMultipart` hataları `InvalidData` (Other; `formPairs` ile aynı); `replyFile` dosya yokken `NotFound` (InvalidArgument; dosya olmayan yol InvalidArgument kalır); `Json.get`/`Toml.get` ve `getString`/`getInt` gibi türevleri eksik alanda `NotFound` (InvalidData; tip uyuşmazlığı InvalidData kalır); `json`/`toml`/`xml` `toString`: yazılamaz değer `InvalidArgument`, 512 düzeyden derin ya da 100 MB'tan uzun `LimitReached`; `parseXml` derinlik sınırı `LimitReached`; `XmlNode.child` çocuk yoksa `NotFound`; `zoneOffset` bilinmeyen dilim `NotFound` (bozuk dilim dosyası artık `InvalidData`); `time` kalıbı bozuk (kapanmamış tırnak, `a` olmadan `h`) `InvalidArgument`; `parseIni` sıfır baytı `InvalidData` | yayında | anlatılmaz (sürüm notu) |
| `Error` zenginleşti: `type` (`ErrorType`), `code`, `cause`, `stack` (hatanın geçtiği yol); `ErrorType` adı artık yerleşik | `Error("bulunamadı", ErrorType.NotFound)`, `Error("ayarlar okunurken", e)`, `print(e.stack)` | yayında | yazıldı (sitede yayında): hatalar sayfası |
| Kullanıcı FFI’si, 1. dilim: `extern` bloğu ile C kütüphanesi çağırma (sayılar, `string`, diziler, `out`); C büyük yığında koşar | `extern "libz.so.1" { c_ulong compressBound(n : c_ulong); }`; `compress2(d, out n, s, len, 6)`; `build` gereken kütüphaneleri stderr’e yazar | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): yeni sayfa C kütüphaneleri |
| Kullanıcı FFI’si, 2. dilim: `handle` ve kapatıcı, `closes`, `extern optional` + `load()`, `frees`; panic’te tutamaçlar kapanır; uzun C çağrısı ötekileri durdurmaz | `handle Box close(b) { free_box(b); }`, `extern optional "libz.so.1" as z { … }`, `z.load()?` | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): C kütüphaneleri |
| Kullanıcı FFI’si, 3. dilim: tutamaç `out` ile alınır (`sqlite3_open`), `borrowed` dönüş, `opt<dizi>` NULL geçer, ikinci `x.close()` zararsız (eskiden panic), `extern`’li programda `main` ana OS thread’inde kalır (yanındaki thread’ler için `setMaxRunning` sınırı ayrıca sayılır), `build` isteğe bağlı kütüphaneyi ayrı yazar, C imzasında sık hatalara ipucu | `int sqlite3_open(name : string, out db : opt<sqlite3>);`, `borrowed Ad f();`, `data : opt<int[]>` | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): C kütüphaneleri |
| Kullanıcı FFI’si, 4. dilim: blok içi `struct` (C yerleşimi; giriş, `out`, `opt`, dönüşte kopya, `frees`), boyutu ve ofsetleri elle yazılan union/büyük struct, C’den gelen struct’ta `string` alan; bir sonuç panic verince çağrının öteki tutamaçları sızmaz; sahiplik ikinci kez dönen tutamaçla da gider | `struct SDL_FRect { x : f32; … }`, `struct SDL_Event(128) { type : uint at 0; }`, `bool SDL_PollEvent(out e : SDL_Event);` | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): C kütüphaneleri |
| `borrowed` dönen ve hiçbir şeyin bitiremediği tutamaçlar runtime tablosuna girmez: uzun çalışan programda bellek büyümez (1 milyon farklı işaretçide yaklaşık 120 MB büyüyordu) | `borrowed Ad f();`, `handle Ad;` | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): C kütüphaneleri |
| Standart kütüphaneye `sqlite`, `openssl` (özetler, HMAC, güvenli rastgele bayt) ve `zlib` girdi; C kütüphanesi yalnız modülü import eden programda aranır | `import { openDatabase } from "sqlite";`, `from "openssl"`, `from "zlib"`; `compress(data)`, `openGzWriter(path)`; örnekler `examples/libraries/` | yayında (GitHub ASan ve TSan temiz) | yazıldı (sitede yayında): `sqlite`, `openssl`, `zlib` |

## 2.0.0-beta.2 (2026-12-25)

> Sayfaların çoğu yazıldı ve sitenin `v2` dalında; siteyi kullanıcı yükler. Komut satırı sayfasına `--why`, `--trace` ve `--perf` sürümden sonra yazıldı.

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| Panic'le ölen thread'in açık bıraktıkları kapanır | dosya, soket, sunucu, HTTP isteği (istemci hemen `500` alır), süreç boruları; normal bitişte hiçbir şey kapanmaz; `move` ile gönderilen kaynak alanın olur, `copy` ile verilenin sahibi değişmez | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): thread'ler (panic), dosyalar, net, http, process ("thread ölse de bağlantı açık kalır" anlamındaki cümleler silinir) |
| `decimal` kanal, kilit ve atomik içinde | `channel<decimal>(8)`, `mutex<decimal>(0.0)`, `atomic<decimal>(0.0)`; `atomic` toplaması taşarsa her kipte panic | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): decimal ("cannot hold a `decimal` for now" cümlesi silinir), kilitler ve kanal/mutex/atomic üyeleri (`atomic` tipleri listesi) |
| Üslü `decimal` sabiti | `let x : decimal = 1e3;` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): decimal, sabitler (üs artık hata değil) |
| `exec` dizi sabitini tipsiz yazdırır | `saqut exec '[1, 2]'` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): komut satırı |
| Editörde "kullanımları bul" projedeki öteki dosyalara da bakar | `area` üstünde Shift+F12 | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): editör kurulumu |
| Dizi gezen sayaçlı döngüler hızlandı (sınır denetimi döngüden önce bir kez; panic davranışı aynı) | `for (let i : int = 0; i < a.length; i += 1)` | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| Çok çekirdekte kilit ve mesajlaşma hızlandı | aynı `mutex`'i bekleyen, birbirine kanaldan yazan çok sayıda thread | birleşti, denetlendi (TSan temiz) | anlatılmaz (sürüm notu) |
| HTTP sunucusu: `http` modülü (llhttp ile; klasör sunma, `matchPath`, süreler ve sınırlar) | `httpListen("0.0.0.0", 8080)?`, `fileResponse("public", exchange.request)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `http` sayfası, `examples/site.sqt` örneğiyle (yazılınca `tests/docs.sh`'teki adlar silinir) |
| TCP: `net` modülü (dinleme, bağlanma, zaman aşımı, IPv6, ad çözme; `--debug` kapatılmayan bağlantıyı söyler) | `let c : Connection = tcpConnect("example.com", 80, 5000)?;` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `net` sayfası (yazılınca `tests/docs.sh`'teki altı ad silinir) |
| `time` tamamlandı: takvim, tarih yazma ve okuma, saat dilimleri, süreler | `now().format("dd.MM.yyyy HH:mm")`, `parseIsoDate(text)?`, `date.addMonths(1)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `time` sayfası, `examples/calendar.sqt` ile |
| `cli`: seçenek, bayrak, alt komut ve yardım metni | `let cli : Cli = newCli("greet", "Says hello");` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `cli` (adı komut satırı sayfasıyla karışmasın), `examples/greet_cli.sqt` ile |
| `log`: düzeyli, zaman damgalı günlük; dosyaya ya da stderr'e | `newLogger(LogLevel.Info).with("port", 80).info("ready")` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `log` |
| Ayar dosyaları: `ini`, `dotenv`, `toml` | `parseToml(text)?.getInt("port")?`, `loadEnvFile(".env")?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): bir sayfa, `examples/config.sqt` ile |
| `mapOf(entries)`; `Map` thread'e gönderilince ipucu `entries()` der | `mapOf(channel.receive())` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `map` sayfası |
| Kullanılmayan std fonksiyonları derlenirken atlanır | — | birleşti | anlatılmaz (sürüm notu: derleme süresi) |
| `serialize` ve `deserialize`: struct'ı bayta çevirip geri alma; bozuk ya da başka tipin verisi `Error` | `serialize(city)`, `deserialize<City>(data)?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `serialize`, `examples/cache.sqt` ile |
| Generic çağrıda tip yazılabilir | `deserialize<City>(data)`, `first<int>(list)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): generic sayfası; `Serializable` kısıtı |
| `regex`: arama, gruplar, değiştirme, bölme; süre her desende sınırlı, Unicode | `compileRegex("(?<year>\\d+)")?.find(text)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `regex`, `examples/grep.sqt` ile; en başta: metinde `\` ve `{` iki kez yazılır |
| `enum` değerinin metni adıdır, `opt`'unki içindekinin metni ya da `null`; `print` ve diziler de böyle yazar | `Color.Red.toString()`, `print(find(3))` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): enum, optional ve `print` geçen yerler |
| `int`'e sığmayan sabit, sığan aşırı yüklemeye gider | `list.push(5000000000)` | birleşti | gerekmez |
| Hata iletileri: ayrılmış sözcük ad olunca tek ve açık hata; `Set`/`Map` diziye atanınca doğru yol; bilinmeyen saat dilimi | `let copy : int = 1;` → `copy` is a reserved word | birleşti | gerekmez |
| `print` metni olan her değeri yazar; kendi sınıfının `toString()`'ini de | `print(true)`, `print([1, 2])`, `print(user)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): ilk program ve sınıflar sayfası; `print(x.toString())` yazan örnekler sadeleşir |
| `bool as string` | `true as string` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): dönüşümler sayfası |
| Tek başına yazılan `catch` ve `else` bloğu `yield` istemez | `save() catch e { print(e.message); };` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `errors` sayfası, `fs` sayfasındaki cümle |
| HTTP istemcisi: yönlendirme, zaman aşımı, bağlantıyı yeniden kullanma, parça parça okuma | `httpGet("http://localhost:8080/")?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `http` sayfası (HTTPS yok, önüne nginx) |
| HTTP sunucusu parça parça gönderir ve alır, sınırları ayarlanır | `exchange.start(200, headers)?`, `body.write(data)?`, `exchange.read(65536)?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `http` sayfası |
| HTTP: dosyayı belleğe almadan gönderme (`Range`, `ETag`), form, çerez, dosya yükleme, bağlantıyı devralma (`upgrade`), istemcinin adresi | `exchange.replyFile(path)?`, `parseMultipart(request)?`, `setCookie("id", "7", options)?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `http` sayfası, `examples/fetch.sqt`, `events.sqt`, `upload.sqt` ile |
| `net`: `connection.localAddress()`, `lookup(name)` | `lookup("localhost")?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `net` sayfası |
| `for..in` `Map`, `Set` ve `iterator()` yazan class'ları gezer; gezerken anahtar eklemek ya da silmek panic. `forEach` artık kopya üzerinde gezmez, aynı kural onda da geçerli | `for (const name : string, count : int in counts)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `map` ve `classes` sayfaları |
| Yanlış yazılan üye adında yakın ad; genel üyeler de listede | `a.mxa()` → did you mean `max`? | birleşti | gerekmez |
| `url`: adres ve sorgu ayrıştırma, kurma | `parseUrl(text)?`, `parseQuery("a=1&b=2")?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `url` |
| Metin ve dizi ekleri: `toUpper`, `padStart`, `repeat`, `lines`, `words`; `sort(compare)`, `min`, `max`, `sum`, `chunk`, `zip` | `"istanbul".toUpper("tr")` → `İSTANBUL` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `string-members` ve `array-members` sayfalarına ekler, `examples/table.sqt` ile |
| LLVM ne yaptı, derleme süresi nereye gitti | `saqut ir x.sqt --why`, `saqut run x.sqt --perf`, `saqut build x.sqt --trace` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `cli` sayfasına üç başlık. Not: "vectorized" yazan döngü çalışırken yine tek tek yürüyebilir (diziler üst üste binerse) |
| `Map` ve `Set`: anahtarla bulma, ekleme sırasıyla gezme | `counts.set("elma", counts.getOr("elma", 0) + 1)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `map` (ikisi birlikte), `examples/wordfreq.sqt` ile |
| Dosyayı parça parça okuma ve yazma, izleme, desenle arama, kilit, dosya bilgisi, geçici dosya | `openRead("a.log")?.readLine()`, `watch("src")`, `glob("*.sqt")` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `fs` ve `path` sayfalarına ekler, `tail` ve `wordcount` örnekleriyle |
| `encoding`: base64, hex, URL ve HTML kaçışı | `base64Encode(data)`, `urlDecode(text)?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `encoding` |
| `hash`: `sha256`, `sha512`, `md5`, `crc32`, HMAC, parça parça özet | `hexEncode(sha256(data))` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `hash`, `examples/sha256sum.sqt` ile |
| `buffer`: ikili veri yazma ve okuma | `newBuffer().writeInt(5)`, `newBufferReader(data).readInt()?` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni sayfa `buffer`, `examples/hexdump.sqt` ile |
| Aynı adlı fonksiyonlarda struct ve dizi sabiti doğrudan yazılır | `exec("git", ["status"], {directory = dir})` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `functions` sayfasında bir cümle |
| Komut çalıştırmaya klasör, ortam ve zaman aşımı; sinyal gönderme, program bulma | `exec("make", [], options)`, `p.isRunning()`, `findProgram("git")` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `process` sayfasına ekler, `examples/taskrunner.sqt` ile |
| `os` ve `sys` tamamlandı: ev ve geçici klasör, açık kalma süresi, ortam değişkenleri | `homeDirectory()`, `allEnv()`, `setEnv("A", "1")` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `os`, `sys` sayfalarına ekler, `examples/sysinfo.sqt` ile |
| `math` tamamlandı (trigonometri, logaritma, bit işlemleri, `clamp`, `gcd`…) | `sin(x)`, `clamp(n, 0, 10)`, `countOnes(bits)` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): `math` sayfasına ekler |
| Rastgele sayılar: hızlı ve güvenli olan ayrı | `randomInt(1, 6)`, `new Random(2026)`, `secureBytes(32)`, `uuid()` | birleşti | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `random` sayfası, `examples/dice.sqt` örneğiyle (parola için yalnız `secure…`) |
| Terminalden tuş tuş okuma, terminal boyutu | `import { read } from "stdin";`, `import { setRaw, size, Size } from "terminal";` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `terminal` sayfası, `examples/keys.sqt` örneğiyle (Ctrl+C'nin bayt 3 geldiği yazsın) |
| `bench --profile` derlemeyi aşama aşama gösterir | `saqut bench app.sqt --profile` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): komut satırı sayfasındaki örnek çıktı ve açıklaması (site beta.1'i anlatıyor) |
| JSON: `json` modülü (katı okuma, kurma, yazma; hata satır, sütun ve alan adı söyler) | `let user : Json = parseJson(text)?;`, `user.getString("name")?`, `user.toString()?` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `json` sayfası, `examples/json.sqt` örneğiyle (yazılınca `tests/docs.sh`'teki adlar silinir) |
| XML: `xml` modülü (DTD'siz, katı okuma, kurma, yazma) | `let root : XmlNode = parseXml(text)?;`, `root.child("title")?.text()` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `xml` sayfası, `examples/xml.sqt` örneğiyle (yazılınca `tests/docs.sh`'teki adlar silinir) |
| CSV: `csv` modülü (katı okuma, sütun adıyla değer, yazma; hata satır ve sütun söyler) | `let table : Csv = parseCsv(text)?;`, `row.get("city")?` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): yeni `csv` sayfası, `examples/csv.sqt` örneğiyle (yazılınca `tests/docs.sh`'teki csv adları silinir) |
| 15 sözcük ad olarak ayrıldı: `is match union abstract constructor async await try throw finally operator typeof instanceof macro defer`; metot, alan ve enum değeri adı olarak serbest | `let match = 1;` hata, `text.match(...)` serbest | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): değişkenler (ad kuralları); **sürüm notunda "kırabilir" diye yazılır** |
| Editör, std struct'larının üyelerini de gösterir | `process.` → `wait`, `connection.` → `read` | birleşti | anlatılmaz (sürüm notu) |
| ASCII metinde harf harf gezme ve `at` hızlandı | `for (const c : string in text)` | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| Editörde bayt/yazı dönüşümünün üstüne gelince UTF-8 denetimi olup olmadığı yazar | `bytes as string` | birleşti, denetlendi | anlatılmaz |

**Düzeltilen hatalar** (sitede anlatılmaz, sürüm notuna yazılır)
- Sonucu zaten yeni olan bir dönüşümü ya da döngüde gezilen diziyi thread'e verirken gereksiz `copy` isteniyordu.
- `let x : opt<int>= 5;` gibi `>` ile `=` bitişik yazılınca söz dizimi hatası veriyordu.
- `nan` bazen `-nan` diye yazılıyordu.
- `print` ile yazılamayan bir değerde ipucu, derlenmeyen bir kod öneriyordu.
- Biten bir alt sürecin `input` tanıtıcısı program sonuna kadar açık kalıyordu.
- Yarıda kesilen `build` ve `bench` geçici klasörünü bırakıyordu.
- `main`'in yığını taşınca ya da çok fazla thread açılınca, çıktı dosyaya veya boruya gidiyorsa önceki `print` satırları kayboluyordu.
- `"x" + a.toString() + oku()?` gibi bir ifadede `oku()` hata verince (ya da `return`, `break`, `continue`, `yield` ile çıkılınca) önce hesaplanan değerlerin belleği geri verilmiyordu.
- Alandan okunan bir değer ile `??` aynı çağrının argümanlarıysa derleyici iç hata verebiliyordu.
- Bir argümandan sonra gelen `else`/`catch` bloğu o argümandaki değişkeni değiştirince program çöküyordu ya da yanlış değer okuyordu.
- Alt süreç başlatılınca önceden kurulmuş `SIGCHLD` dinleyicisi siliniyordu.
- Std'deki bir sınıfın hiç çağrılmayan metodu derleyiciyi çökertebiliyordu.
- Bozuk UTF-8 içeren metinde `for..in`, `length` ve `at`'ten farklı sayıda harf veriyor, metnin sonundan taşabiliyordu; artık üçü aynı.

## 2.0.0-beta.1 (2026-12-24)

| Özellik | Örnek | Durum | Site: güncellenecek yer |
|---|---|---|---|
| Profiler: süre nereye gidiyor | `saqut bench app.sqt --profile` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): komut satırı sayfası |
| Tipi satırda görünen ilk değerde tip yazılmaz | `let a = true;`, `let p = new Parser(text);` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): değişkenler, tipler, for döngüsü, sınıflar, modüller; örneklerin sadeleşmesi |
| Otomatik import | `readF` + Enter, import satırı eklenir | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): editör kurulumu |
| "Import et" düzeltmesi ve adın hangi dosyada olduğunu söyleyen ipucu | `import it: import { JSONNode } from "json.sqt";` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): editör kurulumu, modüller |
| Parametre gösterme | `readFile(` yazınca imza | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): editör kurulumu ("yok" yazan cümle silinir) |
| `static` ve diğer ayrılmış sözcüklerde ne yazılacağı | `static` → dosya düzeyinde fonksiyon | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): sınıflar |
| Yok sayılan `Result` uyarısı | `work();` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): hatalar sayfası |
| Açılan `Result`/`opt` sonucu thread'e `copy`'siz gönderilir | `let c : Conn = accept()?; spawn serve(c);` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): thread sayfası (gereksiz `copy` varsa silinir) |
| Lambda dönüş tipi her tip olabilir | `Result<void>() { return; }`, `int[](x : int) {...}` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25) |
| Sabit dizinin metodu doğrudan çağrılır | `[1, 2].map(int(x : int) { return x * 2; })` | birleşti, denetlendi | yazıldı ve yayında (saqut.com, 2026-12-25): dizi üyeleri |
| Başka dillerin sözcüklerine ne yazılacağı söylenir, editörde tek tıkla düzelir | `var x = 5;` → "write `let x = ...;`" (`var`, `auto`, `final`, `val`, `func`, `function`, `def`) | birleşti, denetlendi | anlatılmaz (sürüm notu) |
| `check`, `run` ve `build` kendi dosyalarındaki unutulan ad için de import satırını yazar | `import it: import { eight } from "deep/numbers.sqt";` | birleşti, denetlendi | yazıldı (modüller) |

**Düzeltilen hatalar** (sitede anlatılmaz, sürüm notuna yazılır)
- Değer veren bir bloğun (`else`, `catch`, `if`, `switch`) içinde bir tane daha olunca derleyici çöküyordu; alpha.1'de de var.
- Kurucudaki `private`/`protected` yok sayılıyordu, artık uygulanıyor (sınıflar sayfasında bir cümle: `static` gelene kadar `private` kuruculu sınıftan nesne üretilemez).
- 100'den çok uyarı olan dosyada sonraki hata kayboluyor, derleyici iç hata veriyordu.
- `--debug` ile, çalışırken hesaplanan `const` yazısı olan program doğru bitse de 4 koduyla çıkıyordu.
- Bilinmeyen tip bir kez, kendi iletisiyle (`unknown type`) yazılıyor.
- `virtual`, `super` gibi desteklenen sözcükler yanlış yerde yazılınca "not supported yet" denmiyor.

Sitede ayrıca düzeltilecek: `bytes as string` UTF-8'dir ve denetlemez (tip dönüşümü sayfasında bir cümle).

## 2.0.0-alpha.1 (2026-12-23)

saQut 2'nin ilk açık sürümü; site bu sürümü anlatır.

- **Dil:** struct, class, interface, enum, generics, lambda, modüller, `opt<T>`, `Result<T>`, `decimal`, aşırı yükleme, `switch`, değer veren `if`/döngü (`yield`)
- **Bellek:** referans sayma, döngü toplama, `weak<T>`
- **Thread'ler:** `spawn`, `channel`, `onMessage`, `mutex`, `atomic`, `move`/`copy`/`share`; çok çekirdek
- **Standart kütüphane:** `fs`, `path`, `stdin`/`stdout`/`stderr`, `utf8`, `latin1`, `os`, `sys`, `terminal`, `time`, `math`, `process`, `thread`, `memory`
- **Komutlar:** `run`, `check`, `build`, `ir`, `bench`, `exec`, `docs`, `lsp`, `dap`
- **Editör:** VS Code eklentisi (hatalar, tamamlama, tanıma git, hata ayıklayıcı)
- **Paket:** tek `tar.gz`, derleyici ve bağlayıcı istemez; glibc 2.35 ve üstü
