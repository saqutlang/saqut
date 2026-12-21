# pseudo/threads: thread sözde kodu (spawn + kanal)

Kullanıcının yazacağı kodun nasıl görüneceğini gösteren **derlenmeyen tasarım belgeleri**. Kararlar `DECISIONS.md`
K-120 ve K-121'dir; aktör modeli (K-116/K-118/K-119) bırakıldı. Dosyalardaki `// PROPOSED` satırları karar değil
öneridir. Hata kodu adları, tanı metinleri ve `// ERROR:` satırlarındaki yazım öneridir.

## Kısaca yazım
`spawn f(a, b)`, `channel<T>(kapasite)`, `ch.send(x)`, `ch.receive()`, `ch.onMessage((v : T) => { ... })`,
`ch.close()`, gönderim noktasında `copy` / `share` / `move`, `lock (m as x) { ... }`.

## Dosyalar
| Dosya | Gösterdiği | Dayanak |
|---|---|---|
| `01-hello-spawn` | `spawn` + iki kanal | K-120/1, 2, 13 |
| `02-spawn-in-class` | class metodu içinden `spawn` | K-120/9, 8 |
| `03-receive` | bloklayan `receive` | K-120/2 |
| `04-on-message` | geri çağrı, yerel yakalama | K-120/2, 10, 11 |
| `04a-on-message-idle` | geri çağrı yalnız thread boşken, sırayla | K-120/2, 11 |
| `05-capacity` | dolu kanalda park | K-120/2 |
| `05a-capacity-zero` | kapasite 0 buluşma | K-120/13 |
| `06-close` | kapalı kanalda `send` false, `receive` null | görev tanımı (K-120'de açıkça yazmıyor) |
| `07-many-to-many` | çok üretici, çok tüketici | K-120/1, 2 |
| `08-for-each` | kanalda for-each (`PROPOSED`) | geri alınan K-119'un eki, commit d8a450a |
| `09-main-waits` | `main` sonunda bekleme | K-120/10 |
| `10-send-values` | ilkel/string/enum kopyası | K-120/5, 8; K-121/1 |
| `11-send-move`, `11e-…` | struct/array taşıma ve sonrası kullanım hatası | K-120/8, 9; K-121/2 |
| `12-copy-share-move`, `12e-…` | üç anahtar sözcük; `move` hataları | K-120/4 |
| `13e-…` | class gönderme / kanal tipi / spawn argümanı hatası | K-120/8 |
| `13a-…`, `13b-…` | class içeren struct/array ve lambda hatası | K-121/1 |
| `14-worker-count` | 100 bin thread | K-120/7; K-121/4 |
| `15-mutex`, `15a-atomic`, `15b-mutex-poison` | paylaşılan durum, zehirlenme | K-120/6, 8, 12 |
| `16a-send-struct-field` | `send(b.boxData)`, `send(copy b.boxData)` | K-120/8; K-121/2 |
| `16b-error-share-field` | `share b.boxData` (`PROPOSED`, öneri b) | K-120/8; T-K120b/1 |
| `17e-…` | `spawn` yalnız `void` | K-120/9 |
| `18-panic` | panic yalnız o thread'i öldürür, kanal açık kalır | K-120/6, 12 |
| `19-deadlock` | deadlock tanısı (`PROPOSED`) | bugünkü runtime davranışı |
| `20-preemption`, `20a-preemption-off` | kesme ve `--preempt=off` | K-103, K-115, K-120/7 |
| `21-thread-module` | `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning` | K-114, K-120/7 |
| `23-globals`, `23e-…` | global erişimi (`PROPOSED`) | T-K120b/2 |

`16-send-field.sqt` eski aktör yazımındadır ve çalışma ağacında kullanıcının değişikliği olduğu için dokunulmadı;
alan gönderimi örneği `16a`'dır. Kullanıcı onayıyla silinebilir.

## Açık noktalar

### PLAN'daki sorular (T-K120b)
- **T-K120b/1, `share x` ne zaman hata?** (a) hep donmuş kopya, hata yok; (b) yerinde dondurma: yerelde serbest
  (sonrası salt okunur), yazılabilir nesneden ulaşılan değerde hata. Öneri b. K-120/4 "`share` o anın donmuş
  görüntüsü, `b` kullanılabilir kalır" diyor; b'de "kullanılabilir" yalnız okunabilir demek olur.
- **T-K120b/2, global erişimi:** `const` ve gönderilebilir global her yerden okunur, `let` global spawn edilen koddan
  erişilirse hata. Ek sorun: `const` sığdır (`const a : int[]` için `a[0] = 1` serbest), yani `const` dizi/struct global
  thread'ler arasında yazılabilir kalır. Bunlar yasak mı, donmuş mu olacak?

### Sözde kodu yazarken görülen belirsizlikler
1. **Geri çağrı yakalaması ve ömür:** bugün lambda çağrıdan uzun yaşayamaz (L-5). `onMessage` lambdayı saklar ve
   fonksiyon döndükten sonra çalıştırır (`04`). Yakalanan yereller yaşamaya devam mı eder, yoksa kayıt yapan fonksiyon
   dönerken mi bir kısıt var? Ayrıca lambda yazımı `(v : int) => ...` (K-120/2) ile bugünkü `int(v : int) { ... }`
   farklı; ikisi birden mi olacak?
2. **Takma adlı yerelin taşınması:** `let a : Job = b; ch.send(a);` sonrasında `b` aynı nesneyi gösterir (dizi elemanı
   ya da alan olarak saklanan yerel de). Akış analizi yalnız `a`'yı öldürürse iki thread aynı nesneye yazar (K-121/3'ü
   bozar). Derleme hatası mı, çalışma anında `rc == 1` değilse kopya mı?
