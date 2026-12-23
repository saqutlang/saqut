# alpha.1 CLI ve FFI taslağı

22–23 Aralık 2026'da kullanıcıyla konuşulan CLI ve FFI planı. Kararların kaynağı `DECISIONS.md` (K-132, K-137–K-140); çelişirse orası geçerlidir. alpha.1'in dışında kalan bölümler nottur, iş emri değildir. İş sırası: kalan temizlik, decimal, FFI, CLI.

Karar (kullanıcı, 23 Aralık 01:06): alpha.1'de durulacak. alpha.1'e girenler: kalan temizlik, decimal, FFI'nın ilk yarısı (1, 2 ve 3. adımlar) ve CLI. Bunlar bitince yeni işe başlanmaz.

- Sonraya kalanlar: 4. adım ve sonrası. OpenSSL, crypto ve TLS sonra. HTTP'ye ancak kullanıcı söyleyince başlanır.
- Kullanıcının yazacağı: JSON ve XML ayrıştırıcıları. Ajanlar bunları yazmaz. Eksik ne varsa kullanıcı yazarken ortaya çıkacak, sonraki planı o belirler.

## Komutlar

```
saqut [komut] [dosya] [bayraklar]

saqut run app.sqt                    # derle, çalıştır
saqut build app.sqt -o app.elf       # tek dosya ELF üret
saqut check app.sqt                  # sadece hataları göster
saqut bench app.sqt
saqut ir app.sqt --fn hesapla --asm
saqut exec "3 + 4 * 2"
saqut docs
saqut lsp
saqut dap
```

## Kullanıcının söyledikleri

- Komut listesi güzel.
- `test` komutu eklenmeyecek, o ayrı bir süreç. `check` yeterli.
- `tokens` ve `ast` şüpheli: bütün projede çıktı dev gibi oluyor. Query benzeri bir sistem ise ayrı bir proje.
- Tek dosyanın IR'si tek başına çıkarılamaz, çünkü import edilen değerlerin tipleri ve başka dosyalara giden çağrılar işin içinde.
- V1'deki `--` ayırıcısı çalışmıyor.

## Öneriler (son onay bekliyor)

### Argüman kuralı

Karar (kullanıcı, 23 Aralık): sıra hep komut, dosya, bayraklar. Bayraklar en sonda durur. `build` için `-o` zorunludur, ad verilmezse dosya üretilmez ve hata verilir.

```
saqut run app.sqt --debug -- girdi.txt --hizli
```

Karar (kullanıcı, 23 Aralık): `--` işaretinden öncekiler derleyicinin, sonrakiler programın. Yalnız ilk `--` yutulur, sonrakiler programa olduğu gibi gider. Öneri: `--` yoksa derleyicinin tanımadığı her şey hata versin, hata metni doğru yazımı göstersin.

### tokens ve ast

V2'de henüz yapılmadı (#325 açık). Yapılmasın. K-56'daki "ajan dili komuttan öğrenir" işini `check --json` ve `docs` görür.

### ir

```
saqut ir app.sqt --fn hesapla
saqut ir app.sqt --fn hesapla --asm
```

- Her şey import'larıyla birlikte derlenir, yalnız istenen dosya ya da fonksiyon yazdırılır.
- Çıktı LLVM-IR'dir, optimizasyondan sonraki hâliyle. `-O0` ham hâlini, `--asm` makine kodunu verir.
- HeavyIR ve LightIR komut olmaz. Bugünkü `--dump-hir` gibi geliştirici bayrağı kalır.
- Fonksiyon inline edilip kaybolduysa boş çıktı yerine nereye gömüldüğü söylenir.

### Çıktı ve bayraklar

- Çıktı hep okunur metindir, `--json` yazılınca JSON olur.
- `--jit`, `--gc-threshold` ve `--gc-stats` kalkar.
- `--dont-optimize` yerine `-O0`, `-O1`, `-O2`, `-O3` gelir.
- Derleyicinin kendi testleri kullanıcıya görünen yardım metninde yer almaz.

## decimal tipi

kullanıcı (23 Aralık): decimal LSP'den daha önemliydi, unutuldu. V1'de vardı, V2 kararında (2.1) "yok" yazıyor. O karar değişir.

