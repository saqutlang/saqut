# Dış C kütüphaneleri: OpenSSL, HTTP ayrıştırıcısı ve sonrakiler

23 Aralık 2026. Tasarım önerisi; karar değildir, kod yazılmadı. Kararların kaynağı `docs/DECISIONS.md`. Denemeler i5-10200H, glibc'si 2.35'ten yeni bir Linux'ta yapıldı; komutlar §10'da.

## Öneri özeti

1. **Bağlama yolu kütüphaneye göre değişir.** Büyük, dağıtımın yamaladığı kütüphane (OpenSSL, ileride nghttp2) gömülmez, ilk kullanımda `dlopen` ile sistemden açılır. Küçük, bellek ayırmayan, sistemde bulunması beklenmeyen ayrıştırıcı (llhttp) kaynaktan derlenip runtime'a gömülür. Pakete `.so` konmaz.
2. **Tek katman:** gövdesiz `.sqt` bildirimi → ince C++ sarmalayıcı → C kütüphanesi. Bugünkü `from "runtime"` düzeni aynen kalır; yeni dil özelliği gerekmez.
3. **OpenSSL:** `libssl.so.4`, yoksa `libssl.so.3`. Aynı kod üç gerçek sürümle (3.0.2, 3.5.10, 4.1.1) çalıştırıldı. OpenSSL sokete dokunmaz: şifreli baytlar bellek tamponundan geçer, soketi runtime okur ve yazar. Bugünkü `epoll` ve ilerideki io_uring için TLS kodu değişmez.
4. **HTTP: llhttp ile başlanmalı, nghttp2 sonra arkasına eklenmeli.** İkisi rakip değildir: llhttp yalnız HTTP/1.x, nghttp2 yalnız HTTP/2 işler. nghttp2'nin kendi kılavuzu HTTP/1 için ayrı bir kütüphane gerektiğini söylüyor. Kullanıcı sürümü görmez; `HttpRequest`, `HttpResponse` ve `HttpExchange` ikisini de saklar.
5. **C nesnesi saQut'a işaretçi olarak çıkmaz.** Kullanıcı içinde sayı olan struct görür (`Connection`); gerçek nesne runtime'ın tablosundadır. Açan kapatır; ikinci kapatma zararsızdır, kapalıyı kullanmak `Result` hatasıdır.
6. **Güvenli varsayılan:** sertifika ve ad denetimi açık, en düşük TLS 1.2.
7. **Önce gerekenler:** `net` modülü ve bekçide zaman aşımı. İkisi de bugün yok; TLS ve HTTP bunlarsız yapılamaz.

## 1. Bağlama yolu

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

**llhttp → (b).** Kod ≈ 42 KB makine kodu + 12 KB API (x86-64'te SSE4.2'li ikinci kopyayla +42 KB), bağımlılığı ve kendi bellek ayırması yok, lisansı MIT. Debian 12 ve 13'ün kaynak paketleri arasında `llhttp` adı bulunmadı, yani `dlopen` güvenilir olmaz. Bedeli: açık çıkarsa saQut sürümü çıkarmak ve kullanıcının programını yeniden derlemesi gerekir. AOT'ta gövdeler `libsaqutrt.a` içindedir; bağlayıcı arşivden yalnız başvurulan parçaları alır.

**Karar ölçütü (sonraki kütüphaneler için):** ağdan gelen veriyi işleyen, sık güvenlik yaması alan ve dağıtımlarda yaygın olan → `dlopen`. Küçük, bağımlılıksız ve yaygın kurulu olmayan → göm. Kısa ve hız istemeyen → saQut'ta yaz.

### OpenSSL sürümleri

| Dağıtım | OpenSSL | nghttp2 |
|---|---|---|
| Ubuntu 22.04 (en düşük glibc) | 3.0.2 | 1.43 |
| Ubuntu 24.04 | 3.0.13 | 1.59 |
| Ubuntu 26.04 | 3.5.5 | 1.68 |
| Debian 12 / 13 | 3.0.20 / 3.5.9 | 1.52 / 1.64 |
| Fedora 44 / rawhide | 3.5.10 / 4.0.4 | 1.68 / 1.71 |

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

