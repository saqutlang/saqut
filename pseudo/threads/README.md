# pseudo/threads: thread sözde kodu (spawn + kanal)

Kullanıcının yazacağı kodun nasıl görüneceğini gösteren **derlenmeyen tasarım belgeleri**. Kararlar `DECISIONS.md`
K-120 ve K-121'dir; aktör modeli (K-116/K-118/K-119) bırakıldı. Dosyalardaki `// PROPOSED` satırları karar değil
öneridir. Hata kodu adları, tanı metinleri ve `// ERROR:` satırlarındaki yazım öneridir.

## Kısaca yazım
`spawn f(a, b)`, `channel<T>(kapasite)`, `ch.send(x)`, `ch.receive()`, `ch.onMessage(void(v : T) { ... })`,
`ch.close()`, gönderim noktasında `copy` / `share` / `move`, `lock (m as x) { ... }`.

## Dosyalar
| Dosya | Gösterdiği | Dayanak |
|---|---|---|
| `01-hello-spawn` | `spawn` + iki kanal | K-120/1, 2, 13 |
| `02-spawn-in-class` | class metodu içinden `spawn` | K-120/9, 8 |
| `03-receive` | bloklayan `receive` | K-120/2 |
| `04-on-message` | geri çağrı, yerel yakalama | K-120/2, 10, 11, 16; K-121/7 |
| `04a-on-message-idle` | geri çağrı yalnız thread boşken, sırayla | K-120/2, 11 |
| `05-capacity` | dolu kanalda park | K-120/2 |
| `05a-capacity-zero` | kapasite 0 buluşma | K-120/13 |
| `06-close` | kapalı kanalda `send` false, `receive` null (`PROPOSED` ayrıntılar) | görev tanımı |
| `07-many-to-many` | çok üretici, çok tüketici | K-120/1, 2 |
| `08-for-each` | kanalda for-each | K-121/8 |
| `09-main-waits` | `main` sonunda bekleme | K-120/10 |
| `10-send-values` | ilkel/string/enum kopyası | K-120/5, 8; K-121/1 |
| `11-send-move`, `11a-…`, `11b-…` | yerel, alınan değer ve ilkel parametre taşıma | K-120/8, 18; K-121/2 |
| `11e-…`, `11f-…`, `11g-…` | sonrası kullanım; ödünç parametreyi `move` / anahtar sözcüksüz gönderme | K-120/18; K-121/2 |
| `12-copy-share-move`, `12e-…`, `12s-…` | üç anahtar sözcük; `move` hataları; `share` sonrası yazma | K-120/4, 14; K-121/10 |
| `13e-…` | class gönderme / kanal tipi / spawn argümanı hatası | K-120/8 |
| `13a-…`, `13b-…` | class içeren struct/array ve lambda hatası | K-121/1 |
| `14-worker-count` | 100 bin thread | K-120/7; K-121/4 |
| `15-mutex`, `15a-atomic`, `15b-mutex-poison` | paylaşılan durum, zehirlenme | K-120/6, 8, 12 |
| `16a-send-struct-field` | `send(copy b.boxData)` | K-120/8, 18 |
| `16e-…` | `send(b.boxData)` hata (`PROPOSED`) | T-K120d |
| `16b-…`, `16c-share-field-copy` | alan üzerinde `share` hata; yolu: yerele `copy`, sonra `share` | K-121/10 |
| `17e-…` | `spawn` yalnız `void` | K-120/9 |
| `18-panic`, `18a-main-panic` | thread panic'i ve ana thread panic'i | K-120/12, 17 |
| `19-deadlock` | deadlock tanısı | K-121/8 |
| `20-preemption`, `20a-preemption-off` | kesme ve `--preempt=off` | K-103, K-115; K-121/9 |
| `21-thread-module` | `sleep`, `yieldNow`, `cpuCount`, `setMaxRunning` | K-114, K-120/7 |
| `23-globals`, `23e-…` | spawn edilen koddan global erişimi | K-120/15; K-121/11 |

`16-send-field.sqt` eski aktör yazımındadır ve çalışma ağacında kullanıcının değişikliği olduğu için dokunulmadı;
alan gönderimi örneği `16a`'dır. Kullanıcı onayıyla silinebilir.

## Açık noktalar
- **T-K120c, kanal eleman tipi (K-120/19):** `channel<move<Box>>` etiketi mi, `channel<Box>` + `channel<shared<Box>>` mi?
  Örnekler ikincisiyle yazıldı; `shared<…>` geçen yerler `PROPOSED (T-K120c)` (`12`, `12s`, `16b`, `16c`). `23`'teki
  `shared<Limits>` global'in yazımı da öneridir.
- **T-K120d, `send(b.boxData)`:** K-120/8 "geçerli" diyor, K-120/18 alanı fonksiyonun malı saymıyor. Öneri: hata,
  `send(copy b.boxData)` yazılır (`16e`).

## Karar sorusu olarak kayıtlı olmayan `PROPOSED` ayrıntılar
- `close` (`06`, `04a`): `send`'in `bool` dönmesi, kapanmadan önce tampondakilerin alınabilmesi (geri çağrı dahil),
  ikinci `close`'un etkisizliği. `close` sırasında park etmiş gönderene ne döneceği hiçbir örnekte yok.
- İmzalar ve yazımlar: `mutex<T>(değer)`, `atomic<T>(değer)`, `compareExchange` dönüşü, `thread` modülü imzaları,
  zehirli mutex panic metni, hata kodu adları ve tanı metinleri.