LightIR'de `dec` hazır: 128 bit, virgülden sonra 18 basamak, en çok yaklaşık 1,7 × 10²⁰. HeavyIR, tip denetimi ve std onu tanımıyor. Asıl iş bu bağlantıdır.

```
let fiyat : decimal = 19.90;
let toplam : decimal = fiyat * 3;
print(toplam);   // 59.7
```

Öneriler:

- Sabit: `19.90` tipini bağlamdan alır, tam sayı sabitleri gibi. Bağlam yoksa bugünkü gibi `double`.
- Karıştırma: `decimal` ile `double` ya da `int` değişkeni karışmaz, `as` ister. Dilin genel kuralı zaten bu.
- Taşma: sürüm kipinde de panic versin. Para hesabında sessizce sarmak kabul edilemez.
- std: `toString`, `decimal.parse`, `round`, `abs`, `min`, `max`.

## FFI planı

FFI, V1'deki sistemin V2 yazımıyla kurulmuş hâlidir: imza gömülü bir `.sqt` dosyasında, gövde derleyicinin içinde. Kullanıcı şimdilik kendi FFI'sini ekleyemez. Sırası CLI'dan önce.

### Karar verilenler

- Yazım: `ffi` sözcüğü yok, gövdesiz imza ve `from` yeter.
- Hata: başarısız olabilen işlem `Result` döndürür, `Result<void>` eklenir.
- Metin: sınırdan olduğu gibi geçer. Dosya okuma `byte[]` verir, UTF-8 ve Latin-1 çevirisi ayrı fonksiyonlardır.
- Çıkış: `exit(n)` çıktıyı boşaltır ve hemen biter, thread'leri beklemez.
- Bekleme: süreç, soket, Ctrl+C, klavye ve dosya değişikliği tek `epoll` bekçisinden izlenir. Havuz normal dosya işini yapar.
- Süreç çıktısı: `for ... in` ile okunur.
- Hata kodu: programın 1 ile bitmesi `exec` için hata değildir. `Result` yalnız program başlayamazsa hata olur.
- Çocuk süreç: bizim program bitince yaşamaya devam eder, durdurmak isteyen `kill` yazar.
- Adlar: V1 adları kalır. `run` yerine `exec`, `createDirectory` yerine `mkdir`.
- Tarih: `date` tipi ertelendi, `nowMillis` var.

Tutamaçlar: `Connection`, `Listener`, `Process`, `Library` gibi tipler içinde sayı taşıyan sade struct'lardır. Thread'e her struct gibi gönderilir, özel tip gerekmez. Açan kapatır, kendiliğinden kapanma yoktur.

Öneri: struct soket numarasının yanında bir de sıra numarası taşısın. Linux kapanan soketin numarasını yeni bağlantıya verir. Sıra numarası tutmazsa eski kopya başkasının bağlantısına yazmak yerine hata alır.

### Sıra ve yer

C++ gövde yalnız işletim sistemine ya da hazır C kütüphanesine gidilen yerde yazılır. Geri kalanı Saqut'ta yazılır.

alpha.1 yalnız ilk üç sırayı kapsar. Aşağıdaki diğer satırlar ve "Saqut'ta yazılacaklar" şimdilik nottur, iş emri değildir.

| Sıra | Modüller | Nerede yazılır |
|---|---|---|
| 1 | fs, path, stdin, stdout, stderr, utf8, latin1 | FFI; path, utf8, latin1 Saqut'ta |
| 2 | os, sys, terminal, time, math | FFI |
| 3 | process | FFI |
| 4 | net | FFI |
| 5 | random, crypto | random Saqut'ta, crypto FFI |
| 6 | tls, http | tls FFI, http Saqut'ta |
| 7 | compress | FFI |
| 8 | ipc | FFI |
| 9 | library (ihtiyaç olursa) | FFI |
| Paralel | Map, Set, Buffer, Stream, encoding, json, xml | Saqut |

Paralel satırdakiler FFI'yi beklemez. Yalnız `encoding` 6. adımdan önce bitmeli, çünkü HTTP onu kullanır.

### Thread'ler