## 2. HTTP: llhttp mi, nghttp2 mi

Kullanıcının aklındaki nghttp2'ydi ve dile uyanın seçilmesini istedi.

| | llhttp 9.5.0 | nghttp2 1.71 | http-parser | picohttpparser |
|---|---|---|---|---|
| İş | HTTP/1.x ayrıştırma | HTTP/2 çerçeveleri, HPACK, akışlar | HTTP/1.x | HTTP/1.x |
| Durum | etkin (3 Aralık 2026) | etkin | arşivlendi, llhttp'yi öneriyor | etkin |
| Lisans | MIT | MIT | MIT | incelenmedi |
| Yanıt üretir mi | hayır | evet | hayır | hayır |

**Doğrulandı: rakip değiller.** nghttp2 README'si kütüphaneyi "The framing layer of HTTP/2 is implemented as a reusable C library" diye tanımlıyor; [kılavuzu](https://nghttp2.org/documentation/programmers-guide.html) HTTP/1 sunmadığını, uygulamanın kendi HTTP/1 yığınına ihtiyaç duyacağını ve kütüphanenin G/Ç yapmadığını söylüyor. Denendi: nghttp2'ye HTTP/1.1 isteği verilince `Received bad client magic byte string` hatası, llhttp'ye HTTP/2 başlangıcı verilince `HPE_PAUSED_H2_UPGRADE` geldi. Yani llhttp HTTP/2'yi tanıyıp duruyor, ayrıştırmıyor.

**Neden llhttp ile başlanır:**

