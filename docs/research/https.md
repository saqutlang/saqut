# HTTPS (istemci) — tasarım (K-188)

## TLS nereye girer?

İstemci soketi C++ runtime'da okuyordu (`http_client.cpp`). Üç seçenek:

| Ölçüt | (a) saQut'ta TLS + bellek BIO'su | (b) TLS ayrı thread'de, yerel soket çifti | (c) runtime'da taşıma arayüzü |
|---|---|---|---|
| `extern` ile bağlı kalmak | evet | evet | hayır: ya C++'tan OpenSSL ya da C++'tan saQut'a geri çağrı |
| Green thread bloklamamak | evet: soketi `net` okur | evet | evet |
| Hata kuyruğu (K-171) | çağrının hemen ardından okunur | aynı | aynı |
| Kesilen veride hata | istemci doğrudan döndürür | soket çifti yalnız "bitti" taşır; ikinci kanal gerekir | döndürür |
| Ömür | istek biter, oturum biter | boşta bağlantı başına yaşayan thread; program sonunu bekletir | — |
| Düz HTTP'ye bedel | yok | yok | her okumada sanal çağrı |

**Seçilen: (a).** `std/http.sqt` el sıkışmayı yapar, soketi `net` ile okur ve yazar; OpenSSL yalnız bellek
BIO'larını görür. Çözülen baytlar runtime'daki aynı llhttp ayrıştırıcısına verilir (`httpClientBegin`,
`Feed`, `Take`): boy sınırları ve çerçeveleme kuralları iki yolda aynı koddur. Düz `http://` yolu değişmez.

## Kurallar ve yeri

- Zincir ve ad hep denetlenir (`SSL_VERIFY_PEER`); kapatma yolu yoktur. IP adresli URL'de IP denetlenir;
  "IP mi" sorusunu kütüphane kendisi sorar, çünkü OpenSSL `10.0.0.1.example.com` yazısını da adres sayar.
  Ada SNI gönderilir, kısmi joker (`w*.`) kabul edilmez. En az TLS 1.2, yeniden anlaşma kapalı.
- Kökler: `SSL_CERT_FILE` / `SSL_CERT_DIR` (biri varsa yalnız onlar), yoksa dağıtımların bilinen
  dosyaları. `HttpFetch.certificates` ek PEM dosyasıdır.
- `close_notify`'sız biten akış hatadır; gövde `Content-Length` ya da chunked ile bittiyse okuma zaten
  durmuştur.
- `https` → `http` yönlendirmesi hatadır. Şema, ad ya da port değişince gizli başlıklar düşer.
- **Bağlantı yeniden kullanılmaz:** her istek kendi bağlantısı ve el sıkışmasıdır (`Connection: close`).
  Doğrulaması farklı bağlantı bu yüzden paylaşılamaz. Güven deposu (`SSL_CTX`) bir kez kurulup bütün
  thread'lerce kullanılır; ek sertifikalı istek kendininkini kurar.
- Süre sınırı runtime zamanlayıcısıdır: el sıkışmayı da kapsar, `read`'de her çağrıya ayrıdır.
- Yarıda `close`: okuyan thread varken oturumu o bırakır (runtime'daki "meşgul" işareti).

## Kitaplık

`extern optional "libssl.so.3", "libssl.so.4"`: ilk `https://` isteğinde yüklenir, yoksa `Result` hatası.
`libcrypto` işlevleri de `libssl` üzerinden aranır; böylece ikisi aynı kurulumdan gelir (paketteki
`libssl`'in RUNPATH'i `$ORIGIN`'dir). İstemciye hiç ulaşmayan programda (yalnız sunucu) blok programa
girmez: yükleme kodu yok, `build` satırı yok, `main` ana thread'e bağlanmaz.

## HTTPS sunucusu (yazılmadı; öneri)

```
let options : HttpServerOptions = {certificate = "site.pem", key = "site.key"};
let server : HttpServer = httpListen("0.0.0.0", 443, options)?;
```

İki alan yeter; `accept` ve `reply` aynı kalır. Sunucuda soketi okuyan C++'ın kendi thread döngüleridir,
bu yüzden istemcideki yol kullanılamaz. Önerilen: `net`'in taşıma katmanı (`net_transport.h`, zaten var)
için ikinci bir gerçekleme; TLS C++'ta, işlev adresleri saQut'taki `extern` bloğundan verilir. El sıkışma
süre sınırı, SNI ile tek sertifika, `upgrade` sonrası bağlantının `net` ile kullanımı ve sertifikayı
yeniden okuma kararı gerekir. Büyüklük: istemcinin yaklaşık iki katı; ayrı iş ve kullanıcı kararı.
