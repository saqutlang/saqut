# 2.0'ın standart kütüphanesi

24 Aralık 2026. Kapsam ve sıra kullanıcının kararıdır (DECISIONS.md K-155); imzalar mimarındır, uygularken küçük düzeltme yapılabilir, sapma raporda yazılır. `alpha1-cli-ffi-taslagi.md`'nin "not" diye bırakılan kısımlarının yerine geçer.

**Ölçü:** her modül için "bununla hangi uygulama yazılır, o uygulama hangi fonksiyonda tıkanır" diye sorulur. Kullanıcının saQut'la yazamayacağı şey (işletim sistemi, donanım) önce gelir.

**Ortak kurallar:** veri panic vermez, `Result` ve `?` (K-149); bir modül tek dosya; her `export`'un üstünde kısa İngilizce açıklama; bekleyen iş green thread'i uyutur, işçiyi tutmaz; tutamaç numara taşıyan düz struct'tır ve açan kapatır (K-139). Bugünkü adlar değişmez.

## Dalga 1: kullanıcının yazamadıkları

### `fs` ve `path` (editör, log izleyen araç, yedekleme, derleme aracı, veritabanı dosyası)
```
struct File                                   // numara; close(self) ile kapanır
openRead(path) : Result<File>
openWrite(path) : Result<File>                // yoksa yaratır, varsa boşaltır
openAppend(path) : Result<File>
openUpdate(path) : Result<File>               // oku ve yaz, boşaltmaz
read(self : File, max : int) : Result<byte[]> // boş: dosya bitti (net ve stdin ile aynı)
readLine(self : File) : Result<opt<string>>   // null: dosya bitti (stdin ile aynı)
write(self : File, data : byte[]) : Result<void>
seek(self : File, position : long) : Result<void>
position(self : File) : Result<long>
truncate(self : File, size : long) : Result<void>
sync(self : File) : Result<void>              // diske gerçekten yaz
lock(self : File) : Result<void>              // başka program tutuyorsa bekler (uyuyarak)
tryLock(self : File) : Result<bool>
unlock(self : File) : Result<void>
close(self : File) : void

struct FileInfo { size : long, modified : long, mode : int, owner : int, group : int, kind : ... }
fileInfo(path) : Result<FileInfo>             // bağın hedefi
linkInfo(path) : Result<FileInfo>             // bağın kendisi
setPermissions(path, mode : int) : Result<void>
isExecutable(path) : bool
setModifiedTime(path, milliseconds : long) : Result<void>
symlink(target, path) : Result<void>          readLink(path) : Result<string>
hardLink(target, path) : Result<void>         realPath(path) : Result<string>
mkdirAll(path) : Result<void>                 // ara klasörlerle; varsa hata değil
copyDirectory(from_, to) : Result<void>
createTempFile(prefix) : Result<string>       createTempDirectory(prefix) : Result<string>
writeFileAtomic(path, data) : Result<void>    // yarım dosya kalmaz: geçici dosya + ad değiştirme
diskSpace(path) : Result<DiskSpace>           // total, available
watch(path) : Result<channel<FileChange>>     // path, kind: created, changed, removed, renamed
glob(pattern) : Result<string[]>              // saQut; *, ?, [..], **

path: relative(from_, to), stem(path), withExtension(path, extension), split(path) : string[]
```

### `os`, `sys`, `process`, `terminal` (kabuk, görev koşucu, sistem izleyici, servis)
```
os:       homeDirectory() : opt<string>  tempDirectory() : string  uptime() : long  // ms
          osVersion() : string  kernelVersion() : string  loadAverage() : double[]
          userId() : int  groupId() : int  cpuModel() : opt<string>
sys:      allEnv() : EnvEntry[] (name, value)  setEnv(name, value) : Result<void>  removeEnv(name) : Result<void>
          executablePath() : Result<string>
process:  struct ProcessOptions { directory : opt<string>, environment : opt<EnvEntry[]>, timeout : opt<int>, ... }
          exec(program, args, options)  startProcess(program, args, options)
          pid(self : Process) : int  isRunning(self : Process) : bool  signal(self : Process, number : int)
          sendSignal(pid : int, number : int) : Result<void>  parentPid() : int
          findProgram(name) : opt<string>     // PATH'te arar
          const SIGINT, SIGTERM, SIGHUP, SIGUSR1, SIGUSR2, SIGWINCH, SIGCHLD, SIGQUIT, SIGPIPE
terminal: read, setRaw, size (K-153, yapılıyor)
          isTTY(stream : int) ya da isInputTTY(), isErrorTTY()
```
`setEnv` çocuk süreçlere de geçer. Zaman aşımında süreç öldürülür, hata bunu söyler.