- Yalnız nghttp2 ile yazılan sunucu HTTP/1.1 istemcisine cevap veremez. HTTP/2 desteği eklenirken HTTP/1.1 yine gerekir; tersi doğru değil.
- Şifresiz `http://` HTTP/1.1'dir. Şifresiz HTTP/2'ye yükseltme yolu [RFC 9113 §3.1](https://www.rfc-editor.org/rfc/rfc9113.html)'de kullanımdan kaldırıldı.
- llhttp bir kod parçasıdır: bayt ver, sonuç al. nghttp2 ise bağlantı boyunca yaşayan durum ve birbirine karışmış akışlar demektir. Küçük olan önce oturmalı.

**nghttp2 geldiğinde:** `dlopen("libnghttp2.so.14")`. Yayımlanmış açıklarının çoğu hizmet engellemedir (ör. CVE-2023-44487, CVE-2024-28182, CVE-2026-27135); yamayı dağıtımdan almak değerlidir. Kütüphane yoksa HTTP/2 teklif edilmez, bağlantı HTTP/1.1 ile kurulur, kullanıcı hata görmez. En düşük sürüm 1.43 olduğundan `nghttp2_session_mem_recv`/`mem_send` kullanılır; `…2` adlıları 1.60'ta geldi (1.43 ve 1.59 başlıklarında yok).

### Sürümü saklayan arayüz

Birim **bağlantı değil, istek-yanıt çiftidir** (`HttpExchange`). HTTP/1.1'de bir bağlantıda çiftler sırayla, HTTP/2'de aynı anda gelir; `server.accept()` ikisinde de çift verir. HTTP/2'nin şimdiden koyduğu kurallar:

| HTTP/2'nin isteği | Şimdiki arayüze etkisi |
|---|---|
| Alan adları küçük harf (§8.2) | Başlık adları her sürümde küçük harfe çevrilir; `headerValue(headers, "content-type")` hep aynı çalışır |
| `:authority` | `host` başlığı olarak sunulur |
| `Connection`, `Transfer-Encoding` gibi alanlar yasak (§8.2.2) | Bunları kullanıcı yazamaz (`Result` hatası); kütüphane yönetir |
| Durum metni ("OK") yok | `HttpResponse`'ta alan olmaz, yalnız `status` |
| ALPN: `h2` TLS el sıkışmasında seçilir (§3.2) | `TlsOptions.protocols` ve seçileni soran std içi fonksiyon ilk TLS sürümünde bulunur. Sonradan eklemek TLS arayüzünü değiştirirdi |
| Akış denetimi: pencere 65.535 bayt, yalnız DATA (§5.2.1, §6.9) | Gövde **çekilerek** okunur, geri çağrıyla itilmez |

Akış denetimi için ilk sürümde gövde `byte[]`'tır ve bir üst sınırı vardır. Büyük gövde istenince `exchange.read(max)` eklenir: HTTP/1.1'de soketi okumamak, HTTP/2'de pencereyi açmamak (`nghttp2_session_consume`) aynı davranışı verir. "Gövde parçası geldi" geri çağrısı şimdi eklenirse bu kapı kapanır.

HTTP/2'de bir oturumu aynı anda tek thread kullanabilir (nghttp2 kılavuzu). Bağlantı başına bir green thread oturumu sürer; `reply` yanıtı ona bırakır. `HttpExchange` yalnız sayı taşıdığından başka thread'e gönderilebilir.

`https://` istemcisi ve sunucusu `h2, http/1.1` teklif eder. Denemede `www.debian.org` ve `nghttp2.org` `h2`, badssl siteleri `http/1.1` seçti. HTTP/3 kapsam dışıdır (QUIC ve UDP ister).

### Ayrıştırıcının sınırları

llhttp'nin **boyut sınırı yoktur:** 50 MiB'lik tek başlığı hatasız yuttu. Sınırı biz koyarız: başlıkların toplamı 64 KiB, gövde 16 MiB (ikisi de öneri; `config.h`). llhttp `Host` eksikliğine de karışmaz; HTTP/1.1'de `Host` zorunluluğunu biz denetleriz. İstek satırında `2.0`'ı kabul ettiği için ana sürüm 1 değilse reddederiz. `lenient` bayrakları hiç açılmaz; README'si çoğu için istek kaçırma (request smuggling) uyarısı veriyor.

Varsayılan kipte reddettikleri (denendi): `Content-Length` + `Transfer-Encoding` birlikte, iki `Content-Length`, taşan `Content-Length`, ad ile `:` arasında boşluk, yalnız LF, denetim karakteri, bilinmeyen metot.

llhttp durumu 96 baytlık düz bir struct'tır, içinde fonksiyon işaretçisi vardır. Bu yüzden saQut'a `byte[]` olarak verilmez: bozulmuş baytlar keyfî adrese atlatabilirdi. Durum tablodaki bağlantı nesnesinde kalır.

## 3. Katman ve yeni kütüphane reçetesi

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

## 4. Bellek ve sahiplik

- **Tablo:** `id → {SSL*, soket, kilit, tamponlar}`. `process` modülü bugün aynı düzeni kullanıyor. Numara artar ve yeniden kullanılmaz; taslaktaki "sıra numarası" böylece ayrı alan olmadan sağlanır.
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

## 5. Green thread'ler

**Yığın.** Green thread yığını 256 KiB. Boyanmış yığınla ölçülen en derin kullanım:

| İş | 3.0.2 | 3.5.10 | 4.1.1 |
|---|---|---|---|
| İstemci el sıkışması | 8.200 | 10.792 | 10.936 |
| Sunucu el sıkışması | 8.200 | 8.200 | **16.104** |
| 8 KiB yazma | 5.768 | 6.152 | 7.048 |
| CA deposunu okuma | 816 (depo bulunamadı) | 6.144 | 6.144 |

P-256, RSA-4096 ve ML-DSA-65 sertifikaları 3.5 ve 4.1'de aynı sonucu verdi. nghttp2'de iki istekli tur 2.392 bayt. OpenSSL green thread'in kendi yığınında çalışabilir; ayrı yığın gerekmez.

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

**Geri çağrı ve panic.** C'den saQut kodu hiç çağrılmaz. llhttp, nghttp2 ve ALPN geri çağrıları C++'tadır; yalnız C++ belleğine yazar, saQut nesnesi ayırmaz, istisna sızdırmaz. saQut sonuçları C dönünce kurulur. Böylece hiçbir panic C çerçevesinden geçmez.

**Süreç sonu.** OpenSSL 3.x çıkışta temizlik için `atexit` kaydeder; başka işçi o anda OpenSSL içindeyse tehlikelidir. `OPENSSL_INIT_NO_ATEXIT` ile başlatılır (4.0 bu kaydı zaten kaldırdı).

## 6. Hatalar ve güvenli varsayılanlar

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

## 7. saQut arayüzü

**Nasıl denendi:** `net`, `tls`, `crypto`, `encoding`, `http` bugün yok. Sahte gövdeli dosyalarla değiştirildiler. Struct üyesi (`c.read(…)`) yalnız std içinde tanımlanabildiği için denemede `c.read(x)` → `m_read(c, x)` çevirisi yapıldı; üye yazımının kendisi bugün `process`'te (`p.wait()`) çalışıyor. Bu çeviriyle bütün örnekler `saqut check`'ten geçti ve çalıştı. Kanıtlanan sözdizimi ve tiplerdir, gerçek TLS/HTTP davranışı değil.

### Özet, HMAC, rastgele bayt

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

### TLS istemcisi

```saqut
import { tlsConnect } from "tls";
import { Connection } from "net";

Result<string> firstBytes(host : string) {
    let c : Connection = tlsConnect(host, 443)?;
    c.write(("HEAD / HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n") as byte[]) catch e {
        c.close();
        return Error(e.message);
    };
    let part : byte[] = c.read(4096) catch e {
        c.close();
        return Error(e.message);
    };
    c.close();
    return part as string;
}
```

`c.write(…)?` daha kısadır ama hata yolunda `close`'u atlar. Elle kapatmanın bedeli budur.

```saqut
let options : TlsOptions = {authorityPath = "company-ca.pem"};
let c : Connection = tlsConnect("intranet.example", 443, options)?;
```

`TlsOptions`'ın bütün alanları `opt`'tur, yalnız gereken yazılır. Fonksiyon aşırı yüklü olduğunda struct sabiti çağrının içine yazılamıyor (tipi bilinmiyor), önce değişkene konur.

### TLS sunucusu

```saqut
void echo(c : Connection) {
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

Result<void> serve() {
    let certificate : Certificate = loadCertificate("chain.pem", "key.pem")?;
    let server : Listener = tlsListen("0.0.0.0", 8443, certificate)?;
    while (true) {
        let c : Connection = server.accept()?;
        spawn echo(copy c);
    }
    return;
}
```

`accept` yalnız TCP bağlantısını alır; el sıkışma ilk `read`/`write`'ta, bağlantının kendi thread'inde yapılır. Yoksa el sıkışmayı ağırdan alan tek istemci bütün sunucuyu durdururdu.

`copy c` bugün zorunlu: `?` ile açılan çağrı sonucu ödünç sayılıyor ve `spawn echo(c)` `SendNotOwned` veriyor (§9).

### HTTP

```saqut
void show(text : string) {
    let request : HttpRequest = parseRequest(text as byte[]) catch e {
        print(e.message);
        return;
    };
    print(request.method + " " + request.url);
    print(headerValue(request.headers, "host") ?? "no host");
}

int main() {
    show("GET /a?x=1 HTTP/1.1\r\nHost: example.com\r\n\r\n");
    show("GRT / HTTP/1.1\r\n\r\n");   // parseRequest: Invalid method encountered (byte 1)
    show("GET / HTTP/1.1\r\nHo");     // parseRequest: the request is not complete
    return 0;
}
```

`parseRequest` eldeki baytlar içindir (test, kayıt dosyası). Sunucu yazan onu çağırmaz:

```saqut
void answer(exchange : HttpExchange) {
    let response : HttpResponse = {
        status = 200,
        headers = [{name = "content-type", value = "text/plain"}],
        body = ("hello from " + exchange.request.url) as byte[]
    };
    exchange.reply(response) catch e {
        print(e.message);
    };
}

Result<void> run() {
    let page : HttpResponse = httpGet("https://example.com/")?;
    print(page.status);

    let certificate : Certificate = loadCertificate("chain.pem", "key.pem")?;
    let server : HttpServer = httpListen("0.0.0.0", 8443, certificate)?;
    while (true) {
        let exchange : HttpExchange = server.accept()?;
        spawn answer(copy exchange);
    }
    return;
}
```

Bu kodda HTTP sürümü hiç geçmez; HTTP/2 eklenince aynen kalır. Sertifikasız `httpListen(address, port)` şifresiz HTTP/1.1'dir. Bozuk istekte kütüphane 400 yanıtı verip bağlantıyı kapatır; `accept` tek istemcinin hatasıyla başarısız olmaz.

## 8. Kullanıcının kendi C kütüphanesi

Kapı açık: `from`'dan sonraki ad bugün yalnız `"runtime"`, ileride `from "libm.so.6"` olabilir. Açılırsa imzayı kimse denetleyemez, yanlış imza süreci çökertir. Kapıyı kapatmamak için şimdi:

- `from "openssl"` gibi özel adlar uydurulmaz; std hep `"runtime"` der.
- Tutamacın içindeki sayının işaretçi olduğu söylenmez, adres hiç verilmez.
- `byte[]` ve `string`'in bellekteki düzeni belgelenmez, söz verilmez.
- C'den saQut çağırma sözü verilmez.
- `NativeLibrary` OpenSSL'e özel yazılmaz.

Kullanıcı kütüphanesinin ne kadar yığın isteyeceği bilinmez; o çağrılar büyük yığınlı bir OS thread'inde koşmalıdır.

## 9. Mevcut kararlar ve kodla çelişenler

1. **Tutamaç:** K-38 "opak tutamaç, bırakma fonksiyonu" der, K-139 "sayı taşıyan struct, kendiliğinden kapanma yok". Yeni olan K-139'u izledim; K-38 güncellenmeli.
2. **io_uring** kararlarda ve devir notunda var, kodda yok.
3. **`call_foreign`** K-35'te var, `src/` içinde geçmiyor; bugünkü gövdeler çalışma zamanı fonksiyonu gibi çağrılıyor. Bu tasarım için yeterli.
4. **`--bundle`** K-55'te var, uygulanmamış. Önermiyorum (1c).
5. **`spawn handle(c)`:** taslaktaki `net` örneği bugün derlenmez. K-120/24b çağrı sonucunun sahipli olduğunu söylüyor, derleyici ise `f()?` ve `f() catch …` sonucunu ödünç sayıyor. Hata mı bilinçli mi, bakılmalı; düzelirse örneklerdeki `copy` kalkar.
6. **`tlsConnect` hep denetler** (taslak) ile kapatma seçeneği: Soru 4.
7. **Adlar:** taslak `tcpRead(c, max)`, `process` ise `p.wait()` biçiminde: Soru 3.

## 10. Test ve denetim

| Durum | Nasıl |
|---|---|
| Kütüphane yok | test için aday adları değiştiren derleme bayrağı; beklenen `Result` metni |
| 3.0, 3.5, 4.x | Ubuntu 22.04 işi 3.0'ı kapsar; ötekiler dağıtım paketinden açılıp `LD_LIBRARY_PATH` ile (3.0.2 burada böyle denendi) |
| Yanlış sertifika | testte üretilen CA; süresi dolmuş, yanlış ad, kendinden imzalı, eksik zincir. CI internete çıkmaz |
| Kesilen bağlantı | el sıkışmanın her adımından sonra soketi kapatan karşı uç |
| Parçalı veri | bütün HTTP örnekleri tek tek baytla ve her noktadan bölünerek; sonuç aynı olmalı |
| Sızıntı | döngüde aç/kapat, tablo sayısı 0; CI'daki ASan |
| Thread | iki thread aynı bağlantıda oku/yaz; beklerken kapat; işçi sayısından çok bağlantı |
| Yığın | sınırdaki yığınla el sıkışma: panic C'den önce gelmeli |
| HTTP uyumu | llhttp'nin kendi test girdileri, sonra `h2spec` |

Denemelerin özü: `gcc crypto.c && ./crypto 3 && ./crypto 4` (36 sembol `dlsym` ile, 1 MiB boyanmış yığın, bellek BIO'su üzerinden iki uç); `LD_LIBRARY_PATH=<açılmış libssl3_3.0.2 paketi> ./crypto 3`; `./tls 4 expired.badssl.com`; llhttp 9.5.0 kaynağı `gcc -O2`; `saqut run sha.sqt` (64 MiB, 3 koşu). Programlar geçiciydi, repoya eklenmedi. Hızlar başka işlerin de koştuğu makinede ölçüldü, kabaca okunmalı.

**Doğrulanmadı:** soğuk önbellekte açılış süresi; FIPS kipi ve üçüncü taraf OpenSSL sağlayıcılarının yığın kullanımı; istemci sertifikası; gerçek green thread içinde el sıkışma (ölçüm ayrı bir C yığınındaydı); sarmalayıcının TLS 1.1 sunucusunu reddi (yalnız `openssl s_client -min_protocol TLSv1.2` ile denendi: `unsupported protocol`).

## 11. Yapılmaması gerekenler

- **OpenSSL'i gömmek:** yama almaz, CA deposunu bulamaz.
- **`.so`'yu pakete koymak:** tek dosyalık programı bozar, yamayı bize yükler.
- **TLS'i ya da AES'i saQut'ta yazmak:** yan kanal ve doğruluk riski.
- **HTTP/1.1 ayrıştırıcısını saQut'ta yazmak:** olabilir ama istek kaçırma hataları ince; hazır ve sınanmış olan 50 KB.
- **Yalnız nghttp2 ile başlamak:** HTTP/1.1 istemcilerine cevap veremez.
- **`SSL_set_fd`**, `dlclose`, `lenient` bayrakları, C'den saQut'a geri çağrı.
- **Bilinmeyen OpenSSL ana sürümünü sessizce açmak:** Soru 5.
- **`HttpRequest`'e sürüm alanı koymak:** kullanıcıyı sürüm düşünmeye iter.

## KULLANICIYA SORULAR

1. **İlk HTTP sürümünde yalnız HTTP/1.1 olsun mu?** Önerim evet: llhttp ile başlanır, HTTP/2 (nghttp2) sonra gelir ve yazılmış programlar değişmez. Bedeli: o zamana kadar çok sayıda küçük istekte HTTP/2'nin hız kazancı yok.
2. **`sha256` OpenSSL olmadan da çalışsın mı?** Önerim evet: saQut'ta yazılır, her makinede çalışır, hata döndürmez. Bedeli: bugün OpenSSL'in yaklaşık üçte biri hızında. Öteki yol hızlıdır ama her özet `Result` döndürür ve OpenSSL'siz makinede başarısız olur.
3. **`c.read(4096)` mi, `tcpRead(c, 4096)` mi?** Önerim `c.read`: süreçlerdeki `p.wait()` ile aynı biçim, TLS bağlantısında "tcp" yazmak da yanıltmaz. Bedeli: taslaktaki adlar değişir.
4. **Sertifika denetimi kapatılabilsin mi?** Önerim evet, yalnız `allowInvalidCertificate = true` yazarak. Bedeli: biri onu gerçek programda unutabilir. Hiç koymazsak kendi makinesinde deneyen herkes sertifika dosyası göstermek zorunda kalır.
5. **İleride OpenSSL 5 çıkınca eski programlar ne yapsın?** Önerim: yalnız denediğimiz sürümleri açsın, başkasında açık hata versin. Bedeli: yalnız OpenSSL 5 bulunan makinede program, yeni saQut ile yeniden derlenene kadar TLS kuramaz. Öteki yol şansını dener ve yanlış çalışabilir.
6. **Kapatılmayı unutulan bağlantı bildirilsin mi?** Elle kapatma kararı kalıyor. Önerim: `--debug` ile program biterken "2 connections were not closed" yazılsın. Bedeli: küçük bir ek iş. İşlerken panic veren thread'in bağlantısı da açık kalır; ilk sürümde zaman aşımı kapatır.
