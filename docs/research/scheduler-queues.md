# Zamanlayıcı: işçi başına çalıştırma kuyruğu

2026-12-24. ADR-9/8'deki tek ortak kuyruğun devamı. Kod: `src/runtime/localqueue.cpp`, `runqueue.cpp`, `scheduler.cpp`.

## Ölçülen nedenler

Üç ayrı darboğaz vardı; ortak kilit bunlardan yalnız biri.

1. **`par_lock` (8 işçi tek işçiden yavaş): mutex.** Kilit açılınca bütün bekleyenler uyandırılıyordu. Kilit sayacı: 64 thread, 1,28 milyon
   `lock` için 1,17 milyon `unparkThread` kilit alımı, 1,6 milyon `futex`. Çözüm: tek bekleyen uyandırılır; kuyruğa girmeden önce kısa süre beklenir.
2. **`par_spawn`: kilit altındaki ağır işler.** Yığın hazırlama (bellek eşleme, sayfa hatası), yığını geri verme (`madvise`) ve biten thread'in
   sayfalarını bırakma ortak kilitlerin içindeydi. Dışarı alındı. Kalan sınır: thread'leri tek thread açıyor.
3. **Çok çiftli mesajlaşma (`par_pairs`): ortak zamanlayıcı kilidi.** 32 çiftte 2,56 milyon kilit alımının yaklaşık yarısı beklemeliydi; 8 işçi,
   1 işçiden 1,8 kat yavaştı. Çözüm: aşağıdaki kuyruklar.

## Tasarım

- **İşçi başına:** `queueLock`, `queue`, `next` (çalışan thread'in uyandırdığı), `queued` (boy aynası).
- **Ortak kuyruk (`Scheduler::ready`):** dışarıdan gelenler (engelleyen çağrı, tanımlayıcı izleyicisi), uykudan uyananlar, `spawn` edilenler,
  geri çağrı grupları. Tek işçi varken her şey buradadır; davranış eskisiyle aynıdır (işçi yapıları hiç kullanılmaz).
- **Ortak kilitsiz yollar** (birden çok işçi, grupsuz thread): `unpark`, park, `yieldNow`/kesme, kendi kuyruğundan sıradakini alma.
- **Çalma:** işi kalmayan işçi, kilit altında, ortak kuyruktan sonra başka işçilerin kuyruğundan bir thread alır. `next` yuvasındaki thread ancak
  birkaç mikrosaniye beklediyse alınır (mesajlaşan çift aynı işlemcide kalsın).
- **Uyandırma:** kuyruğa koyan, `sleeping > 0 && spinning == 0` görürse ortak kilidi alıp bir işçiyi uyandırır.

Ortak kilit altında kalanlar: `spawn`/bitiş (canlı thread tablosu), uyku yığını, geri çağrı grupları, engelleyen çağrı ve G/Ç sayaçları, kilitlenme
denetimi, işçilerin uyuması.

Kilit sırası: zamanlayıcı kilidi → `queueLock`. Tersi yok. Kilitsiz (lock-free) kuyruk yazılmadı.

## Korunması gereken değişmezler

| Değişmez | Nasıl sağlanıyor | Bellek sırası |
|---|---|---|
| Uyandırma kaybolmaz (park/unpark) | Park: önce durum `Parked`, sonra jeton okunur; unpark: önce jeton, sonra durum. Yalnız CAS'ı kazanan kuyruğa koyar | ikisi de sıralı tutarlı (seq_cst) |
| Uyandırma kaybolmaz (uyuyan işçi) | Koyan: `queued`/`next` yazar, sonra `sleeping`/`spinning` okur. Uyuyan: kilit altında `sleeping`'i artırır, sonra kuyruklara yeniden bakar | hepsi seq_cst; biri ötekini görür. Koyan, kilidi alarak uyuyanın gerçekten beklemeye geçtiğini bilir |
| Kilitlenme denetimi kesin | `busy`: kilit altına dönmemiş işçi sayısı. `busy == 0` iken hiç green thread koşmuyor, yani yolda uyandırma yok; kuyruklar ve yuvalar da boşsa kimse koşamaz | `busy` yalnız kilit altında |
| Geri çağrı grubunu aynı anda tek thread koşar | Gruplu thread hiçbir zaman işçi kuyruğuna girmez: park ederken `ParkedMember` olur, döngüde `grouped` bayrağı kilitsiz yolu kapatır | bayrak thread koşarken (ya da doğmadan) yazılır, thread'i koşturan döngü aynı işçide okur |
| Panikle düşen grup üyesi | Gruptayken park eden thread `ParkedMember` durumundadır; onu yalnız kilit altında uyandırırlar, düşürme de kilit altındadır. Kilitsiz CAS yalnız `Parked`'ı kazanır: o thread gruba girmeden park etmiştir, CAS'tan sonra hiçbir kuyrukta değildir ve koşamadığı için gruba da giremez; kuyruğa konana kadar kayda yalnız kazanan dokunur (mutasyon 744; 745 yalnız pencereyi genişletir) | durum seq_cst; grup üyeliği durumla aynı atomik adımda okunur |
| Kayıt yeniden kullanımı | Numara (`id`) karşılaştırması; eski bir referans en kötü bir boş uyandırma verir (park her zaman buna izin verir) | `id` atomik |
| Program sonu bütün thread'leri bekler | `main` bekleme yolu değişmedi (`liveThreads`, kilit altında) | — |
| Engelleyen çağrı, izleyici | Kilit altında, ortak kuyruğa; `pendingBlocking`/`pendingIo` değişmedi | — |
| İşçi sayısı azalırsa | Fazla işçi kilit altına döndüğünde yuvasını ve kuyruğunu ortak kuyruğa boşaltır (mutasyon 741) | — |
| Hiçbir hazır thread aç kalmaz | Ortak ve kendi kuyruğu sırayla; 61 seçimde bir ve uyuyanın vakti gelince kilit altına dönülür (743); `next` üst üste en çok 32 kez; sysmon işçi kuyruğu doluyken de keser | — |

`sleeping`, `spinning` ve kuyruk boyları dışındaki `relaxed` okumalar (`readyCount`, `earliestWake`, `stop`) yalnız ipucudur: kaçırılırsa bir sonraki
turda ya da sysmon kesmesinde görülür. `ownQueues` `relaxed` okunur: eski değeri gören bir uyandırma ortak kuyruğa (kilitli, her zaman doğru yol) ya
da kendi kuyruğuna koyar; fazla işçi ya da tek işçi kilit altında kuyruğunu boşaltır.

## Yapılmayanlar

- Canlı thread tablosu bölünmedi: `spawn` ve bitiş hâlâ ortak kilidi alır.
- Yığın kayıtlarının ortak kilidi (`heap.cpp`) duruyor: thread başına birkaç kısa alım.
- TSan koşulmadı (askıda); bu değişiklik bir TSan koşusu gerektirir.
