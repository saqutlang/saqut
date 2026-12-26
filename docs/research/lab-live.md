# `saqut lab --live`: koşarken ölçülerin görüntüsü

`saqut lab x.sqt --live <yol>` program koşarken saniyede 4 kez `<yol>` dosyasını yeniden yazar
(yanına yazıp `rename`; okuyan her zaman bütün bir dosya görür). Dosya tek bir JSON nesnesidir,
saQut'un `json` modülüyle okunur (`tests/lab/readlive.sqt`). `--live` yoksa hiçbir şey yazılmaz.
İlk görüntü program başlamadan yazılır; yazılamazsa program koşmaz (çıkış 2). Program kendisi
biterse son görüntüde `ended` doğrudur; öldürülürse son görüntü olduğu gibi kalır ve yanında
yarım bir `<yol>.new.<pid>` kalabilir.

Alanlar (süreler ms):

- `version` (2), `sequence` (her görüntüde artar), `ms` (başlangıçtan beri), `ended`, `threads`
- `tree[]`: en çok 200 düğüm, toplam süresi en büyük olanlar, ağaç sırasında: `depth`, `name`,
  `place`, `calls`, `totalMs`, `selfMs`, `waitedMs`. Satır içine alınan çağrılar `calls`'a
  fonksiyon bir sonraki çağrı ya da dönüşte yansır.
- `channels[]`: en çok 50 kanal, thread'lerini en uzun tutanlar önce: `number`, `created`,
  `capacity`, `sends`, `receives`, `values`, `mostHeld`, `senderWaits`, `senderMs`, `receiverWaits`,
  `receiverMs`, `sendersWaiting`, `receiversWaiting` (şu anda bekleyen thread sayısı),
  `senderPlaces[]` ve `receiverPlaces[]` (en uzun bekleten en çok 3 yer: `place`, `waits`, `ms`),
  `windows` (`1s`, `10s`, `60s`; her biri `senderWaits`, `senderMs`, `receiverWaits`, `receiverMs`).
  Kanal sayıları, yerleri ve pencereleri süren beklemeleri de sayar (o ana kadarki süresiyle; pencerede
  pencere boyunu aşmaz).
- `otherChannels`: listeye girmeyen kanalların toplamı: `count`, aynı süre/sayı alanları, `windows`
- `windows`: `1s`, `10s`, `60s`; her biri türe göre `{waits, ms}`. Pencere içinde bulunulan saniye
  ile ondan önceki 1, 10 ya da 60 tam saniyedir. Tür pencerelerinde yalnız **biten** beklemeler
  sayılır (kanal pencereleri süreni de sayar).
- `workers[]` (numara sırasıyla): `index`, `runningMs`, `idleMs`, `idleWhileReadyMs`, `mainsOwn`
- `scheduler`: `readyShare` (%), `readyWaits`, `readyMs`, `medianMs`, `p99Ms`, `longestMs`,
  `moved`, `taken`, `forced`, `standIns`
- `externs[]`: son 30 C çağrısı: `atMs`, `ms`, `name`, `place`
- `externTotals[]`: C fonksiyonu başına, başlangıçtan beri, en çok süre alan önce: `name`, `calls`,
  `ms`, `longestMs`
- `memory`: `allocations`, `bytes` (istenen), `residentBytes` (sürecin RSS'i)

## Başka thread'in verisini okuma

Programın hiçbir thread'i durdurulmaz. Ağaç: bağlantılar ve sayaçlar atomiktir, her sayacın tek
yazarı vardır (kilitli komut yok). Bir thread'in o anda üzerine süre yazdığı düğüm ile son yazma anı
`version` sayacıyla (seqlock, fence'siz: alanlar release/acquire) birlikte tutarlı okunur; böylece
dönmemiş uzun bir döngünün süresi de görünür ve sayılar geri gitmez. Thread'in başlaması ve bitmesi,
yeni kanal ve görüntü aynı oturum kilidini alır (görüntü saniyede 4 kez, kısa). İşçi karnesi, kanal
beklemeleri ve son C çağrıları işçi başına kilidin altındadır; pencereler atomik sayaçlardır.
Üretilen kodun kendi sayaç dizileri koşarken okunmaz.

## Dışarıdan durdurulan program

SIGTERM ya da SIGINT'i programın kendisi ele almıyor ve yok saymıyorsa rapor ve son görüntü
(`ended` doğru) yine yazılır; süreç aynı sinyalle biter (çıkış durumu `run` ile aynı). İşleyici
yalnız laboratuvarın thread'ine haber verir, yazan odur; ikinci sinyal raporu beklemez. `main`
döndükten sonra thread'ler sürerken ikinci Ctrl-C'de (çıkış 130) de rapor yazılır. SIGKILL ve diğer
sinyallerde rapor çıkmaz, son canlı görüntü kalır.