`thread` modülü ne callhost ne FFI. `spawn`, `channel`, `lock` ve `atomic` dilin parçasıdır, zamanlayıcı da runtime'ın içindedir. `std/thread.sqt` bugün hazır:

```
sleep(milliseconds)   yieldNow()        cpuCount()
setMaxRunning(count)  maxRunning()      setPreemption(on)
```

Bu yüzden V1'deki `sys.sleep` ve `osCpuCount` V2'ye taşınmaz.

### 1. Dosya ve giriş çıkış

```
// fs
Result<byte[]>   readFile(path : string);
Result<byte[]>   readFile(path : string, offset : long, size : int);
Result<void>     writeFile(path : string, data : byte[]);
Result<void>     appendFile(path : string, data : byte[]);
Result<void>     createFile(path : string);
Result<void>     copyFile(from_ : string, to : string);
Result<void>     renameFile(from_ : string, to : string);
Result<void>     removeFile(path : string);
bool             existsFile(path : string);
bool             isFile(path : string);
bool             isDirectory(path : string);
Result<bool>     isEmpty(path : string);
Result<long>     fileSize(path : string);
Result<long>     modifiedTime(path : string);
Result<string[]> list(path : string);
Result<string[]> walk(path : string);
Result<void>     mkdir(path : string);
Result<void>     rmdir(path : string);       // yalnız boş klasör
Result<void>     removeAll(path : string);   // içindekilerle

// path
string join(parts : string[]);
string normalize(path : string);
string dirname(path : string);
string basename(path : string);
string extension(path : string);
bool   isAbsolute(path : string);
string separator();

// stdin
Result<opt<string>> readLine();   // null: girdi bitti
Result<string>      readAll();
Result<byte[]>      readBytes();

// stdout ve stderr
Result<void> write(text : string);
Result<void> writeBytes(data : byte[]);

// utf8 ve latin1
byte[]         encode(text : string);
Result<string> decode(data : byte[]);
```

Çok büyük dosya `offset` ve `size` ile parça parça okunur, açık dosya tutamacı yoktur.

Yol uzunluğunu Linux sınırlar: tek ad 255, bütün yol 4096 bayt. Daha uzun yolda `existsFile` `false`, ötekiler hata döner. İçinde sıfır baytı olan yol da reddedilir. Yoksa `foto.sh\0.png` adını C tarafı `foto.sh` diye okur.

### 2. Sistem

```
// os
string      osName();
string      osArch();
string      osHostname();
opt<string> osUser();
long        memoryTotal();       // bayt
long        memoryAvailable();
long        processMemory();     // bu programın kullandığı

// sys
opt<string> env(name : string);
string[]    args();

// terminal
bool isTTY();

// time
long nowMillis();        // duvar saati
long monotonicNanos();   // süre ölçmek için
```

`math` için `abs`, `min`, `max`, `sqrt` hazır. V1'den eksik kalanlar: `pow`, `floor`, `ceil`, `round`, `PI`, `E`.

### 3. Süreç

```
void           exit(code : int);
int            pid();
Result<string> cwd();
Result<void>   chdir(path : string);

Result<ExecResult> exec(program : string, args : string[]);
Result<ExecResult> exec(program : string, args : string[], input : byte[]);
Result<Process>    startProcess(program : string, args : string[]);
Result<channel<int>> signals(numbers : int[]);   // Ctrl+C kanaldan gelir

struct ExecResult { code : int; output : byte[]; errorOutput : byte[]; }
```

Kısa yol çoğu işe yeter:

```
let r : ExecResult = exec("git", ["status"])?;
print(r.output as string);
print(r.code);
```

Uzun yol, çıktı akarken okumak içindir:

```
let p : Process = startProcess("ping", ["-c", "3", "localhost"])?;
for (const part : byte[] in p.output) {
    print(part as string);
}
let code : int = p.wait()?;
```

`p.input.write(data)`, `p.input.close()` ve `p.kill()` de vardır. Büyük girdide `exec(..., input)` kullanılır, yazma ve okumayı aynı anda kendisi yürütür.

`exec` kabuk açmaz, argümanlar olduğu gibi gider. Böylece dosya adındaki boşluk ya da `;` komuta dönüşemez.