### `math` (oyun, grafik, istatistik, sinyal)
```
sin cos tan asin acos atan atan2 sinh cosh tanh  exp log log2 log10 log1p expm1  cbrt hypot
trunc sign fract  mod(a, b)  clamp (int, long, double, decimal)  toRadians toDegrees  lerp
isNaN isInfinite isFinite  const INFINITY NAN  INT_MIN INT_MAX LONG_MIN LONG_MAX DOUBLE_MAX DOUBLE_EPSILON
gcd lcm  countOnes leadingZeros trailingZeros rotateLeft rotateRight (uint, ulong)
bitsOf(double) : ulong  fromBits(ulong) : double
```

### `random`
Kriptolojik olmayan saQut'la (xoshiro256**), kriptolojik olan çekirdeğin `getrandom`'u.
```
randomInt(low, high) : int      // iki uç dahil, yansız
randomLong(low, high) : long    randomDouble() : double   // 0 dahil, 1 hariç
randomBool() : bool             randomBytes(count) : byte[]
shuffle<T>(items : T[]) : void  pick<T>(items : T[]) : opt<T>
class Random { new Random(seed : ulong), aynı metotlar }  // aynı tohum, aynı dizi
secureBytes(count) : Result<byte[]>   secureInt(low, high) : Result<int>   uuid() : Result<string>  // v4
```
Açıklaması "parola, anahtar ve jeton için yalnız `secure…`" der.

## Dalga 2: saQut'la yazılanlar, her programın istediği

### `string` ve `array`
```
string: toUpper toLower (Unicode), toUpper("tr") toLower("tr")   repeat padStart padEnd
        lastIndexOf  indexOf(part, from)  trimStart trimEnd  lines  words  removePrefix removeSuffix
        equalsIgnoreCase  countOf(part)  replaceFirst  isDigit isLetter isSpace (tek harf)
        codePoint(self) : uint   fromCodePoint(uint) : string   compare(other) : int
array:  sort(compare : int(T, T))   flatMap   distinct   lastIndexOf  findLast
        take skip  chunk(size)  partition  groupBy (Map gelince)  zip  sum min max (sayılar)
        minBy maxBy  swap  binarySearch  equals  range(from, to) : int[]
```
Sıralama kararlı (eşitler yerini korur).

### `encoding` ve `hash`
```
encoding: base64Encode base64Decode base64UrlEncode base64UrlDecode hexEncode hexDecode
          urlEncode urlDecode   htmlEscape htmlUnescape
hash:     crc32(data) : uint   fnv1a(data) : ulong
          md5 sha1 sha256 sha512 (data) : byte[]   hmacSha256 hmacSha512 (key, data) : byte[]
          struct Sha256: parça parça besleme   constantTimeEquals(a, b) : bool
```
`md5` ve `sha1`'in açıklaması "eski biçimler için, güvenlik için değil" der. Resmî örnek değerlerle sınanır.

### `buffer` (ikili biçim, ağ iletisi, dosya biçimi)
Büyüyen bayt alanı ve okuyucu: `writeByte writeInt writeLong writeDouble writeBytes writeString toBytes`; `readByte readInt readLong readDouble readBytes readString remaining`, küçük ve büyük uç. Okuma `Result`.

### `serialize` (önbellek, geçici saklama, süreçler arası veri): ayrıntı aşağıda

### `regex` (metin arama, denetim, dönüştürme)
```
compileRegex(pattern) : Result<Regex>     compileRegex(pattern, flags : string)   // "i", "m", "s"
matches(self, text) : bool   find(self, text) : opt<Match>   findAll(self, text) : Match[]
replace(self, text, replacement) : string  // $1, $name    split(self, text) : string[]
struct Match { text, start, end, groups }   group(self, name) : opt<string>
```
Süresi metnin uzunluğuyla doğru orantılı kalır (Thompson/Pike): kötü bir desen programı kilitleyemez. Bu yüzden geri başvuru (`\1`) ve bakış (`(?=`) yok, yazılırsa açık hata.

### `Map<K, V>` ve `Set<T>`: PLAN.md'deki tasarım
`Hashable` kısıtı derleyicide. 2.0'a giriyor ve öncelikli (K-158).