3. **`share` alıcı tarafta:** `share` tip değilse (K-120/4) alıcının yazması nasıl engellenir? Derleme zamanında mı
   (ör. `channel<shared<T>>`), yazınca panic mi?
4. **`mutex` / `atomic` / `shared` tutamaçları gönderilebilir mi?** K-121/1 listesinde yoklar. `mutex<T>(değer)` yazımı
   önerildi; verilen değer yerel değişkense taşınır mı?
5. **`opt<T>`, `Result<T>`, `weak<T>` gönderilebilir mi?** K-121/1'de yoklar. `channel<opt<int>>`'te `receive`'in
   null'u "kapandı" ile karışır.
6. **Panic ve çıkış kodu:** ölen thread programın çıkış kodunu değiştirir mi? (`18` öneri: hayır.) `main` thread'inde
   ya da `main`'de koşan geri çağrıda panic bütün programı mı bitirir? Ölen thread'in kayıtlı geri çağrıları silinince
   açık kanal `main`'i hâlâ bekletir mi?
7. **`setMaxRunning` neyi sayar?** `main` dahil mi? "Ana thread diğerlerinden etkilenmez" (K-120/7) `--preempt=off`
   ve sınır 1 iken de geçerli mi (`20`, `20a`)?
8. **Kapanmayan kanal + geri çağrı:** gönderecek kimse kalmadıysa program asılı mı kalır, deadlock tanısı mı verir?
9. **`close` ayrıntıları:** `send` dönüş tipi `bool`; kapatmadan önce tampondakiler alınabilir mi (hem `receive` hem
   geri çağrı); ikinci `close`; `send`'de park etmiş gönderen `close` olunca `false` mu alır? `false` dönen `send`'de
   taşınmış değer kaybolur mu?
10. **Bir kanalda birden çok alıcı biçimi:** aynı kanala iki `onMessage`, ya da `onMessage` + `receive` (aynı ya da ayrı
    thread'de) serbest mi, değer kime gider? Kayıt geri alınabilir mi?
11. **for-each:** dayandığı ek, geri alınan K-119'un içinde; yeniden onay gerekiyor.
12. **Deadlock tanısı** yeni modelde (birden çok OS thread) korunacak mı? K-120 söz etmiyor.
