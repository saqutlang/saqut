# S-2c düzeltmeleri (refs #321)

Önce oku: `CLAUDE.md`, `docs/STYLE.md`, `docs/ADR.md` ADR-9 (6, 7, 10), `DECISIONS.md` K-121/13, K-125, K-126, K-127, `REPORT-T.md` "S-2c".
Hâlâ tek OS thread. Dil davranışı değişmez. Sıra önem sırasıdır; her madde ayrı commit, her birinin testi kendi commit'inde.

## 1. Kilidi açmak veriyi gezmesin (en önemli)
Bugün `rt_mutex_unlock` → `protect` mutex içindeki bütün grafı geziyor; tabloya n ekleme O(n²): 40 000 ekleme 6,16 s (S-2c öncesi 0,05 s).
- Giriş noktası derlemede bellidir: korunan veriye (ya da `OwnershipLock.cpp`'nin izlediği takma adına: `let k = t.items[0]; k.name = s;`, for-each
  değişkeni) referans atayan ifade; referans alan yerleşik metot argümanı; kilit değişkeninin kendisine atama; mutex'in ilk değeri. Frontend orada yalnız
  **giren değeri** runtime'a verir (`rt_mutex_enter` gibi): yeni alt graf TAŞINDI + KORUNAN olur, sayacı 1'den büyük string kopyalanır.
- Çıkış noktası: korunan veriden okunan string bloğun dışında yaşayabilecek bir yere (yerel, alan, dizi, çağrı argümanı, dönüş) konurken kopyalanır.
  Yalnız okunan string (birleştirme, karşılaştırma, `print`, `length`, for-each, indeks) kopyalanmaz. Emin olunamayan her kullanım kopyadır.
- `rt_mutex_untouched`, `lockTouchesReferences`, `protectHeld` ve bütün grafı gezen `protect` silinir; yedek yol olarak bırakılmaz.
- Doğrulama: `gChecks` altında kilit açılırken graf gezilir ve denetlenir (her nesne TAŞINDI + KORUNAN, her string sayacı 1 ya da ölümsüz/donmuş);
  tutmazsa iç hata. Bütün testler `--debug`'da bu denetimle koşar; atlanan giriş/çıkış noktasını bu bulur.
- Kanıt: 1000/10 000/40 000/200 000 ekleme, `items[i] = {...}` ve `k.name = s` için süre tablosu; işlem başına süre boydan bağımsız.
- Kırma: takma ad üstünden yazma, for-each içinde yazma, kendi içinden kendine atama (`t.a = t.b`), `sort`/`reverse`/`pop`/`map`, iç içe lock,
  string'i dışarı çıkarıp içeridekini değiştirme, `+=`, koşullu yol, `return`/`break` ile çıkış, blok ortasında panic, `mutex<string>`, `mutex<string[]>`.

## 2. `atomic` ve kilit hızı
- `atomic<T>` işlemleri LLVM atomik komutu olur (ADR-9/6): `get`/`set` load/store, release'te `add`/`sub` `atomicrmw`, debug'da taşma denetimli
  karşılaştır-değiştir döngüsü, `compareExchange` `cmpxchg`. Tutamaç retain/release'i de satır içi `atomicrmw`; yalnız sıfıra inince çağrı.
  İşlem başına retain/release üretiliyorsa gereksiz çifti kaldır. Hedef: `atomic.add` ≤ 6 ns (bugün 12; aynı makinede `lock xadd` 4,4 ns).
- Çekişmesiz `lock`: sahip alanında tek karşılaştır-değiştir, bekleyen yoksa iç kilide girilmez. Bekleyen varken uyandırma kaybolmamalı (bekleyen biti
  sahip kelimesinde; çok çekirdekte de doğru olacak biçimde yaz ve yorumda nedenini söyle). Hedef ≤ 21 ns (S-2c öncesi; bugün 37).

## 3. `send(copy x)` tek geçiş
Gönderim/spawn/mutex argümanı olan `copy`, TAŞINDI bitini kopyalarken koyar; ikinci yürüyüş olmaz. Yerel `let y = copy x` bugünkü gibi kalır.
Kopya süreleri S-2c öncesine dönmeli (`REPORT-T.md` tablosu).

## 4. Kendini taşıyan kanal
`struct Msg { reply : channel<Msg>; }` ile kanal kendine gönderilip alınmazsa program doğru bittiği hâlde `LEAK` yazıp 3 ile çıkıyor (S-2c öncesi 0).
Program sonunda (global'ler bırakıldıktan, thread'ler bittikten sonra) hâlâ yaşayan kanalların alınmamış mesajları ve mutex'lerin içeriği bırakılır; döngü
böyle çözülür. Gerçek bir sayaç hatası yine `LEAK` vermeli: bunu bir mutasyonla göster (212 bu yoldan sonra da yakalanmalı).

## 5. Derleyici iç hatası
`let m : M = {name = "a" + "b", reply = channel<int>(1)};` "generated HeavyIR failed verification" veriyor (eskiden beri). Kapasite denetimi blok
açıyor, önceki operandlar değişkende taşınmıyor. Aynı kusuru başka yerde de ara: çağrı argümanı, dizi elemanı, kurucu argümanı, birleştirme,
`spawn` argümanı, `send` argümanı; blok açan her ifade türüyle (`channel`, `mutex`, `atomic`, `share`, `copy`, if ifadesi, `else {}`, lambda).

## 6. Panic'te tutulan mutex
`lock` bloğunda ölen thread'in o bloktaki mutex referansı `heldMutexes`'ten bellidir; temizlikte bırak. Kalan sınır kabul edildi (K-127).

## Bitiş
- sqttest ve `saqut test` Debug, Release, ASan; ctest; `scripts/tsan_heap_pool.sh`; `scripts/gate_bench.py <eski Release ikilisi> build-release/saqut 9`
  (en çok +%3); `scripts/send_bench.py`.
- `bench/mutex_insert.sqt`, `bench/atomic_add.sqt`, `bench/lock_pair.sqt` eklenir; önce/sonra tablosu.
- Yeni mutasyonlar 219'dan: giriş noktası atlanır; çıkışta kopya atlanır; program sonu boşaltması atlanır; bekleyen biti yok sayılır. 211–218 yeniden.
- Kurallar `NEXT-MISSION-S2C.md` ile aynı (push yok, açık yolla `git add`, kişisel bilgi yok, koşulmayan "koşulmadı"). Rapor `REPORT-T.md` "S-2c düzeltmeleri".