## Dalga 3: uygulama yazmayı kolaylaştıranlar
```
time:   struct DateTime (year month day hour minute second millisecond weekday offset)
        now() utcNow() fromMillis(long) toMillis(self)  addDays addMonths …  difference
        format(self, pattern)  parseDateTime(text, pattern)  ISO 8601 iki yön  yerel saat dilimi (C)
args:   seçenek, bayrak, alt komut, yardım metni üretimi
log:    düzey, zaman, dosyaya yazma, renk (terminalse)
ini / env dosyası / url: parseIni parseEnvFile parseUrl parseQuery buildQuery
toml:   parseToml
```

## HTTP ve ağ: Node'un `http` düzeyi (K-158)

Bugün var: sunucu, `accept`/`reply`, bağlantıyı açık tutma, sınırlar ve süreler, `matchPath`, dosya yanıtı. Yazılacaklar, sırayla:
1. **İstemci:** `httpGet(url)`, `httpRequest(HttpClientRequest)`: yöntem, başlık, gövde, zaman aşımı, yönlendirme sınırı, bağlantıyı yeniden kullanma. Yanıt gövdesi sınırlı bellekte ya da akarak.
2. **Akan yanıt:** `exchange.start(status, headers) : Result<HttpBody>`, `body.write(bytes)`, `body.close()`; uzunluk bilinmiyorsa parçalı (chunked). Sunucudan olay (SSE) bununla yazılır.
3. **Akan istek gövdesi:** büyük yükleme belleğe alınmadan `read(max)` ile okunur; sınır sunucuya verilir.
4. **Dosya yanıtı:** belleğe almadan gönderme, `Range` (206), `ETag`/`Last-Modified` (304), MIME tablosu.
5. **Ayarlar:** gövde, başlık, süre ve bağlantı sınırları `httpListen(address, port, options)` ile.
6. **Yardımcılar:** sorgu ve form gövdesi okuma (URL modülüyle), çerez okuma ve yazma, `multipart/form-data`, istemcinin adresi.
7. **Yükseltme:** bağlantıyı devralma (`Upgrade`); üstüne WebSocket yazılabilir.
8. **`net`:** uzak ve yerel adres, ad çözme (`lookup`), Unix soketi, UDP.

Biçim: `server.accept()`, `exchange.reply(...)` gibi noktayla çağrılan fonksiyonlar; veri düz struct'ta kalır, çünkü thread'e gönderilir.

## 2.0'dan sonra
TLS ve HTTPS (K-158: şimdilik nginx gibi bir ön sunucu); sıkıştırma (gzip, zstd: gömülecek C kütüphanesi ister); YAML; imza ve şifreleme (OpenSSL ile); paylaşımlı bellek; dinamik kütüphane.

## `serialize`

**İstenen (kullanıcı):** ikili, JSON'dan küçük ve hızlı; önbellek ve geçici saklama için. Yalnız struct ve veri, class yok. Sürümler arası uyum sözü yok. Okurken tip verilir, sonuç `Result`.
```
import { serialize, deserialize } from "serialize";
let data : byte[] = serialize(node);
let back : Node = deserialize<Node>(data)?;
```
- **Yazım:** `ad<Tip>(...)` genel olarak açılır: generic fonksiyona tip açıkça verilebilir. Zincir karşılaştırma yasak olduğu için bugün hiçbir programda anlamı yok.
- **Tipler:** sayılar, `bool`, `string`, `decimal`, enum, struct, dizi, `opt`. Class, kanal, kilit, atomik, lambda, tutamaç içeren tip derleme hatası; hata hangi alanın neden olmadığını söyler.
- **Yol:** runtime'da tip tablosu (`TypeDesc`/`FieldDesc`) üzerinde gezinti, `transfer.cpp`'deki derin kopya gibi özyinelemesiz. Sayı dizileri tek parça kopyalanır.
- **Biçim:** `sQs1` + tipin 64 bit özeti (alan adları, sırası, tipleri; iç içe) + veri. Uç küçük. Paylaşılan nesne bir kez yazılır, döngü korunur.
- **Bozuk ya da kötü niyetli bayt** panic vermez, sınırsız bellek ayırmaz (uzunluk kalan bayta göre denetlenir), geçersiz enum/`bool`/özet hata döner. Rastgele bozma testi zorunlu.
- **Ölçüm:** aynı veriyle JSON'a karşı süre ve boyut (`bench/serialize_tree.sqt`).
