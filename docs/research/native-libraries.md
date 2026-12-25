# Ağ: TCP, HTTP/1.1 ve TLS; dış C kütüphaneleri

23 Aralık 2026. Tasarım önerisi; karar değildir, kod yazılmadı, uygulama beta'dan sonradır. Kararların kaynağı `docs/DECISIONS.md`.

> **2026-12-24:** ayrıştırıcı kararı değişti: llhttp gömülür (DECISIONS.md K-148). §4'ün kuralları test listesi olarak kalır, §17'deki llhttp maddesi geçersizdir.

**Kullanıcının verdiği kararlar:** önce TCP; HTTP/1.1 ayrıştırıcısı saQut'ta yazılır, llhttp gömülmez; site önce şifresiz HTTP ile açılır; OpenSSL gelince TLS eklenir; TCP'yi ve TLS'i C++ runtime'ı verir. Bu belgenin geri kalanı öneridir.

## Öneri özeti

1. **`net` (C++ runtime).** `tcpListen`, `tcpConnect`; `accept`, `read`, `write`, `close`, `setTimeout`. `Connection` ve `Listener` içinde numara taşıyan düz struct'tır. Her bağlantı kendi thread'inde düz kodla yürür; bekleyen thread işçiyi tutmaz.
2. **Runtime'da eksik olan iki şey:** bekçide zaman aşımı ve ad çözümlemeye ayrı havuz. `epoll` bekçisi, park etme ve kapatınca uyandırma hazır.
3. **`http` (saQut).** Ayrıştırıcı `byte[]` üzerinde gezer ve katıdır: şüpheli her istek reddedilir. Geçici bir deneme bunun bugünkü dille yazılabildiğini gösterdi: 34 kalıbın hepsi beklenen sonucu verdi.
4. **Çatı küçüktür:** `httpListen`, `server.accept()`, `exchange.reply(...)`, `fileResponse`. Yönlendirme düz `switch` ile yazılır; dilde lambda saklanamadığı ve thread'e gönderilemediği için yönlendirme tablosu yoktur.
5. **TLS sonradan aynı `Connection`'ın arkasına girer.** Bağlantıyla yazılmış kod değişmez, yalnız açan satır değişir (`tcpListen` → `tlsListen`). Bunun TCP'den istediği altı şey §3'te.
6. **OpenSSL gömülmez**, ilk kullanımda sistemden `dlopen` ile açılır.

## Yapılan: TCP (24 Aralık 2026)

§1'deki `net` modülü ve §3'ün TCP'den istedikleri yazıldı (`std/net.sqt`, `src/runtime/net_*.{h,cpp}`, `ffi_net.cpp`; bekçide bitiş anı `watcher_deadlines.h`; testler `tests/sqt/net_*.sqt`, `tests/net.py`; `bench/tcp_echo.sqt`). HTTP ve TLS kodu yoktur. Tasarımdan ayrılan ya da tasarımın söylemediği yerler: ad çözümlemede `runBlocking` bitiş anı almadı, sorgu kendi 4 thread'lik havuzunda koşar ve çağıran bir `eventfd`'yi bekçide süreyle bekler; `tcpConnect` süresi 1'den küçükse hatadır; `setTimeout`'a negatif değer verilirse `read` ve `write` hata döner; hata dönen `write` bağlantıyı runtime'da kapatır; bir `read` en çok 256 KiB verir; yazmayı bitirme (yarım kapatma) kullanıcıya açık değildir, std modülü `rt_net_finish_writing`'i kendisi bildirir (`net.sqt`'teki `netFinishWriting` gibi); dinleyici kaydında sertifika alanı henüz yoktur (TLS ile eklenir); `--debug` satırı `main` bittiğinde yazılır, `exit()` ve panik yolunda yazılmaz. Callback grubu paniğiyle `write` içinde düşen thread sırayı bırakmış sayılır, ama o sırada bekleyen ikinci yazıcı ancak `close` ile uyanır.

## Yapılan: HTTP/1.1 sunucusu (24 Aralık 2026)

