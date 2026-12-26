# `saqut lab --live`: koşarken ölçülerin görüntüsü

`saqut lab x.sqt --live <yol>` program koşarken saniyede 4 kez `<yol>` dosyasını yeniden yazar
(yanına yazıp `rename`; okuyan her zaman bütün bir dosya görür). Dosya tek bir JSON nesnesidir,
saQut'un `json` modülüyle okunur (`tests/lab/readlive.sqt`). `--live` yoksa hiçbir şey yazılmaz.
İlk görüntü program başlamadan yazılır; yazılamazsa program koşmaz (çıkış 2). Program kendisi
biterse son görüntüde `ended` doğrudur; öldürülürse son görüntü olduğu gibi kalır ve yanında
yarım bir `<yol>.new.<pid>` kalabilir.

Alanlar (süreler ms):

- `version` (1), `sequence` (her görüntüde artar), `ms` (başlangıçtan beri), `ended`, `threads`
- `tree[]`: en çok 200 düğüm, toplam süresi en büyük olanlar, ağaç sırasında: `depth`, `name`,
  `place`, `calls`, `totalMs`, `selfMs`, `waitedMs`. Satır içine alınan çağrılar `calls`'a
  fonksiyon bir sonraki çağrı ya da dönüşte yansır.
- `channels[]`: `number`, `created`, `capacity`, `sends`, `receives`, `values`, `mostHeld`,
  `senderWaits`, `senderMs`, `receiverWaits`, `receiverMs`
- `windows`: `1s`, `10s`, `60s`; her biri türe göre `{waits, ms}`. Pencere içinde bulunulan saniye
  ile ondan önceki 1, 10 ya da 60 tam saniyedir. Yalnız **biten** beklemeler sayılır; süren bekleme
  ağaçtaki `waitedMs`'de görünür, pencerede ve kanal sürelerinde bitince görünür.
- `workers[]`: `index`, `runningMs`, `idleMs`, `idleWhileReadyMs`, `mainsOwn`
- `scheduler`: `readyShare` (%), `readyWaits`, `readyMs`, `medianMs`, `p99Ms`, `longestMs`,
  `moved`, `taken`, `forced`, `standIns`
- `externs[]`: son 30 C çağrısı: `atMs`, `ms`, `name`, `place`
- `memory`: `allocations`, `bytes` (istenen), `residentBytes` (sürecin RSS'i)

## Başka thread'in verisini okuma

Programın hiçbir thread'i durdurulmaz. Ağaç: bağlantılar ve sayaçlar atomiktir, her sayacın tek
yazarı vardır (kilitli komut yok). Bir thread'in o anda üzerine süre yazdığı düğüm ile son yazma anı
`version` sayacıyla (seqlock, fence'siz: alanlar release/acquire) birlikte tutarlı okunur; böylece
dönmemiş uzun bir döngünün süresi de görünür ve sayılar geri gitmez. Thread'in başlaması ve bitmesi,
yeni kanal ve görüntü aynı oturum kilidini alır (görüntü saniyede 4 kez, kısa). İşçi karnesi, kanal
beklemeleri ve son C çağrıları işçi başına kilidin altındadır; pencereler atomik sayaçlardır.
Üretilen kodun kendi sayaç dizileri koşarken okunmaz.