### 4. Net

```
// dns
Result<string[]>   resolve(host : string);
Result<string>     reverseLookup(address : string);

// tcp
Result<Connection> tcpConnect(host : string, port : int);
Result<Listener>   tcpListen(address : string, port : int);
Result<Connection> tcpAccept(server : Listener);
Result<byte[]>     tcpRead(c : Connection, max : int);          // boş dizi: karşı taraf kapattı
Result<void>       tcpWrite(c : Connection, data : byte[]);     // hepsini yazar
void               tcpClose(c : Connection);
void               setTimeout(c : Connection, milliseconds : int);
```

`setTimeout` burada bağlantının zaman aşımıdır. Tarayıcıdaki "şu kadar sonra çalıştır" için `spawn` ile `sleep` yeter.

Her bağlantı kendi thread'inde yürür:

```
let server : Listener = tcpListen("0.0.0.0", 8080)?;
while (true) {
    let c : Connection = tcpAccept(server)?;
    spawn handle(c);
}
```

DNS sorgusu sistemin `getaddrinfo` fonksiyonuna gider. O beklettiği için `epoll` yerine havuzda çalışır.

### 5. Rastgele ve crypto

`random` hızlıdır ve şifreleme için kullanılmaz. Şifreleme için `csprngBytes` var.

```
// random
double randomFloat();                      // 0 dahil, 1 hariç
int    randomInt(low : int, high : int);   // iki uç dahil
byte[] randomBytes(count : int);
void   seedRandom(seed : ulong);           // aynı diziyi tekrar üretmek için

// crypto
byte[] sha256(data : byte[]);
byte[] sha512(data : byte[]);
byte[] hmacSha256(key : byte[], data : byte[]);
byte[] hmacSha512(key : byte[], data : byte[]);
byte[] csprngBytes(count : int);
bool   constantTimeEq(a : byte[], b : byte[]);
Result<bool>   ed25519Verify(publicKey : byte[], message : byte[], signature : byte[]);
Result<byte[]> aesGcmEncrypt(key : byte[], data : byte[]);
Result<byte[]> aesGcmDecrypt(key : byte[], data : byte[]);
```

- OpenSSL: K-55 bunu zaten bağlıyor: gömülmez, ilk kullanımda sistemdeki `.so` açılır. Güvenlik yaması dağıtımla gelir, sürüm çıkarmamız gerekmez.
- Gömülenler: SHA ve HMAC gömülürse OpenSSL'siz makinede özet almak hep çalışır.
- `csprngBytes`: doğrudan çekirdeğin `getrandom` çağrısıdır.
- `aesGcmEncrypt`: nonce'u kendisi üretip çıktının başına yazar. Aynı nonce iki kez kullanılırsa AES-GCM kırılır, bunu geliştiriciye bırakmayız.
- Eksik: şifre saklamak için `argon2id` gerekir. SHA-256 bu iş için fazla hızlıdır.

### 6. TLS ve HTTP

```
// tls
Result<Certificate> loadCert(certPath : string, keyPath : string);
Result<Connection>  tlsConnect(host : string, port : int);
Result<Listener>    tlsListen(address : string, port : int, cert : Certificate);

// http
struct HttpHeader   { name : string; value : string; }
struct HttpRequest  { method : string; url : string; headers : HttpHeader[]; body : byte[]; }
struct HttpResponse { status : int; headers : HttpHeader[]; body : byte[]; }

Result<HttpResponse> httpRequest(request : HttpRequest);
Result<HttpResponse> httpGet(url : string);
Result<HttpResponse> httpPost(url : string, body : byte[]);
Result<HttpServer>   httpListen(address : string, port : int);
Result<HttpExchange> httpAccept(server : HttpServer);
Result<void>         httpReply(exchange : HttpExchange, response : HttpResponse);
```

- TLS bağlantısı da `Connection` tipindedir, `tcpRead` ve `tcpWrite` onda da çalışır. HTTP kodu bu sayede tek kez yazılır.
- `tlsConnect` sertifikayı ve alan adını hep denetler.
- `fetch` ile `httpRequest` aynı iştir, tek ad kalır: `httpRequest`.
- İlk sürüm HTTP/1.1'dir. HTTP/2 ve WebSocket sonra.
- 404 hata değildir, `status` alanında gelir.