§4 ve §5 yazıldı; ayrıştırıcı llhttp 9.5.0'dır (`third_party/llhttp`, K-148): `std/http.sqt`, `src/runtime/http_*.{h,cpp}`, `ffi_http.cpp`; testler `saqut-tests http`, `tests/sqt/http_*.sqt`, `tests/http.py`; örnek `examples/site.sqt`. İstemci, TLS, `Range` ve önbellek yoktur. Tasarımdan ayrılan ya da tasarımın söylemediği yerler: tanınmayan metot llhttp yüzünden 501 alır (§4 "ayrıştırma hatası değildir" diyordu; programa ulaşmaz); llhttp'nin gevşek olduğu yerler (art arda boş satır, istek satırında çift boşluk, HTTP/0.9, 2.0 ve RTSP, `gzip, chunked`, 1.0'da `chunked`) kendi kodumuzda kapatıldı; hedefte `#`, `*`, `https://` ve çözülmüş yolda denetim karakteri 400'dür; parça satırı 64 KiB'i aşarsa 400, trailer'lar aşarsa 431, çerçevesi gövde sınırının 8 katını aşan parçalı gövde 413; isteğin süresi dolarsa bayt gelmişse 408, gelmemişse sessiz kapanış; `reply` süresi istek kuyruğa girerken başlar, `reply` çağrılınca kalkar, yazma ise 60 s ilerlemesiz kalırsa kesilir; `close()` henüz `accept` edilmemiş istekleri de kapatır; yanıta `Date` yazılmaz; klasör adresi sonda `/` olmadan da `index.html`'i verir, yönlendirme yapılmaz; std modülü artık kendi fonksiyonunu `spawn` edebilir; bekçiye thread beklemeyen süre (`scheduleAt`) eklendi. Testler süreleri yalnız `SAQUT_HTTP_TEST_TIMES` ile kısaltır (büyütemez).

## 1. `net` arayüzü

```saqut
struct Connection { id : long; remoteAddress : string; remotePort : int; }
struct Listener   { id : long; port : int; }

Result<Listener>        tcpListen(address : string, port : int);
Result<Connection>      tcpConnect(host : string, port : int, timeout : int);   // ms
Result<opt<Connection>> server.accept();      // null: dinleyici kapatıldı
Result<byte[]>          c.read(max : int);    // boş dizi: karşı taraf bitirdi
Result<void>            c.write(data : byte[]);
void                    c.setTimeout(milliseconds : int);
void                    c.close();
void                    server.close();
```

Tam bir sunucu; Ctrl+C ile düzgün durur:

```saqut
import { tcpListen, Connection, Listener } from "net";
import { signals } from "process";

void echo(c : Connection) {
    c.setTimeout(30000);
    while (true) {
        let part : byte[] = c.read(16384) catch e {
            break;
        };
        if (part.isEmpty()) {
            break;
        }
        c.write(part) catch e {
            break;
        };
    }
    c.close();
}

void stopOnInterrupt(server : Listener, interrupts : channel<int>) {
    interrupts.receive();
    server.close();
}

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    print("listening on port " + server.port.toString());
    spawn stopOnInterrupt(copy server, signals([2])?);
    while (true) {
        let c : Connection = server.accept()? else {
            break;
        };
        spawn echo(c);
    }
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

İstemci:

```saqut
import { tcpConnect, Connection } from "net";

Result<string> ask(host : string) {
    let c : Connection = tcpConnect(host, 7, 5000)?;
    c.write("hello" as byte[]) catch e {
        c.close();
        return Error(e.message);
    };
    let answer : byte[] = c.read(4096) catch e {
        c.close();
        return Error(e.message);
    };
    c.close();
    return answer as string;
}
```

### Davranış

| Konu | Öneri |
|---|---|
| Dinleme adresi | Sayısal adres; ad çözülmez. `"127.0.0.1"` yalnız bu makine, `"0.0.0.0"` bütün IPv4, `"::"` IPv4 ve IPv6 (`IPV6_V6ONLY` açıkça kapatılır). `::ffff:` önekli karşı adres düz IPv4 olarak yazılır |
| Port 0 | Çekirdek boş port seçer; gerçek port `server.port`'tadır. Testler hep bunu kullanır |
| Bağlanma | `host` ad ya da adres. Dönen adresler sırayla denenir; `timeout` hepsinin toplamıdır. Hata son nedeni yazar |
| `read` | En çok `max` bayt; gelen kadarıyla hemen döner. `max` 1'den küçükse hata |
| Karşı uç kapattı | Boş dizi. Bağlantı koptuysa (`ECONNRESET`) hata |
| `write` | Hepsini yazar; çekirdek yer açana kadar bekler. Hata dönerse ne kadarının gittiği bilinmez, bağlantı kapatılır |
| Aynı anda iki `write` | İkincisi sırasını bekler; veriler karışmaz |
| Aynı anda oku ve yaz | Serbest (iki thread) |
| `SO_REUSEADDR` | Açık: yeniden başlatılan sunucu hemen aynı portu alır. Linux'ta çalışan ikinci dinleyiciye izin vermez (denendi: `Address already in use`) |
| Backlog | `SOMAXCONN`; çekirdek `somaxconn` ile sınırlar (Linux 5.4'ten beri varsayılan 4096) |
| `TCP_NODELAY` | Hep açık. `write` bütün iletiyi aldığı için bekletmenin yararı yok |
| SIGPIPE | `send(MSG_NOSIGNAL)`; hata olarak döner |
| Tanıtıcılar | `SOCK_NONBLOCK`, `SOCK_CLOEXEC`; çocuk süreçlere geçmez |

Ayar fonksiyonu yoktur (`setNoDelay` gibi); gerçek ihtiyaç çıkarsa eklenir.

### Zaman aşımı

- Bağlantı başına tek süre: her `read` ve `write`'ın **ilerleme olmadan** bekleyebileceği en uzun zaman. Büyük bir `write`, baytlar aktıkça kesilmez. Okuma ve yazma için ayrı süre istenirse `read`'den önce `setTimeout` yeniden çağrılır.
- `0` süresizdir ve `net`'in varsayılanıdır. `http` kendi sürelerini koyar.
- `tcpConnect`'te süre zorunlu parametredir: unutulursa çekirdeğin dakikalar süren beklemesi yaşanır.
- Süre dolunca `read: timed out`. Bağlantı açık kalır, çağıran kapatır. `Result` yalnız metin taşıdığından program zaman aşımını başka hatadan ancak metinle ayırabilir.

### Durdurma ve sınırlar

- **Başka thread'den `server.close()`:** `accept` bekliyorsa uyanır ve `null` döner. Girdi sonunda `null` veren `readLine` ile aynı biçim; durdurma hata sayılmaz. Açık bağlantılar sürer; `main` onların thread'lerini zaten bekler.
- **Tek istemcinin hatası sunucuyu durdurmaz.** Linux'ta `accept`, bekleyen bağlantının ağ hatasını döndürebilir (`accept(2)`). `ECONNABORTED` ve o sayfadaki ağ hataları içeride yeniden denenir.
- **Tanıtıcı bitince (`EMFILE`, `ENFILE`):** bağlantı çekirdek kuyruğunda kalır ve `epoll` hazır demeyi sürdürür (denendi); hemen yeniden denemek işlemciyi boşa döndürür. `accept` 5 ms'den 1 s'ye uzayan aralıklarla dener, hata vermez.
- **Bağlantı sınırı `net`'te yoktur.** Kabul eden kod sınırı kendisi koyar; `http` koyar (§5).
- **Çok çekirdek:** tek dinleyici, tek kabul eden thread; `spawn` edilen thread'leri zamanlayıcı çekirdeklere dağıtır. `SO_REUSEPORT` ile çekirdek başına dinleyici şimdi yapılmaz.
- **Panic:** işleyen thread ölürse runtime bağlantıyı kapatır (K-162): yanıt başlamadıysa önce 500 gider, başladıysa bağlantı hemen kapanır.

## 2. Runtime: ne hazır, ne eksik

| Parça | Dosya | Durum |
|---|---|---|
| Tanıtıcı hazır olana kadar park etme | `src/runtime/watcher.{h,cpp}`: `waitForDescriptor`, `armDescriptor` + `awaitDescriptor` | hazır, soket için yeterli |
| Kapatınca bekleyeni uyandırma | `watcher.cpp`: `closeDescriptor` (`WaitResult::Closed`) | hazır |
| Bloklayan iş havuzu | `src/runtime/blocking.{h,cpp}`, `config.h`: 2 thread | hazır, ad çözümleme için dar |
| Numaralı kayıt tablosu örneği | `src/runtime/ffi_process.cpp`: `Processes`, `writeInput` | örnek alınır |
| Hata metni | `src/runtime/ffi_common.cpp`: `rt_ffi_error_reason` | `errno` için hazır |
| **Bekçide zaman aşımı** | `watcher.cpp`: `epoll_wait(..., -1)` | **eksik** |
| **Ad çözümleme havuzu** | | **eksik** |
| **Yazma sırası** | | **eksik** |
| io_uring | | yok; bu tasarım gerektirmez |

**Zaman aşımı.** `armDescriptor` bir bitiş anı alır, `WaitResult::TimedOut` eklenir. Bekçi bitiş anlarını sıralı tutar, `epoll_wait`'e en yakınını verir. Daha erken bir an eklenince uyanması için `eventfd` gerekir. Uyandırma, süre dolması ve kapatma aynı kilit altında karara bağlanır; bekleyen yalnız bir kez uyanır.

**Ad çözümleme.** `getaddrinfo` bloklar ve iptal edilemez. İki thread'li ortak havuzda iki yavaş DNS sorgusu bütün dosya işlerini durdururdu; ayrı, küçük bir havuz önerilir. Bağlanma süresi dolarsa çağıran döner, sorgu arkada biter; bunun için `runBlocking`'in de bitiş anı alması gerekir.

**Numara çekirdeğin tanıtıcısı değildir.** Struct'taki `id`, runtime tablosundaki kaydın hiç yinelenmeyen numarasıdır; soket kayıttadır. Linux kapanan soketin numarasını hemen yeni bağlantıya verir; kopyada kalan eski numara başkasının bağlantısına yazardı. `Process.id` bugün aynı biçimde çalışıyor. Özel tip yine yoktur.

**Kilit kuralı.** Tablo kilidi yalnız kaydı bulmak içindir. Kayıt sayaçlıdır ve kendi kilidi vardır: "açık mı bak → beklemeyen `recv`/`send` → gerekirse `armDescriptor`" tek kilit altındadır, bekleme kilitsizdir. `close` aynı kilidi alır. Böylece bir thread okurken öteki kapatıp numara başka sokete geçemez. `accept` ve `read` "önce dene, sonra bekle" sırasıyla çalışır.

## 3. TLS'in aynı arayüze girmesi için TCP'de şimdiden doğru kurulacaklar

1. **Struct'ta tanıtıcı değil numara** (§2). TLS kaydı aynı tablodadır.
2. **Kayıtta taşıma katmanı ayrımı:** düz ve TLS için ayrı `read`/`write`/`close` adımı. TLS'te `read` soketin *yazılabilir* olmasını bekleyebilir; bekleme yönünü adım söyler, `read` varsaymaz.
3. **Önce dene, sonra bekle.** OpenSSL'in içinde çözülmüş veri beklerken soket sessiz olabilir; önce bekleyen kod asılı kalır.
4. **Hata metni `errno`'ya bağlı olmasın.** Sarmalayıcı metni C++'ın doldurduğu `byte[]`'tan alabilmeli.
5. **Dinleyici kaydında isteğe bağlı sertifika yeri.** `accept` yalnız TCP bağlantısını alır; el sıkışma ilk `read`/`write`'ta, bağlantının kendi thread'inde olur. Yoksa ağırdan alan tek istemci sunucuyu durdururdu.
6. **Boş dizi "düzgün bitti" demektir.** TLS'te kapanış iletisi gelmeden kopma hatadır. Süre her beklemeye uygulanır, el sıkışma dahil.

Değişen tek yer:

```saqut
let certificate : Certificate = loadCertificate("chain.pem", "key.pem")?;
let server : Listener = tlsListen("0.0.0.0", 443, certificate)?;     // tcpListen yerine
let c : Connection = tlsConnect("example.com", 443, 5000)?;          // tcpConnect yerine
```

TLS ayrıca "seçilen protokol" (ALPN) bilgisini kayıtta tutar; HTTP/2 istenirse gerekir, sonradan eklemek arayüzü bozmaz.

## 4. HTTP/1.1 ayrıştırıcısı (saQut)

Girdi `byte[]`, çıktı üç durumdan biri: istek (ve kaç bayt tuttuğu), "daha çok bayt gerek", hata (durum kodu ve neden). Bağlantıyı bilmez; bu yüzden ağsız test edilir. `text.at(i)` yerine bayt dizisi gezilir: harf okumak bugün harf başına ~19 ns (PLAN'daki ölçüm), HTTP'nin yapısı da bayttır.

Kaynak: [RFC 9112](https://www.rfc-editor.org/rfc/rfc9112.html) (HTTP/1.1), [RFC 9110](https://www.rfc-editor.org/rfc/rfc9110.html) (anlam). "Katı" yazan yerde RFC daha gevşeğine izin verir.

| Konu | Kural |
|---|---|
| Satır sonu | Yalnız CRLF. Tek LF ve tek CR → 400 (§2.2; LF için katı) |
| İlk satırdan önce | En çok bir boş satır atlanır (§2.2) |
| İstek satırı | Tek boşlukla ayrılmış üç parça. Metot büyük/küçük harfe duyarlı bir belirteçtir; tanınmayan metot ayrıştırma hatası değildir. 8.000 bayttan uzun → 414 (§3 en az 8.000'i önerir) |
| Hedef | `/yol?sorgu`. `http://host/yol` biçimi de kabul **edilmelidir** (§3.2.2) ve `Host`'un yerine geçer. `CONNECT` → 501. Boşluk, denetim karakteri, ASCII dışı → 400 |
| Sürüm | `HTTP/1.1` ve `HTTP/1.0`; başkası → 505. HTTP/2 başlangıcı da böyle reddedilir |
| Başlık adı | Belirteç; `:` öncesi boşluk → 400 (§5.1). Küçük harfe çevrilir |
| Başlık değeri | Baş ve sondaki boşluk atılır; denetim karakteri → 400 |
| Katlanmış satır | 400 (§5.2) |
| `Host` | HTTP/1.1'de tam bir tane; yok, iki tane ya da bozuk → 400 (§3.2) |
| `Content-Length` | Yalnız rakam, taşma denetimli. `+3`, `3, 3`, iki satır → 400 (§6.3; aynı değerin yinelenmesinde katı) |
| `Transfer-Encoding` | Yalnız `chunked`; başka kodlama → 501 (§6.1). İki kez → 400 |
| İkisi birden | 400 ve kapat (§6.1). İstek kaçırmanın ana yolu |
| HTTP/1.0 + `Transfer-Encoding` | 400 ve kapat (§6.1) |
| Parçalı gövde | Boy onaltılık, taşma denetimli; `0x` yok. Uzantı okunur, atılır, satır boyu sınırlıdır (§7.1.1). Parça sonunda CRLF şart. Sondaki başlıklar (trailer) atılır (§7.1.2) |
| Kalıcı bağlantı | 1.1'de varsayılan; `Connection: close` ya da 1.0 → yanıttan sonra kapanır (1.0'ın `keep-alive`'ı desteklenmez) |
| Art arda istek (pipelining) | İstekten artan baytlar sonraki isteğin başıdır. Yanıtlar istek sırasıyla gider: yanıt yazılmadan sonraki istek işlenmez |
| `Expect: 100-continue` | Başlık geçerliyse ve gövdeden bayt gelmediyse `100 Continue` yazılır (RFC 9110 §10.1.1). Başka beklenti → 417. 1.0'da yok sayılır |
| Hata sonrası | Yanıt yazılır, bağlantı **her zaman** kapanır; kalan baytlar istek sanılmaz |
| Yüzde kodlaması | Yolda bir kez çözülür. Bozuk `%zz` ve `%00` → 400. Sorgu çözülmeden verilir |
| Yol kaçırma | Çözüldükten **sonra** adı `..` olan parça → 400. `%2e%2e%2f` de böyle yakalanır; `%252e` ikinci kez çözülmez |
| Sınırlar | Başlıklar 64 KiB ve 100 satır → 431; gövde 1 MiB → 413; ayarlanabilir |

**Denendi.** Geçici bir saQut ayrıştırıcısı aşağıdaki kalıpların hepsinde beklenen sonucu verdi. Geçerli bir parçalı istek 68 ayrı yerden kesildi; hepsi "daha çok bayt gerek" döndü. `http://host/yol` biçimi denemede yazılmadı.

Test listesi:

- *Kaçırma:* `Content-Length` + `Transfer-Encoding`; iki `Content-Length`; `3, 3`; `+3`; taşan sayı; `gzip, chunked`; iki `Transfer-Encoding`; 1.0'da `chunked`; `:` öncesi boşluk; katlanmış satır; yalnız LF; tek CR; değerde denetim karakteri.
- *Parçalı gövde:* geçerli + uzantı + trailer + ardından ikinci istek; taşan boy; `0x3`; boydan uzun veri; LF'li boy satırı.
- *İstek satırı:* çift boşluk, `HTTP/9.9`, HTTP/2 başlangıcı, `Host` yok, iki `Host`, `Host`'suz 1.0, baştaki boş satır.
- *Yol:* `/a/../../etc`, `/%2e%2e%2fsecret.txt`, `/a%00.png`, `/%zz`, `/%252e%252e/`, `/a%20b`.
- *Kesme:* her geçerli örnek her noktadan bölünerek ve tek tek baytla.

## 5. Küçük HTTP sunucusu

```saqut
struct HttpHeader   { name : string; value : string; }
struct HttpRequest  { method : string; path : string; query : string; headers : HttpHeader[]; body : byte[]; }
struct HttpResponse { status : int; headers : HttpHeader[]; body : byte[]; }

Result<HttpServer>        httpListen(address : string, port : int);
Result<opt<HttpExchange>> server.accept();      // null: sunucu kapatıldı
Result<void>              exchange.reply(response : HttpResponse);
void                      server.close();

opt<string>  headerValue(headers : HttpHeader[], name : string);
HttpResponse textResponse(status : int, text : string);
HttpResponse fileResponse(root : string, request : HttpRequest);
```

Bir siteyi açan en küçük program (`public/` klasörünü sunar):

```saqut
import { httpListen, fileResponse, HttpServer, HttpExchange } from "http";

void answer(exchange : HttpExchange) {
    exchange.reply(fileResponse("public", exchange.request)) catch e {
        print(e.message);
    };
}

Result<void> run() {
    let server : HttpServer = httpListen("0.0.0.0", 8080)?;
    while (true) {
        let exchange : HttpExchange = server.accept()? else {
            break;
        };
        spawn answer(exchange);
    }
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

### Yönlendirme

Lambda yalnız çağrı argümanıdır: alana konamaz (`InvalidFunctionValue`) ve `spawn`'a verilemez (`NotSendable`); ikisi de denendi. Bu yüzden `app.get("/x", ...)` biçimi kurulamaz. Lambda alan bir `serve(server, ...)` yazılabilirdi, ama bütün istekler tek thread'de sırayla işlenirdi. Yönlendirme bu yüzden istekten yanıta giden düz bir fonksiyondur:

```saqut
HttpResponse route(request : HttpRequest) {
    switch (request.method + " " + request.path) {
        case "GET /health":
            return textResponse(200, "ok");
        case "POST /echo":
            return textResponse(200, request.body as string);
        default:
    }
    return fileResponse("public", request);
}
```

`answer` içinde `exchange.reply(route(exchange.request))` yazılır. Ağ olmadan sınanabilir, derleyici her yolun yanıt verdiğini denetler. `/users/42` gibi yollar için tek yardımcı yeter: `matchPath("/users/:id", request.path) : opt<string[]>`.

### Durağan dosya

- `GET` ve `HEAD` dışındaki metoda 405 döner.
- Sonunda `/` olmayan klasör adresi 301 ile `/` ekli hâline gider (göreli adresle; `//baska-site` gibi bir yol dışarı götüremez).
- `path` ayrıştırıcıdan çözülmüş ve `..`'sız gelir; `fileResponse` yine de kendisi denetler, çünkü başka yerden de çağrılabilir.
- Adı `.` ile başlayan dosya ve klasör 404'tür (`.env`, `.git`). Klasörde `index.html` aranır; klasör listesi yoktur.
- Kök içindeki sembolik bağ izlenir ve kökün dışına çıkabilir. Belgelenir.
- Tür uzantıdan bulunur (`html css js json svg png jpg webp ico woff2 txt pdf wasm ...`), bilinmeyen `application/octet-stream`. Metin türlerine `charset=utf-8` eklenir.
- Dosya bütünüyle belleğe okunur. Büyük dosya, `Range` ve önbellek başlıkları sonraki dilimdedir.

### Yanıt ve bağlantı

- `content-length`'i ve `connection`'ı kütüphane yazar; kullanıcı bunları ya da `transfer-encoding`'i verirse `reply` hata döner. `HEAD`, 204 ve 304'te gövde gönderilmez. İçinde CR ya da LF olan başlık reddedilir: yoksa kullanıcı verisi yanıta başlık ekleyebilirdi.
- **Kapatma iki adımlıdır:** önce yazma yönü kapanır, kısa süre okunur, sonra bağlantı kapanır (RFC 9112 §9.6). Denendi: okunmamış veri varken hemen kapatınca istemci yanıt yerine `Connection reset by peer` gördü, iki adımda yanıtı okudu. `net`'te std'nin kullanacağı bir "yazmayı bitir" fonksiyonu gerekir.
- **İşleyiş:** bağlantıyı okuyan thread isteği `accept`'e verip biter. `reply` yanıtı yazar ve bağlantı kalıcıysa sonraki isteği okuyan yeni thread'i başlatır. Yanıtı bekleyen ayrı thread yoktur ve yanıt sırası kendiliğinden doğrudur.
- **`reply` hiç çağrılmazsa** (unutma) bağlantı ortada kalır; panic’te süre beklenmez, 500 hemen gider (K-162). Kayda bir son tarih konur: istek teslim edilince kurulur, `reply` ile kalkar, dolarsa bekçi bağlantıyı kapatır. Bekleyen thread olmadan çalışan bu süre, bekçideki zaman aşımının ikinci kullanımıdır. Açık nokta: denemede sunucu, açık bağlantı sayacı sıfırlanınca kapandı; bekçi saQut kodu çalıştıramadığı için bu yolla kapanan bağlantı sayacı düşürmez. Sayaç `net` kaydında tutulmalıdır, yoksa bir panikten sonra `server.close()` bitmez.
- **Süreler (öneri):** isteğin tamamı 30 s, boş kalıcı bağlantı 60 s, `reply` 60 s. İsteğe toplam süre konur; yalnız "ilerleme" ölçülseydi saniyede bir bayt gönderen istemci bağlantıyı sonsuza dek tutardı.
- **Bağlantı sınırı (öneri):** 1.024; dolunca yeni bağlantı kabul edilmez, çekirdek kuyruğunda bekler.

**Denendi.** Geçici `http` (yaklaşık 270 satır saQut) sahte bir `net` ile koşuldu. Ana sayfa, art arda iki istek, `HEAD`, `100-continue` ile parçalı gelen gövde, 404, 405, `.env`, `/..%2fsecret.txt` ve bozuk istek beklenen yanıtı verdi; dinleyici kapanınca program kendiliğinden bitti. Gerçek soket, süre ve yük denenmedi.

## 6. HTTP/2

Şimdi yapılmaz. İstenirse [nghttp2](https://nghttp2.org/documentation/programmers-guide.html) `dlopen` ile gelir; yalnız HTTP/2 işler, HTTP/1.1'in yerini almaz. TLS gerektirir. Kapıyı açık tutan ve bugün bedeli olmayan dört şey:

- `accept` bağlantı değil istek-yanıt çifti verir; HTTP/2'de aynı bağlantıdan birkaçı aynı anda gelebilir.
- Başlık adları küçük harftir (RFC 9113 §8.2).
- Yanıtta durum metni, istekte sürüm alanı yoktur.
- Büyük gövde gelince **çekilerek** okunur (`exchange.read(max)`), geri çağrıyla itilmez; akış denetimi bunu ister.

## 7. Dış kütüphane bağlama yolu

| | (a) `dlopen` | (b) gömme | (c) pakete `.so` | (d) saQut'ta yazma |
|---|---|---|---|---|
| Güvenlik yaması | dağıtımdan gelir | saQut sürümü **ve** kullanıcının programını yeniden derlemesi gerekir | aynı sorun, ayrıca dosya dağıtılır | bizim işimiz |
| `saqut build` çıktısı | tek dosya; hedefte kütüphane gerekir | tek dosya, eksiksiz | artık tek dosya değil | tek dosya |
| Kütüphane yoksa | anlaşılır `Result` hatası | olmaz | olmaz | olmaz |
| Sürüm farkı | bizde ele alınır | yok | yok | yok |
| CA deposunun yeri | dağıtımınki, hazır | elle aranır | elle aranır | elle aranır |

**OpenSSL → (a).** Alınmış karar da budur (K-55). Üç ek gerekçe:

- CA deposunun yolu kütüphaneye derlenirken yazılır. Ubuntu'nun `libssl.so.3`'ü başka bir dağıtımda çalıştırıldığında geçerli bir siteyi "unable to get local issuer certificate" ile reddetti; `SSL_CERT_FILE` verilince kabul etti. Gömülü OpenSSL her dağıtımda bu sorunu yaşardı.
- Dağıtımın `openssl.cnf` politikası kendiliğinden geçerli olur.
- Boyut: bu makinede `libcrypto` + `libssl` ≈ 7 MB. Kullanmayan program hiçbir şey ödemez.

**Karar ölçütü (sonraki kütüphaneler için):** ağdan gelen veriyi işleyen, sık güvenlik yaması alan ve dağıtımlarda yaygın olan → `dlopen`. Küçük, bağımlılıksız ve yaygın kurulu olmayan → göm. Kısa ve hız istemeyen → saQut'ta yaz.

### OpenSSL sürümleri

| Dağıtım | OpenSSL |
|---|---|
| Ubuntu 22.04 (en düşük glibc) | 3.0.2 |
| Ubuntu 24.04 | 3.0.13 |
| Ubuntu 26.04 | 3.5.5 |
| Debian 12 / 13 | 3.0.20 / 3.5.9 |
| Fedora 44 / rawhide | 3.5.10 / 4.0.4 |

- OpenSSL aynı ana sürüm içinde API/ABI uyumu garanti eder; 3.0 ve 1.1.1 artık desteklenmiyor, 3.5 LTS 2030-04-08'e kadar. Yeni ana sürüm iki yılda bir: 5.0, Ekim 2027 ([sürüm politikası](https://openssl-library.org/policies/releasestrat/)). Ubuntu 22.04'teki 3.0'ı dağıtım kendisi yamalıyor.
- **1.1 desteklenmez.** glibc 2.35 sınırımızın altında kalan dağıtımların sürümüdür.
- **Yalnız 3.0'da da bulunan fonksiyonlar kullanılır.** `SSL_set1_host` 4.0'da kullanımdan kaldırılmaya aday, yerine `SSL_set1_dnsname`/`SSL_set1_ipaddr` geldi ([kılavuz](https://github.com/openssl/openssl/blob/openssl-4.0/doc/man3/SSL_set1_host.pod)); 4.1.1'de hâlâ çalışıyor. Yenisi varsa o, yoksa eskisi çağrılır.
- **Makrolar `dlsym` ile bulunmaz.** Örnekler: `SSL_CTX_set_min_proto_version` → `SSL_CTX_ctrl(…, 123, …)`, `SSL_set_tlsext_host_name` → `SSL_ctrl(…, 55, …)`, `SSL_get_peer_certificate` → `SSL_get1_peer_certificate`. Sarmalayıcı alttaki gerçek fonksiyonu çağırır.
- **`libssl` tek tutamaçla açılır**, `libcrypto` sembolleri de ondan sorulur. Böylece iki kütüphane farklı sürümden gelemez. Bayraklar `RTLD_NOW | RTLD_LOCAL`; hiç `dlclose` edilmez.

Maliyet (sıcak disk önbelleği, 5'er koşu): `dlopen` 1,0–1,5 ms, başlatma 0,6–1,1 ms, `SSL_CTX` 1,2–2,2 ms, CA deposunu okumak 5–10 ms. Süreç başına bir kez ve yalnız kullanılırsa ödenir. Diske dokunduğu için `dlopen` ile CA okuması havuz thread'inde yapılır. Soğuk önbellek ölçülmedi.

AOT: `saqut build`'in bağlama satırı, içinde `dlopen` olan bir C nesnesiyle elle çalıştırıldı; çıkan program `libssl.so.3`'ü açtı. Ek kütüphane bağlamak gerekmiyor.

Kütüphane yoksa:

```text
tlsConnect "example.com": OpenSSL 3 or 4 is needed and was not found (looked for libssl.so.4, libssl.so.3)
```

İleride OpenSSL 5 çıkınca: yalnız denenmiş ana sürümler açılır, başkasında aynı hata verilir. Yalnız OpenSSL 5 bulunan makinede program, yeni saQut ile derlenene kadar TLS kuramaz; bilinmeyen ABI ile yanlış çalışmaktan iyidir.

## 8. Katman ve yeni kütüphane reçetesi

Bildirim saQut'ta, sarmalayıcı C++'tadır. C imzasını doğrudan `.sqt`'de bildirmek elendi: `SSL*` için tip yok, makrolar çağrılamaz, hata kuyruğu çağrıyla aynı OS thread'inde okunmalıdır.

`dlopen`'lı kütüphane için:

1. `src/runtime/<Ad>Functions.def`: kullanılan C fonksiyonlarının listesi (dönüş, ad, parametreler, zorunlu mu). `dlsym` döngüsü ve tipli işaretçiler bundan üretilir.
2. `src/runtime/ffi_<ad>.cpp`: sarmalayıcılar.
3. `std/<ad>.sqt`: gövdesiz bildirimler ve kullanıcının gördüğü `Result`'lı fonksiyonlar.
4. `tests/std/` örnekleri ve bir belge sayfası.
5. Gömülüyorsa 1. adım yerine `third_party/<ad>/` (sürümü yazılı, değiştirilmemiş kaynak), `CMakeLists.txt`'te bir satır ve `scripts/package.sh`'de lisans.

Bir kez yazılacak ortak parça `src/runtime/NativeLibrary.{h,cpp}`: aday adları sırayla dener, sonucu saklar, eksik zorunlu sembolde kütüphaneyi reddeder.

**İmza yanlışlığı üç yerde yakalanır:**

- saQut ↔ C++: bugünkü üretici (`tools/GenerateForeign.cpp`) prototip yazar, uyuşmayan gövde derlenmez.
- C++ ↔ C: CI'da ayrı bir hedef gerçek başlıkları içerir ve her satır için `static_assert(is_same<decltype(&SSL_new), …>)` üretir. Denendi: yanlış yazılan `SSL_write` hem 3.x hem 4.x başlıklarında derleme hatası verdi. Başlık yalnız CI'da gerekir. 4.0 bazı imzalara `const` ekledi; denetim 3.0 başlığıyla yapılır.
- Çalışırken: eksik sembol `Result` hatasıdır, çökme değil.

## 9. OpenSSL: bellek ve sahiplik

- **Tablo:** `id → {SSL*, soket, kilit, tamponlar}`. `process` modülü bugün aynı düzeni kullanıyor. Numara artar ve yeniden kullanılmaz; taslaktaki "sıra numarası" böylece ayrı alan olmadan sağlanır (§2).
- **Serbest kalma:** `close()` ile. Struct sayacı sıfıra inince hiçbir şey olmaz; "kendiliğinden kapanma yok" kararı budur (K-139). Boştaki bir `SSL` + iki bellek BIO'su ≈ 18,6 KB (4.1.1). `close()` süren çağrının altından nesneyi silmez: kayıt sayaçlıdır, son kullanan siler.
- **İki kez kapatma:** ikincisi bir şey yapmaz. **Kapandıktan sonra:** `read: the connection is closed`. Beklerken kapatılırsa bekleyen uyanır ve aynı hatayı alır (`closeDescriptor` bunu bugün yapıyor).
- **`SSL_CTX`:** istemci için süreçte bir tane; paylaşılmadan önce kurulur, sonra değiştirilmez. Sunucuda `Certificate` tutamacına aittir.

| Gönderim | Sonuç |
|---|---|
| `move` / anahtar sözcüksüz | numara taşınır, gönderen kullanamaz |
| `copy` | iki thread aynı bağlantıyı kullanır; biri kapatırsa öteki hata alır |
| `share` | işe yaramaz: `shared<Connection>` üzerinde üye çağrılamıyor. `copy` yeterlidir |

- **Aynı bağlantıyı iki thread kullanırsa:** `SSL` eşzamanlı kullanıma açık değildir. Kayıttaki kilit yalnız OpenSSL çağrısı sürerken tutulur, green thread beklerken **tutulmaz**; biri okumayı beklerken öteki yazabilir. Şifreli çıktı kilit altında sıraya konur, yoksa kayıtların sırası bozulur.
- **Baytlar:** beklemeyen çağrı (özet) dizinin belleğini kopyasız okur. Bekleyen çağrıda bugünkü kural geçerlidir: beklemeden önce kopyala. İlk sürüm böyle yazılır; hız sonra (K-141).
- **İşaretçi saklayan C fonksiyonu** saQut dizisi alamaz, C++'ın kendi kopyasını alır. Kısmî `SSL_write` tekrarında adres değişebileceği için `SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER` açılır.

## 10. OpenSSL ve green thread'ler

**Yığın.** Green thread yığını 256 KiB. Boyanmış yığınla ölçülen en derin kullanım:

| İş | 3.0.2 | 3.5.10 | 4.1.1 |
|---|---|---|---|
| İstemci el sıkışması | 8.200 | 10.792 | 10.936 |
| Sunucu el sıkışması | 8.200 | 8.200 | **16.104** |
| 8 KiB yazma | 5.768 | 6.152 | 7.048 |
| CA deposunu okuma | 816 (depo bulunamadı) | 6.144 | 6.144 |

P-256, RSA-4096 ve ML-DSA-65 sertifikaları 3.5 ve 4.1'de aynı sonucu verdi. OpenSSL green thread'in kendi yığınında çalışabilir; ayrı yığın gerekmez.

Ama `stackHeadroom()` bugün yalnız **16 KiB** ilerisine bakıyor ve bu yetmez. Taşma C'nin ortasında olursa thread öldürülür, OpenSSL kilidi tutulu kalabilir. Bu gövdeler için 64 KiB'lik denetim önerilir: panic C'ye girmeden verilir.

**Bekleme.** El sıkışma döngüsü: `SSL_do_handshake` → bellek BIO'sundaki baytları `send` et → `WANT_READ` ise bekçide bekle → `recv` → BIO'ya yaz.

| | Bellek BIO'su (öneri) | `SSL_set_fd` |
|---|---|---|
| epoll | olur | olur |
| io_uring | olur, yalnız soket kısmı değişir | olmaz, OpenSSL `read`/`write`'ı kendisi çağırır |
| SIGPIPE | `send(MSG_NOSIGNAL)` | süreci öldürür (denendi: kapalı karşı uçta `Broken pipe`) |
| Bedel | fazladan bir kopya | yok |

io_uring kararlarda var, kodda yok; bugün yalnız `epoll` bekçisi var. Bellek BIO'su bu işi beklemez.

**OS thread değişimi.** Hata kuyruğu OS thread'ine bağlıdır; `SSL_get_error` işlemle aynı thread'de ve araya başka OpenSSL çağrısı girmeden sorulmalıdır ([kılavuz](https://github.com/openssl/openssl/blob/openssl-3.5/doc/man3/SSL_get_error.pod)). Denemede başka thread kuyruğu boş gördü. Kural: `ERR_clear_error` → işlem → `SSL_get_error` → metni kopyala, **hepsi beklemeden önce**. Kesme yalnız saQut kodundaki güvenli noktalarda olduğu için C çağrısının ortasında thread değişmez.

**Uzun işlem.** El sıkışma hesabı işçide koşar. Büyük özet parça parça yapılır, arada `rt_yield()` çağrılır. Havuzda yalnız 2 thread olduğundan hesap oraya verilmez.

**Geri çağrı ve panic.** C'den saQut kodu hiç çağrılmaz. OpenSSL'in geri çağrıları (ALPN seçimi) C++'tadır; yalnız C++ belleğine yazar, saQut nesnesi ayırmaz, istisna sızdırmaz. saQut sonuçları C dönünce kurulur. Böylece hiçbir panic C çerçevesinden geçmez.

**Süreç sonu.** OpenSSL 3.x çıkışta temizlik için `atexit` kaydeder; başka işçi o anda OpenSSL içindeyse tehlikelidir. `OPENSSL_INIT_NO_ATEXIT` ile başlatılır (4.0 bu kaydı zaten kaldırdı).

## 11. TLS: hatalar ve güvenli varsayılanlar

Bugün thread kaydındaki hata yalnız bir `int`. OpenSSL metni için sarmalayıcıya boş bir `byte[]` verilir, C++ onu doldurur. Runtime değişmez.

Metnin kaynağı sırayla: (1) sertifika denetim sonucu, (2) bilinen nedenler için kısa metin, (3) OpenSSL'in kendi metni. Sıra önemlidir: bir denemede kuyruğun ilk kaydı ilgisiz `STORE routines::unregistered scheme` idi, gerçek neden sertifikaydı.

| Durum (gerçek sitelerle denendi) | Kullanıcının göreceği |
|---|---|
| süresi dolmuş | `tlsConnect "…": the certificate is not trusted: certificate has expired` |
| ad tutmuyor | `… hostname mismatch` |
| kendinden imzalı | `… self-signed certificate` |

- `SSL_VERIFY_PEER`, ad ya da IP denetimi ve SNI her istemcide açık. Ad boşsa reddedilir: OpenSSL boş adda denetimi sessizce atlar.
- En düşük TLS 1.2. Dağıtım daha yükseğini istiyorsa düşürülmez.
- Karşı taraf TLS kapanışı göndermeden koparsa `read` boş dizi değil hata verir; yoksa kesilmiş veri tam sanılırdı.
- Denetimi kapatmak yalnız `allowInvalidCertificate = true` yazarak olur. Şirket ya da test sertifikası için doğru yol `authorityPath`'tir.

## 12. Özet, HMAC, rastgele bayt

```saqut
import { sha256, hmacSha256, csprngBytes, constantTimeEq } from "crypto";
import { hexEncode } from "encoding";

int main() {
    print(hexEncode(sha256("abc" as byte[])));

    let key : byte[] = csprngBytes(32);
    let expected : byte[] = hmacSha256(key, "message" as byte[]);
    let received : byte[] = hmacSha256(key, "message" as byte[]);
    if (constantTimeEq(expected, received)) {
        print("signature is valid");
    }
    return 0;
}
```

Özet ve HMAC saQut'ta yazılır, OpenSSL istemez ve `Result` döndürmez. Deneme SHA-256'sı `sha256sum` ile aynı sonucu verdi; hızı 95–99 MiB/s, OpenSSL'inki aynı makinede 213–342 MiB/s. `csprngBytes` çekirdeğin `getrandom` çağrısıdır. AES-GCM ve Ed25519 `libcrypto`'dan gelir ve `Result` döndürür; kendimiz yazmayız.

## 13. Kullanıcının kendi C kütüphanesi

Kapı açık: `from`'dan sonraki ad bugün yalnız `"runtime"`, ileride `from "libm.so.6"` olabilir. Açılırsa imzayı kimse denetleyemez, yanlış imza süreci çökertir. Kapıyı kapatmamak için şimdi:

- `from "openssl"` gibi özel adlar uydurulmaz; std hep `"runtime"` der.
- Tutamacın içindeki sayının işaretçi olduğu söylenmez, adres hiç verilmez.
- `byte[]` ve `string`'in bellekteki düzeni belgelenmez, söz verilmez.
- C'den saQut çağırma sözü verilmez.
- `NativeLibrary` OpenSSL'e özel yazılmaz.

Kullanıcı kütüphanesinin ne kadar yığın isteyeceği bilinmez; o çağrılar büyük yığınlı bir OS thread'inde koşmalıdır.

## 14. Uygulama dilimleri

Her dilim tek başına sınanır ve birleşir.

| # | Dilim | Nerede | Bitti sayılması için |
|---|---|---|---|
| 1 | Bekçide zaman aşımı | C++: `watcher`, `config.h` | süre/hazır olma/kapatma yarışı; boru ile sınanır, ağ gerekmez |
| 2 | `net`: dinle, bağlan (sayısal adres), kabul, oku, yaz, kapat, süre | C++: `ffi_net.cpp`; `std/net.sqt` | port 0 ile aynı süreçte iki uç; kapatınca uyanma; EMFILE; yarım kapanış |
| 3 | Ad çözümleme | C++: ayrı havuz | `localhost`; süre dolunca dönüş; DNS sürerken dosya okuma |
| 4 | HTTP ayrıştırıcısı | saQut: `std/http.sqt` | §4 listesi. 1–3'ü beklemez |
| 5 | HTTP sunucusu: `httpListen`, `accept`, `reply`, süreler, sınır | saQut; "yazmayı bitir" ve son tarih C++ | gerçek soketle §5 listesi; `curl` |
| 6 | Durağan dosya, MIME, `matchPath` | saQut | **site şifresiz HTTP ile açılır** |
| 7 | HTTP istemcisi: `httpGet`, `httpRequest` | saQut | kendi sunucumuza karşı |
| 8 | `sha256`, HMAC, `csprngBytes` | saQut; `getrandom` C++ | resmî örnek değerler |
| 9 | `NativeLibrary` + TLS | C++ | §15 |
| 10 | `httpListen(..., certificate)` ve `https://` | saQut | site TLS ile açılır |
| sonra | büyük gövde ve dosya akışı, `Range`, HTTP/2 | | istenince |

## 15. Test ve denetim

| Durum | Nasıl |
|---|---|
| TCP | port 0; IPv4, IPv6, ikisi birden; IPv6'sız makinede atlanmaz, beklenen hata denetlenir |
| Kesilen bağlantı | her adımdan sonra kapatan ve RST gönderen karşı uç |
| Thread | aynı bağlantıda iki thread; beklerken kapatma; işçi sayısından çok bağlantı; numara yeniden kullanımı |
| Yavaş istemci | saniyede bir bayt: toplam süre kesmeli |
| Sızıntı | döngüde aç/kapat, tablo boyu 0; CI'daki ASan |
| OpenSSL yok | aday adları değiştiren test bayrağı; beklenen hata metni |
| OpenSSL 3.0, 3.5, 4.x | Ubuntu 22.04 işi 3.0'ı kapsar; ötekiler dağıtım paketinden açılıp `LD_LIBRARY_PATH` ile |
| Yanlış sertifika | testte üretilen CA; süresi dolmuş, yanlış ad, kendinden imzalı, eksik zincir. CI internete çıkmaz |
| Yığın | sınırdaki yığınla TLS el sıkışması: panic C'den önce gelmeli |

**Denemeler nasıl yapıldı.** saQut örnekleri `saqut` 2.0.0-alpha.1 (tümleşik dal) ile, eksik modüllerin yerine sahte gövdeli dosyalar konarak koşuldu. Struct üyesi yalnız std'de tanımlanabildiği için `c.read(x)` denemede `m_read(c, x)` diye çevrildi; üye yazımı bugün `process`'te (`p.wait()`) çalışıyor. Çekirdek davranışları küçük bir Python betiğiyle, OpenSSL ölçümleri `gcc crypto.c && ./crypto 3 && ./crypto 4` ile (i5-10200H; 1 MiB boyanmış yığın; bellek BIO'su üzerinden iki uç; 3.0.2, açılmış Ubuntu paketinden) yapıldı. Programlar geçiciydi, repoda değildir. Hızlar başka işler koşarken ölçüldü, kabaca okunmalı.

**Doğrulanmadı:** soğuk önbellekte OpenSSL açılış süresi; FIPS kipi ve üçüncü taraf sağlayıcıların yığın kullanımı; istemci sertifikası; gerçek green thread içinde el sıkışma; sarmalayıcının TLS 1.1 sunucusunu reddi (yalnız `openssl s_client -min_protocol TLSv1.2` ile denendi: `unsupported protocol`); binlerce bağlantıda davranış.

## 16. Mevcut kararlar ve kodla çelişenler

1. **Tutamaç:** K-38 "opak tutamaç, bırakma fonksiyonu", K-139 "sayı taşıyan struct, kendiliğinden kapanma yok". Yenisini izledim; K-38 güncellenmeli.
2. **io_uring** (K-19, K-107), **`call_foreign`** (K-35) ve **`--bundle`** (K-55) kararlarda var, kodda yok. Üçü de bu tasarım için gerekmez.
3. **`text as byte[]` sonucu gönderilemiyor:** `let b : byte[] = text as byte[]; ch.send(b);` "`b` is borrowed" hatası veriyor. Dönüşüm her zaman yeni bir kopya olduğuna göre sahipli sayılması beklenir; `f()?` için düzeltilen hatanın benzeri olabilir. Bakılmalı.
4. **`atomic.add` ve `sub` değer döndürmüyor.** "Son çıkan kapatsın" sayacı için `compareExchange` döngüsü gerekti. Hata değil, eksik.
5. **Taslaktaki adlar** (`tcpRead(c, max)`) `process`'teki biçimden ayrı: Soru 2.
6. **Taslak `tlsConnect` hep denetler** der; kapatma seçeneği: Soru 5.

## 17. Reddedilen seçenekler

- **llhttp gömmek** (kullanıcı kararı). HTTP/1.x ayrıştırıcısı, MIT, ≈ 50 KB, bakımı sürüyor. saQut'ta yazınca C geri çağrısı, sürüm takibi ve ek lisans kalkar; bedeli, kaçırma kurallarının doğruluğunun bize geçmesidir. Bu yüzden §4'teki liste zorunludur. llhttp 9.5.0 denendiğinde çelişen ve yinelenen `Content-Length`'i, taşmayı, `:` öncesi boşluğu, tek LF'yi ve denetim karakterini reddetti; boyut sınırı ve `Host` denetimi yoktu.
- **Yalnız nghttp2:** HTTP/1.1 istemcisine cevap veremez. **http-parser:** arşivlendi.
- **OpenSSL'i gömmek:** yama almaz, CA deposunu bulamaz. **Pakete `.so` koymak:** tek dosyalık programı bozar.
- **TLS ya da AES'i saQut'ta yazmak:** yan kanal ve doğruluk riski.
- **`SSL_set_fd`, `dlclose`, C'den saQut'a geri çağrı.**
- **Bağlantıyı kanal yapmak:** bayt sınırı, süre ve yazma hatası kanalda anlatılamaz.
- **Gevşek ayrıştırma seçeneği:** kaçırma açığının kapısıdır.

## KULLANICIYA SORULAR

1. **HTTP ayrıştırıcısını sen mi yazacaksın, ajanlar mı?** JSON ve XML'i kendin yazmak istemiştin, bunu söylemedin. Önerim: sen istersen sen yaz; kurallar ve test listesi hazır, öteki dilimler beklemeden ilerler. Bedeli: güvenlik kuralları sıkıcı ve çok; site senin hızına bağlı kalır.
2. **Yazım `c.read(4096)`, `server.accept()` olsun mu; sunucu durdurulunca `accept` `null` dönsün mü?** Önerim evet: süreçlerdeki `p.wait()` ve `readLine`'ın `null`'ı ile aynı biçim. Bedeli: taslaktaki `tcpRead` adları değişir, `accept` satırına `else { break; }` eklenir.
3. **Yönlendirme düz `switch` ile olsun mu?** Önerim evet: bugünkü dille çalışır. Bedeli: `app.get("/x", ...)` alışkanlığı olanlara yabancı gelir. O biçim ancak fonksiyonlar değişkende saklanabilince mümkün olur.
4. **`sha256` OpenSSL olmadan da çalışsın mı?** Önerim evet: saQut'ta yazılır, her makinede çalışır, hata döndürmez. Bedeli: OpenSSL'in yaklaşık üçte biri hızında.
5. **TLS'te sertifika denetimi kapatılabilsin mi?** Önerim evet, yalnız `allowInvalidCertificate = true` yazarak. Bedeli: biri onu gerçek programda unutabilir. Koymazsak kendi makinesinde deneyen herkes sertifika dosyası göstermek zorunda kalır.
6. **Kapatılmayı unutulan bağlantı bildirilsin mi?** Elle kapatma kararı kalıyor. Önerim: `--debug` ile program biterken "2 connections were not closed" yazılsın. Bedeli: küçük bir ek iş.
