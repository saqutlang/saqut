# Ne olursa ne ölür?

Kullanıcı istedi (2026-12-25): geliştirici "böyle yaparsam çökmez, böyle yaparsam çöker" diyebilmeli.
Sitedeki sayfa bu tablodan yazılır. Üç sonuç var: **hata** (kimse ölmez), **thread ölür** (panic, öteki
thread'ler sürer), **program ölür** (çıkış kodu 101 ya da sinyal).

## Bugün (hepsi 2026-12-25'te çalıştırılarak denendi)

| Durum | Sonuç | Çökmemesi için |
|---|---|---|
| `Result` dönen iş başarısız (dosya yok, bağlantı koptu, sayı değil) | **hata** | `catch`, `?` ya da `??` |
| `spawn` ile açılan thread'de panic: dizi sınırı, sıfıra bölme, yığın taşması | **o thread ölür**, açık dosya ve soketleri kapanır (K-162), HTTP istemcisi 500 alır | önce denetle (`i < a.length`, `b != 0`) |
| O thread'in `onMessage` geri çağrısında panic | **o thread ölür**, öteki geri çağrılarıyla birlikte | aynı |
| `main`'de ya da `main`'in geri çağrısında panic | **program ölür** (101), öteki thread'ler de | riskli işi `spawn` ile ayrı thread'e ver |
| `lock` bloğunun içinde panic | **o thread ölür**, mutex zehirlenir: onu sonra kilitleyen her thread de panic verir; `main` kilitlerse **program ölür** | panic verebilecek işi `lock`'tan önce yap |
| `main` ölen thread'in kanala yazmasını bekliyor, başka çalışan yok | **program ölür** (101): `all green threads are asleep (deadlock)` | thread'den `Result` gönder; panic'e bırakma |
| Aynısı, ama başka bir thread ağda bekliyor (`accept`) | **kimse ölmez, `main` sonsuza kadar bekler**: kilitlenme görülmez | aynı |
| Başlatılan ayrı süreç çöker (`startProcess`, `exec`) | **hata bile değil**: çıkış kodu gelir, program sürer | kodu denetle |
| `https://` isteğinde sertifika kabul edilmez, el sıkışma başarısız, bağlantı `close_notify`'sız ve gövde bitmeden kesilir, OpenSSL yok | **hata**: `Result` döner; program sürer, `http://` çalışır | iletiyi oku; kendi sertifikan için `certificates` |
| HTTPS sunucusunda sertifika/anahtar kullanılamaz ya da OpenSSL yok | **hata**: `httpListen` `Result` döner | iletiyi oku; PEM içeriğini denetle |
| HTTPS sunucusunda el sıkışma başarısız, süresi dolmuş ya da istemci düz HTTP konuşuyor | yalnız o bağlantı kapanır; program haber almaz | — |

## `defer` ne zaman çalışır (K-192)

| Durum | Sonuç |
|---|---|
| `return`, `break`, `continue`, `?`, `yield`, bloğun sonu | çalışır |
| panic (`main`'de ya da thread'de) | panic veren thread'in ulaşılmış `defer`'leri, mesajdan sonra, açık dosya ve soketler kapatılmadan önce çalışır |
| `defer` içinde ikinci panic | o da yazılır, kalan `defer`'ler sürer |
| panic `lock` içinde ve bir `defer` aynı mutex'i kilitliyor | beklemez: "mutex is poisoned" panic'i yazılır, kalan `defer`'ler sürer |
| panic sırasında `defer` kanal, kilit, `join` ya da `sleep` bekliyor | toplam 2 sn; sonra kalanlar atlanır ve bir satır yazılır. Ağ ve dosya beklemeleri bu sınıra girmez |
| yığın taşması, `exit()`, Ctrl-C, `kill`, C içinde çökme, kilitlenme (`deadlock`) | **çalışmaz** |
| `main` panic verdi, öteki thread'ler bir blok içinde | onların `defer`'leri **çalışmaz** |
| geri çağrı grubunda bir üye panic verdi | yalnız panic veren üyeninkiler çalışır, düşürülen üyelerinkiler çalışmaz |

## `extern` ile C kütüphanesi (TASARIM; kod 2.0'dan sonra yazılacak, denenmedi)

| Durum | Sonuç | Çökmemesi için |
|---|---|---|
| C fonksiyonu hatayı dönüş değeriyle söyler (`false`, `NULL`, hata kodu) | **hata**: sarmalayıcı `Result`'a çevirir | dönüş değerini her zaman denetle; NULL olabilen yere `opt<…>` yaz |
| `extern optional` kütüphane ya da fonksiyon yok | **hata**: `load()` söyler | `load()` sonucunu denetle |
| `optional`'sız kütüphane ya da fonksiyon yok | **program hiç başlamaz**, denenen yerler yazılır | `optional` kullan ya da kütüphaneyi yanına koy |
| Yüklenmemiş `optional` bloktan çağrı, kapatılmış tutamacı kullanma, `opt` olmayan yere NULL, sığmayan sayı | **o thread ölür** (panic, C'ye girilmeden ya da C döndükten sonra) | tabloda yazan denetim |
| C çağrısı uzun sürer | **kimse ölmez**: yalnız o thread bekler (K-163) | süre sınırını kütüphanenin kendi ayarıyla ver |
| C'nin içinde çökme: geçersiz adres, `abort()`, iki kez bırakma | **program ölür**, yakalanamaz | aşağıdaki "ayrı süreç" |
| İmza yanlış yazılmış (eksik parametre, yanlış tip) | **program ölür ya da sessizce yanlış sonuç**; ikisi de denendi | imzayı başlık dosyasından bak; ileride başlıktan üretilecek |
| C, green thread'in yığınını taşırır (`spawn`: 256 KiB) | **program ölür** (karar: C'nin kilitleri tutulu kalmış olabilir, thread'i bırakıp sürmek güvenli değil) | ağır kütüphane işini `main`'de yap (8 MiB) |

**Neden C'nin çökmesi yakalanmıyor:** kütüphane programla aynı belleği kullanır. Çöktüğünde o belleğin hangi
bölümünü bozduğu bilinemez; sürmek, bozuk veriyle sürmektir. Go, Rust ve Java'da da böyledir.

**Güvenilmeyen kütüphane için tek sağlam yol ayrı süreçtir:** kütüphaneyi kullanan küçük bir program yazılır,
`startProcess` ile çalıştırılır. O çökerse yalnız o ölür. Bu bugün de çalışır.