### 7. Sıkıştırma

```
byte[]         gzipCompress(data : byte[]);
Result<byte[]> gzipDecompress(data : byte[], maxSize : long);
byte[]         zstdCompress(data : byte[], level : int);
Result<byte[]> zstdDecompress(data : byte[], maxSize : long);
```

zlib ve zstd küçüktür, ikiliye gömülür. `maxSize` zorunludur, çünkü birkaç KB'lik kötü niyetli dosya gigabaytlara açılabilir.

### 8. IPC ve paylaşım

Aynı programın içinde IPC gerekmez: `channel`, `mutex` ve `atomic` bu işi görür. Ayrı programlar arasında ilk sürüm için Unix soketi ve dosya kilidi yeter.

```
Result<Connection>   unixConnect(path : string);
Result<Listener>     unixListen(path : string);
Result<void>         sendMessage(c : Connection, data : byte[]);   // başına uzunluk yazar
Result<opt<byte[]>>  receiveMessage(c : Connection);               // null: karşı taraf kapattı
Result<FileLock>     lockFile(path : string);                      // tek kopya çalışsın diye
```

Paylaşımlı bellek sonraya kalsın. Tek kazancı hız, ama iki program aynı baytlara dokunurken biri çökerse kilit kapalı kalır. Gelirse Saqut'ta işaretçi olmadığı için yalnız kopyalayan biçimi olur:

```
Result<SharedMemory> openSharedMemory(name : string, size : long);
byte[]               readShared(m : SharedMemory, offset : long, size : int);
void                 writeShared(m : SharedMemory, offset : long, data : byte[]);
```

### 9. Dinamik kütüphane

```
Result<Library> loadLib(path : string);
Result<Symbol>  sym(library : Library, name : string);
void            unloadLib(library : Library);
```

Bu üçü tek başına yetmez. `sym` bir adres bulur, ama Saqut'ta o adresi çağırmanın yolu yok: işaretçi yok, fonksiyonu değişkende tutmak da 2.7'ye bırakıldı.

Daha kolay yol, içeride kullandığımız yazımı kullanıcıya açmaktır. Derleyici kütüphaneyi kendisi açar, tipi de bilir:

```
double cos(x : double) : cos from "libm.so.6";
```

İmza yanlış yazılırsa program çöker, bunu derleyici göremez. "Kullanıcı FFI eklemesi şimdilik dursun" kararı bu yüzden bu adıma kadar geçerlidir.

Bu adım en sona bırakıldı, yalnız gerçek bir ihtiyaç çıkarsa yapılır. IPC de ondan hemen önce, düşük öncelikli.

### Saqut'ta yazılacaklar

```
// Map<K, V>
set(key, value)   get(key) : opt<V>   has(key)   remove(key)
keys() : K[]      values() : V[]      length     clear()

// Set<T>
add(value)   has(value)   remove(value)   values() : T[]   length   clear()

// Buffer: büyüyen bayt alanı
writeByte   writeInt   writeLong   writeBytes   writeString
readByte    readInt    readLong    readBytes    toBytes

// Stream: dosya, soket ve süreç için ortak arayüz
interface Reader { Result<byte[]> read(max : int); }
interface Writer { Result<void> write(data : byte[]); }

// encoding
string         base64Encode(data : byte[]);
Result<byte[]> base64Decode(text : string);
string         hexEncode(data : byte[]);
Result<byte[]> hexDecode(text : string);
string         urlEncode(text : string);
Result<string> urlDecode(text : string);

// json ve xml
Result<JsonValue> parseJson(text : string);
string            toJson(value : JsonValue);
Result<XmlNode>   parseXml(text : string);
string            toXml(node : XmlNode);
```

Struct arayüz uygulayamadığı için `Reader` ve `Writer`, bağlantıyı saran ince class'larla gelir.

`Map` için dile bir şey eklenmeli. Bugün yalnız `Equatable` ve `Comparable` kısıtları var, anahtarın özetini almak için `Hashable` da gerekir.
