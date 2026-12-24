# llhttp 9.5.0

HTTP/1.1 ayrıştırıcısı (DECISIONS.md K-148). Dosyalar **değiştirilmeden** alındı. Lisans: MIT (`LICENSE`).

Kaynak: https://github.com/nodejs/llhttp, etiket `release/v9.5.0` (üretilmiş C sürümü), commit `ef74aca5c673d6f682214a63ec9f5d23aff977f4`.
Arşiv: https://github.com/nodejs/llhttp/archive/refs/tags/release/v9.5.0.tar.gz

SHA-256:

```text
956d68fbe263eecd774aadc4e8880fdb380526f712745ab4ee1402d251a3b362  v9.5.0.tar.gz (arşiv)
47ecc66bbd19aa6a50c16d4e3a1b3ece50a687a4bbc08defd719056a5e5f6d1a  include/llhttp.h
5991f488c37fd8ac14a6601ec66cf314894c3ab17136bf1b4a334fd56ad8996c  src/api.c
a1f2b23168f8e9b5bfa464c89027d3ca259fc649ae3d7e72bfff997d1aeb5d72  src/http.c
a40d8546ea80981acab811bade686fbeaf2d595ffce158de81f965ddd189f36b  src/llhttp.c
628168d68bb5a8a17e0bbefb3bd74e326e1edc20583d76f52f457c82c921867d  LICENSE
```

Alınmayanlar: `src/llhttp_sse42.c` ve adlandırma başlığı (yalnız `LLHTTP_SSE42_DISPATCH` ile kullanılır; o tanım yok).

Güncelleme: en yeni `release/v9.x.y` arşivini boş bir geçici dizine indir, aynı etiketin git kopyasıyla karşılaştır, beş dosyayı değiştirmeden kopyala, buradaki sürüm ve özetleri yenile, `saqut-tests http` ile `tests/http.py` koştur. Gevşek (lenient) bayrak açılmaz.
