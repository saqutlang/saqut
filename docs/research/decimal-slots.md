# `decimal` kanal, mutex ve atomic içinde (tasarım)

Koşul: öteki tiplerin hızı, belleği ve üretilen kodu aynı kalır. K-138'deki "şimdilik derleme hatası" bu işle kalkar.

## Bugünkü durum
Kanal ve mutex yuvası 64 bittir. 64 bite sığmayan değerler (`opt<long>`, `opt<int>`, `Result<T>`) derleyicide zaten
kutulanır (`HandleEmitter::toSlot`: tek alanlı bir `obj`, yuvada referansı). `atomic<T>` yuvası tutamacın içindeki tek
kelimedir ve işlemleri doğrudan LLVM atomik komutlarına iner.

## Kanal ve mutex: seçenekler
| | A. kutulu yuva | B. geniş (128 bit) kanal/mutex işlevleri |
|---|---|---|
| runtime | değişmez | kanal ve mutex mantığının ikinci kopyası ya da genelleştirilmesi |
| öteki tipler | aynı kod | genelleştirmede yavaşlama riski, kopyada büyüyen kod |
| hata ayıklayıcı | kutuyu okur | `deque<__int128>` için ikinci yürüyüş |
| `decimal` bedeli | her `send` / kilit çıkışında bir ayırma | ayırma yok |

**Seçim: A.** `opt<long>` ve `Result<T>` bugün aynı yoldan gider; yeni mekanizma yok, yalnız yasak kalkar. Bedeli yalnız
`decimal` öder. Ayırma ölçülürse ve sorun olursa B sonradan eklenebilir, dil yüzeyi değişmez.

`opt<decimal>` kanalda aynı kuraldır. `mutex<opt<T>>` her `T` için hatadır; `decimal` için de öyle kalır.

## atomic<decimal>: seçenekler
- `cmpxchg16b`: ilk x86-64 işlemcilerinde yoktur (x86-64-v1 tabanı onu içermez); paket her x86-64'te çalışır. 16 baytlık
  okuma da yalnız `cmpxchg16b` ile atomik olur (yazma izni ister). Reddedildi.
- **Tutamacın içinde kilit (seçildi).** `std::mutex` + 16 baytlık değer; işlemler runtime işlevidir
  (`rt_dec_atomic_*`). Kilit içinde park edilmez, ayırma yapılmaz, panic verilmez: `add` / `sub` taşmada değeri
  değiştirmeden `false` döner, kilit bırakılır, panic'i (kod 16) üretilen kod verir. Panic kilidi tutulu bırakamaz.
  Taşma her kipte panic'tir (K-138); `long`'daki yalnız `--debug` kuralından ayrılır.
- `add` / `sub` / `get` / `set` / `compareExchange` öteki `atomic<T>` gibi sıralı tutarlıdır (kilit al/bırak).

## Sabit `1e3`
`decimal` bağlamında üslü sabit metinden birebir okunur (`double`'dan geçmez): katsayı ve üs birlikte 18 kesir hanesine
ve `decimal` aralığına sığmalıdır, sığmazsa derleme hatası. `s as decimal` ve `decimal.parse` üs kabul etmez (değişmedi).
